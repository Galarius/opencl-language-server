//
//  completion-tests.cpp
//  opencl-language-server-tests
//
//  Created by Ilia Shoshin on 3/6/26.
//

#include "completion.hpp"
#include "spec.hpp"
#include "translation.hpp"
#include "log.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <vector>
#include <filesystem>
#include <fstream>

using namespace ocls;
using namespace testing;

namespace fs = std::filesystem;

namespace {

const std::string TEST_FIXTURE_DIR = fs::path(__FILE__).parent_path().string() + "/fixtures";
const std::string KERNEL_FILE = TEST_FIXTURE_DIR + "/kernel.cl";
// 0-based, as in LSP. Editor line 79: "            p = get"
// Editor column 20 is after "get" to trigger completion for getChannel
const ocls::utils::Position position {78, 19};

class CompletionTest : public ::testing::Test
{
protected:
    std::shared_ptr<ICompletion> completion;
    std::shared_ptr<ITranslationUnitStore> store;

    void SetUp() override
    {
        std::string fileContent;
        std::ifstream f(KERNEL_FILE);
        if (f.is_open())
        {
            fileContent.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        }
        store = CreateTranslationUnitStore();
        store->SetTranslationOptions({});
        store->OnFileOpen(KERNEL_FILE, fileContent);
        completion = CreateCompletion(store);
    }
    
    void TearDown() override
    {
        store->OnFileClose(KERNEL_FILE);
    }
};

} // namespace

TEST_F(CompletionTest, Function_shouldHaveAllItsFields)
{
    const auto options = BuildDefaultTranslationOptions("CL1.2");
    store->SaveHeaders();
    store->SetTranslationOptions({options, options});

    const auto results = completion->GetCompletions(KERNEL_FILE, position);

    const auto isGetChannel = [](const CompletionResult &result) { return result.label == "getChannel"; };
    const auto item = std::find_if(results.begin(), results.end(), isGetChannel);
    ASSERT_NE(item, results.end());
    EXPECT_EQ(item->itemKind, CompletionItemKind::function);
    EXPECT_EQ(item->detail, "int (uint rgb, int channel)");
    EXPECT_EQ(item->insertText, "getChannel(${1:uint rgb}, ${2:int channel})$0");
    EXPECT_TRUE(item->isSnippet);
    EXPECT_EQ(item->commitCharacters, (std::vector<std::string> {"(", ";"}));
    EXPECT_FALSE(item->deprecated);
    EXPECT_EQ(item->sortText.size(), 5);
    EXPECT_EQ(item->sortText.find_first_not_of("0123456789"), std::string::npos);
}

TEST_F(CompletionTest, DeprecatedFunction_shouldBeTagged)
{
    store->OnFileChange(KERNEL_FILE, "__attribute__((deprecated)) int old(int);\nvoid f(void) {\n    ol\n}\n");

    const auto results = completion->GetCompletions(KERNEL_FILE, {2, 6});

    ASSERT_EQ(results.size(), 1);
    EXPECT_TRUE(results.front().deprecated);
    EXPECT_EQ(results.front().tags, std::vector<unsigned> {1}); // CompletionItemTag::Deprecated
}

TEST_F(CompletionTest, CompletionAfterNonAsciiText_shouldUseUTF16Columns)
{
    store->OnFileChange(
        KERNEL_FILE,
        "int helper(int a) { return a; }\n"
        "void f(int* o) {\n"
        "    /* éé𝄞 */ o[0] = hel\n"
        "}\n");

    // The cursor is after "hel"
    auto results = completion->GetCompletions(KERNEL_FILE, {2, 25});

    EXPECT_TRUE(std::any_of(results.begin(), results.end(), [](const CompletionResult &r) { return r.label == "helper"; }));
}

TEST_F(CompletionTest, BuiltinOverloads_shouldAllBeDocumentedByTheSpecification)
{
    const auto options = BuildDefaultTranslationOptions("CL1.2");
    store->SaveHeaders();
    store->SetTranslationOptions({options, options});
    store->OnFileChange(KERNEL_FILE, "void f(float4 a) {\n    fma\n}\n");

    const auto results = completion->GetCompletions(KERNEL_FILE, {1, 7});

    const auto *entry = FindSpecEntry("fma");
    size_t overloads = 0;
    for (const auto &result : results)
    {
        if (result.label != "fma")
        {
            continue;
        }
        ++overloads;
        EXPECT_EQ(result.documentation, entry->description) << result.detail;
        EXPECT_EQ(result.reference, SpecificationUrl(entry->anchor)) << result.detail;
        EXPECT_EQ(result.detail.find("__private"), std::string::npos) << result.detail;
        EXPECT_EQ(result.insertText.find("__private"), std::string::npos) << result.insertText;
    }
    EXPECT_GT(overloads, 1);
}

TEST(CompletionJsonTest, documentationOfTheSpecification_shouldFollowTheFormatThatTheClientSupports)
{
    CompletionResult item {};
    item.documentation = "*a* and `b_c`";
    item.reference = "https://example.com";

    const auto markdown = item.toJson(true)["documentation"];
    EXPECT_EQ(markdown["kind"], "markdown");
    EXPECT_EQ(markdown["value"], "*a* and `b_c`\n\n[OpenCL C specification](https://example.com)");
    EXPECT_EQ(item.toJson(false)["documentation"], "a and b_c\n\nhttps://example.com");
}

TEST_F(CompletionTest, UserFunctionNamedAsABuiltin_shouldKeepItsOwnComment)
{
    const auto options = BuildDefaultTranslationOptions("CL1.2");
    store->SaveHeaders();
    store->SetTranslationOptions({options, options});
    store->OnFileChange(
        KERNEL_FILE,
        "struct S { int x; };\n"
        "/// mine\n"
        "int __attribute__((overloadable)) ctz(struct S s);\n"
        "void f(void) {\n    ctz\n}\n");

    const auto results = completion->GetCompletions(KERNEL_FILE, {4, 7});

    size_t own = 0;
    for (const auto &result : results)
    {
        EXPECT_EQ(result.reference, "") << result.detail;
        own += result.documentation == "mine";
    }
    EXPECT_EQ(own, 1);
}

// A user's overload is told from the built-in ones by its signature, wherever it is declared
TEST_F(CompletionTest, UserOverloadOfABuiltin_shouldLeaveTheOthersDescribed)
{
    const auto header = fs::temp_directory_path() / "ocls-completion-overload.h";
    const auto file = (fs::temp_directory_path() / "ocls-completion-overload.clcpp").string();
    std::ofstream(file) << "";
    const auto options = BuildDefaultTranslationOptions("CLC++2021");
    store->SaveHeaders();
    store->SetTranslationOptions({options, options});

    const std::string declaration = "struct S { int x; };\n/// mine\nint ctz(struct S s);\n";
    const std::vector<std::string> sources = {
        declaration,
        "extern \"C\" {\n" + declaration + "}\n",
        "namespace {\n" + declaration + "}\n",
        "#include \"ocls-completion-overload.h\"\n",
    };
    std::ofstream(header) << declaration;
    for (const auto &source : sources)
    {
        const auto line = static_cast<size_t>(std::count(source.begin(), source.end(), '\n')) + 1;
        store->OnFileOpen(file, source + "void f() {\n    ctz\n}\n");

        const auto results = completion->GetCompletions(file, {line, 7});
        store->OnFileClose(file);

        size_t own = 0, described = 0;
        for (const auto &result : results)
        {
            own += result.documentation == "mine" && result.reference.empty();
            described += !result.reference.empty();
        }
        EXPECT_EQ(own, 1) << source;
        EXPECT_GT(described, 1) << source;
        EXPECT_EQ(own + described, results.size()) << source;
    }
    fs::remove(file);
    fs::remove(header);
}

TEST_F(CompletionTest, UserMacroNamedAsABuiltin_shouldLeaveTheFunctionsDescribed)
{
    const auto options = BuildDefaultTranslationOptions("CL1.2");
    store->SaveHeaders();
    store->SetTranslationOptions({options, options});
    store->OnFileChange(KERNEL_FILE, "#define fma(a) (a)\nvoid f(void) {\n    fma\n}\n");

    const auto results = completion->GetCompletions(KERNEL_FILE, {2, 7});

    size_t macros = 0, described = 0;
    for (const auto &result : results)
    {
        const bool isMacro = result.detail == "a()" || result.detail == "(a)";
        macros += isMacro && result.reference.empty();
        described += !result.reference.empty();
    }
    EXPECT_EQ(macros, 1);
    EXPECT_GT(described, 1);
    EXPECT_EQ(macros + described, results.size());
}

TEST_F(CompletionTest, FunctionOfANamespace_shouldNotTakeTheCommentOfABuiltin)
{
    // Files are parsed as C++ for OpenCL by their extension, and have to exist
    const auto file = (fs::temp_directory_path() / "ocls-completion-test.clcpp").string();
    std::ofstream(file) << "";
    const auto options = BuildDefaultTranslationOptions("CLC++2021");
    store->SaveHeaders();
    store->SetTranslationOptions({options, options});
    store->OnFileOpen(file, "namespace mine { int fma(int a); }\nvoid f() {\n    mine::fm\n}\n");

    const auto results = completion->GetCompletions(file, {2, 12});
    store->OnFileClose(file);
    fs::remove(file);

    ASSERT_EQ(results.size(), 1);
    EXPECT_EQ(results.front().documentation, "");
}
