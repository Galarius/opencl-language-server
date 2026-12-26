//
//  translation-tests.cpp
//  opencl-language-server-tests
//

#include "translation.hpp"

#include <gmock/gmock.h>
#include <filesystem>
#include <fstream>

using namespace ocls;

namespace fs = std::filesystem;

namespace {

// A file of the running test only, so that tests can run in parallel
std::string TestFile(const std::string &extension)
{
    const auto *test = ::testing::UnitTest::GetInstance()->current_test_info();
    return (fs::temp_directory_path() / (std::string("ocls-") + test->name() + "." + extension)).string();
}

// The messages that libclang has for a file
std::vector<std::string> Diagnose(
    const std::vector<std::string> &options, const std::string &content)
{
    const std::string kernel = TestFile("cl");
    std::ofstream(kernel) << content;

    auto store = CreateTranslationUnitStore();
    store->SaveHeaders();
    store->SetTranslationOptions(options);
    store->OnFileOpen(kernel, content);

    std::vector<std::string> messages;
    CXTranslationUnit tu = store->GetTranslationUnit(kernel);
    EXPECT_NE(tu, nullptr);
    for (unsigned i = 0; tu && i < clang_getNumDiagnostics(tu); ++i)
    {
        CXDiagnostic diagnostic = clang_getDiagnostic(tu, i);
        CXString spelling = clang_getDiagnosticSpelling(diagnostic);
        messages.emplace_back(clang_getCString(spelling));
        clang_disposeString(spelling);
        clang_disposeDiagnostic(diagnostic);
    }
    store->OnFileClose(kernel);
    fs::remove(kernel);
    return messages;
}

// The __OPENCL_C_VERSION__ a file is parsed with for a target, 0 if it can't be told
int ParsedVersion(const LanguageTarget &target, const std::string &requestedStandard)
{
    std::string content;
    for (const int version : {120, 200, 300})
    {
        const auto value = std::to_string(version);
        content += "#if __OPENCL_C_VERSION__ == " + value + "\n#warning " + value + "\n#endif\n";
    }

    int result = 0;
    for (const auto &message : Diagnose(BuildTranslationOptions(target, requestedStandard), content))
    {
        const int version = std::atoi(message.c_str());
        result = version ? version : result;
    }
    return result;
}

const LanguageTarget target30 {"CL3.0"};

} // namespace

TEST(TranslationStoreTest, BuildTranslationOptions_usesTheDeviceStandard)
{
    EXPECT_EQ(ParsedVersion(target30, ""), 300);
}

TEST(TranslationStoreTest, BuildTranslationOptions_prefersTheRequestedStandard)
{
    EXPECT_EQ(ParsedVersion(target30, "CL1.2"), 120);
}

TEST(TranslationStoreTest, BuildTranslationOptions_capsTheStandardAtCL30)
{
    EXPECT_EQ(ParsedVersion({}, "CL3.1"), 300);
}

TEST(TranslationStoreTest, BuildTranslationOptions_ignoresAStandardThatLibclangRejects)
{
    for (const auto* standard : {"CL2.2", "bogus"})
    {
        EXPECT_EQ(ParsedVersion(target30, standard), 300) << standard;
    }
}

// a parse that fails altogether would give no version
TEST(TranslationStoreTest, SupportedCLStandards_areAcceptedByLibclang)
{
    for (const auto& standard : GetSupportedCLStandards())
    {
        const std::string kernel = TestFile("cl");
        std::ofstream(kernel) << "kernel void k() {}\n";
        auto store = CreateTranslationUnitStore();
        store->SetTranslationOptions(BuildDefaultTranslationOptions(standard));
        store->OnFileOpen(kernel, "kernel void k() {}\n");

        EXPECT_NE(store->GetTranslationUnit(kernel), nullptr) << standard;
        fs::remove(kernel);
    }
}

TEST(TranslationStoreTest, BuildTranslationOptions_offersTheNewestVersionWithoutADevice)
{
    EXPECT_EQ(ParsedVersion({}, ""), 300);
}

TEST(TranslationStoreTest, SetTranslationOptions_parsesTheOpenFilesAnew)
{
    const std::string kernel = TestFile("cl");
    std::ofstream(kernel) << "kernel void k() {}\n";
    auto store = CreateTranslationUnitStore();
    store->SetTranslationOptions(BuildTranslationOptions(target30, ""));
    store->OnFileOpen(kernel, "kernel void k() {}\n");

    store->SetTranslationOptions(BuildTranslationOptions(target30, "CL1.2"));

    EXPECT_NE(store->GetTranslationUnit(kernel), nullptr);
    fs::remove(kernel);
}
