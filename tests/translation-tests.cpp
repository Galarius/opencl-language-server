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

} // namespace

TEST(TranslationStoreTest, SetTranslationOptions_parsesTheOpenFilesAnew)
{
    const std::string kernel = TestFile("cl");
    std::ofstream(kernel) << "kernel void k() {}\n";
    auto store = CreateTranslationUnitStore();
    store->SetTranslationOptions(BuildDefaultTranslationOptions("CL3.0"));
    store->OnFileOpen(kernel, "kernel void k() {}\n");

    store->SetTranslationOptions(BuildDefaultTranslationOptions("CL1.2"));

    EXPECT_NE(store->GetTranslationUnit(kernel), nullptr);
    fs::remove(kernel);
}
