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
    const TranslationOptions &options, const std::string &extension, const std::string &content)
{
    const std::string kernel = TestFile(extension);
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

// The __OPENCL_C_VERSION__ a file is parsed with for a target, or the negated
// __OPENCL_CPP_VERSION__ for C++, 0 if it can't be told
int ParsedVersion(
    const LanguageTarget &target, const std::string &requestedStandard, const std::string &extension = "cl")
{
    std::string content;
    for (const int version : {120, 200, 300})
    {
        const auto value = std::to_string(version);
        content += "#if __OPENCL_C_VERSION__ == " + value + "\n#warning " + value + "\n#endif\n";
    }
    for (const int version : {100, 202100})
    {
        const auto value = std::to_string(version);
        content += "#if __OPENCL_CPP_VERSION__ == " + value + "\n#warning -" + value + "\n#endif\n";
    }

    int result = 0;
    for (const auto &message : Diagnose(BuildTranslationOptions(target, requestedStandard), extension, content))
    {
        const int version = std::atoi(message.c_str());
        result = version ? version : result;
    }
    return result;
}

const LanguageTarget target30 {"CL3.0", "CLC++", std::nullopt};
const LanguageTarget targetCXX {"CL3.0", "CLC++2021", DeviceCapabilities {{}, {}, 64, "CLC++2021"}};

} // namespace

TEST(TranslationStoreTest, BuildTranslationOptions_usesTheDeviceStandard)
{
    EXPECT_EQ(ParsedVersion(target30, ""), 300);
}

TEST(TranslationStoreTest, BuildTranslationOptions_capsTheStandardAtCL30)
{
    EXPECT_EQ(ParsedVersion({}, "CL3.1"), 300);
}

TEST(TranslationStoreTest, BuildTranslationOptions_leavesFeaturesOutOfAnOlderStandard)
{
    const LanguageTarget target {
        "CL3.0", "CLC++",
        DeviceCapabilities {
            {"cl_khr_fp64", "cl_khr_3d_image_writes"},
            {"__opencl_c_3d_image_writes", "__opencl_c_generic_address_space", "__opencl_c_images",
             "__opencl_c_pipes", "__opencl_c_read_write_images"},
            64, ""}};
    const std::string content = "kernel void k(global int* a) {}\n";

    for (const auto* standard : {"CL1.2", "CL2.0", "CL3.0"})
    {
        EXPECT_EQ(Diagnose(BuildTranslationOptions(target, standard), "cl", content), std::vector<std::string> {})
            << standard;
    }
}

TEST(TranslationStoreTest, BuildTranslationOptions_parsesClcppAsCXX)
{
    EXPECT_EQ(ParsedVersion(targetCXX, "", "clcpp"), -202100);
    EXPECT_EQ(ParsedVersion(target30, "", "clcpp"), -100);
    EXPECT_EQ(ParsedVersion({}, "", "CLCPP"), -202100);
}

TEST(TranslationStoreTest, BuildTranslationOptions_appliesARequestedCStandardToCFilesOnly)
{
    EXPECT_EQ(ParsedVersion(targetCXX, "CL1.2", "cl"), 120);
    EXPECT_EQ(ParsedVersion(targetCXX, "CL1.2", "clcpp"), -202100);
    EXPECT_EQ(ParsedVersion(targetCXX, "clc++", "cl"), -100);
    EXPECT_EQ(ParsedVersion(targetCXX, "clc++", "clcpp"), -100);
}

TEST(TranslationStoreTest, BuildTranslationOptions_keepsImagesWhenANewerStandardIsRequestedThanTheDeviceHas)
{
    // what an OpenCL 1.2 device reports: the extensions of the pairs and no features
    const LanguageTarget target {
        "CL1.2", "CLC++", DeviceCapabilities {{"cl_khr_fp64", "cl_khr_3d_image_writes"}, {}, 64, ""}};
    const std::string content = "kernel void k(read_only image2d_t i, write_only image3d_t o) {}\n";

    EXPECT_EQ(Diagnose(BuildTranslationOptions(target, "CL3.0"), "cl", content), std::vector<std::string> {});
    EXPECT_EQ(ParsedVersion(target, "CL3.0"), 300);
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
        store->SetTranslationOptions({BuildDefaultTranslationOptions(standard), {}});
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
