//
//  completion-tests.cpp
//  opencl-language-server-tests
//
//  Created by Ilia Shoshin on 3/6/26.
//

#include "completion.hpp"
#include <algorithm>
#include "spec.hpp"
#include "translation.hpp"
#include "log.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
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

// Test basic completion at a function call site
TEST_F(CompletionTest, CompletionAtFunctionCall)
{
    auto results = completion->GetCompletions(KERNEL_FILE, position);

    ASSERT_GT(results.size(), 0);

    // Find getChannel in results
    auto it =
        std::find_if(results.begin(), results.end(), [](const CompletionResult& r) { return r.label == "getChannel"; });
    ASSERT_NE(it, results.end());

    // Verify completion result properties
    EXPECT_EQ(it->itemKind, CompletionItemKind::function);
    EXPECT_FALSE(it->insertText.empty());
    EXPECT_FALSE(it->deprecated);
    EXPECT_GT(it->sortText.length(), 0);
}

// Test that results include proper sort order
TEST_F(CompletionTest, CompletionSortOrder)
{
    auto results = completion->GetCompletions(KERNEL_FILE, position);

    ASSERT_GT(results.size(), 0);

    // Verify each result has valid numeric sort text
    for (const auto& result : results)
    {
        EXPECT_GT(result.sortText.length(), 0);
        EXPECT_TRUE(std::all_of(result.sortText.begin(), result.sortText.end(), [](char c) { return std::isdigit(c); }))
            << "sortText should be all digits: " << result.sortText;
    }
}

// Test completion item kinds are properly mapped
TEST_F(CompletionTest, CompletionItemKinds)
{
    auto results = completion->GetCompletions(KERNEL_FILE, position);

    ASSERT_GT(results.size(), 0);

    // Check that we have at least one function
    auto hasFunctions = std::any_of(results.begin(), results.end(), [](const CompletionResult& r) {
        return r.itemKind == CompletionItemKind::function;
    });
    EXPECT_TRUE(hasFunctions);

    // All items should have a valid kind
    for (const auto& result : results)
    {
        EXPECT_GE(static_cast<unsigned>(result.itemKind), 0);
        EXPECT_LE(static_cast<unsigned>(result.itemKind), 25);
    }
}

// Test that function completions have commit characters
TEST_F(CompletionTest, FunctionCommitCharacters)
{
    auto results = completion->GetCompletions(KERNEL_FILE, position);

    auto it =
        std::find_if(results.begin(), results.end(), [](const CompletionResult& r) { return r.label == "getChannel"; });
    ASSERT_NE(it, results.end());

    // Functions should have commit characters
    ASSERT_GT(it->commitCharacters.size(), 0);
    EXPECT_EQ(it->commitCharacters[0], "(");
}

// Test completion has all required fields
TEST_F(CompletionTest, CompletionResultFields)
{
    auto results = completion->GetCompletions(KERNEL_FILE, position);

    ASSERT_GT(results.size(), 0);

    for (const auto& result : results)
    {
        EXPECT_FALSE(result.label.empty());
        EXPECT_GT(result.sortText.length(), 0);
        EXPECT_FALSE(result.insertText.empty());
        // detail and documentation may be empty for some items
        EXPECT_GE(static_cast<unsigned>(result.itemKind), 0);
    }
}

// Test tags for deprecated items
TEST_F(CompletionTest, DeprecatedTags)
{
    auto results = completion->GetCompletions(KERNEL_FILE, position);

    for (const auto& result : results)
    {
        if (result.deprecated)
        {
            // If deprecated, should have tag 1 (Deprecated)
            ASSERT_GT(result.tags.size(), 0);
            EXPECT_EQ(result.tags[0], 1); // CompletionItemTag::Deprecated
        }
    }
}

// Test that results have detail information for functions
TEST_F(CompletionTest, FunctionDetail)
{
    auto results = completion->GetCompletions(KERNEL_FILE, position);

    auto it =
        std::find_if(results.begin(), results.end(), [](const CompletionResult& r) { return r.label == "getChannel"; });

    if (it != results.end() && it->itemKind == CompletionItemKind::function)
    {
        // Detail should contain parameter info or return type
        // (may be empty if not available from clang)
        EXPECT_TRUE(!it->detail.empty() || it->insertText.find("()") != std::string::npos);
    }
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

TEST_F(CompletionTest, BuiltinOverloads_shouldAllBeDocumented_withoutThePrivateAddressSpace)
{
    const auto options = BuildDefaultTranslationOptions("CL1.2");
    store->SaveHeaders();
    store->SetTranslationOptions({options, options});
    store->OnFileChange(KERNEL_FILE, "void f(float4 a) {\n    fma\n}\n");

    const auto results = completion->GetCompletions(KERNEL_FILE, {1, 7});

    size_t overloads = 0;
    for (const auto &result : results)
    {
        if (result.label != "fma")
        {
            continue;
        }
        ++overloads;
        EXPECT_NE(result.documentation.find("correctly rounded"), std::string::npos) << result.detail;
        EXPECT_EQ(result.detail.find("__private"), std::string::npos) << result.detail;
        EXPECT_EQ(result.insertText.find("__private"), std::string::npos) << result.insertText;
    }
    EXPECT_GT(overloads, 1);
}

TEST_F(CompletionTest, Builtin_shouldBeDocumentedByTheSpecification)
{
    const auto options = BuildDefaultTranslationOptions("CL1.2");
    store->SaveHeaders();
    store->SetTranslationOptions({options, options});
    store->OnFileChange(KERNEL_FILE, "void f(float4 a) {\n    fma\n}\n");

    const auto results = completion->GetCompletions(KERNEL_FILE, {1, 7});

    const auto isFma = [](const CompletionResult &result) { return result.label == "fma"; };
    const auto fma = std::find_if(results.begin(), results.end(), isFma);
    ASSERT_NE(fma, results.end());
    EXPECT_EQ(fma->documentation, FindSpecEntry("fma")->description);
    EXPECT_EQ(fma->reference, SpecificationUrl(FindSpecEntry("fma")->anchor));

    const auto markdown = fma->toJson(true)["documentation"];
    EXPECT_EQ(markdown["kind"], "markdown");
    EXPECT_NE(markdown["value"].get<std::string>().find("*c* with"), std::string::npos);
    const auto plain = fma->toJson(false)["documentation"].get<std::string>();
    EXPECT_NE(plain.find("sum of c with"), std::string::npos);
    EXPECT_NE(plain.find("\n\n" + fma->reference), std::string::npos);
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
