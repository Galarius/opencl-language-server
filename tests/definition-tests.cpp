//
//  definition-tests.hpp
//  opencl-language-server-tests
//
//  Created by Ilia Shoshin on 7/04/26.
//

#include "definition.hpp"
#include "translation.hpp"
#include "utils.hpp"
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
const std::string KERNEL_FILE = (fs::path(TEST_FIXTURE_DIR) / "kernel.cl").make_preferred().string();
// 0-based, as in LSP. Editor line 8: "int getChannel(uint rgb, int channel);"
const ocls::utils::Position position {7, 7};

class DefinitionTest : public ::testing::Test
{
protected:
    std::shared_ptr<IDefinition> definition;
    std::shared_ptr<ITranslationUnitStore> store;

    void SetUp() override
    {
        std::string fileContent;
        std::ifstream f(KERNEL_FILE);
        if (f.is_open())
        {
            fileContent.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        }
        auto options = BuildDefaultTranslationOptions("cl1.2");
        store = CreateTranslationUnitStore();
        store->SaveHeaders(); // without opencl-c.h, the 'GetDefinitions' cascades into broken cursor resolution
        store->SetTranslationOptions({options, options});
        definition = CreateDefinition(store);
        
        store->OnFileOpen(KERNEL_FILE, fileContent);
    }
    
    void TearDown() override
    {
        store->OnFileClose(KERNEL_FILE);
    }
};

} // namespace

// Test basic definition at a function call site
TEST_F(DefinitionTest, DefinitionAtFunctionCall)
{
    auto results = definition->GetDefinitions(KERNEL_FILE, position);
    ASSERT_GT(results.size(), 0);

    auto r = results.front();
    ASSERT_EQ(r.uri, ocls::utils::FilePathToUri(KERNEL_FILE));
    ASSERT_EQ(r.range.start.line, 23);
    ASSERT_EQ(r.range.start.character, 0);
    ASSERT_EQ(r.range.end.line, 34);
    ASSERT_EQ(r.range.end.character, 1);
    ASSERT_EQ(r.selectionRange.start.line, 23);
    ASSERT_EQ(r.selectionRange.start.character, 4);
    ASSERT_EQ(r.selectionRange.end.line, 23);
    ASSERT_EQ(r.selectionRange.end.character, 14);
}

TEST_F(DefinitionTest, DefinitionWithNonAsciiText_shouldUseUTF16Columns)
{
    store->OnFileChange(
        KERNEL_FILE,
        "/* é */ int helper(int a) { return a; }\n"
        "__kernel void f(__global int* o) {\n"
        "    /* éé𝄞 */ o[0] = helper(1);\n"
        "}\n");

    // 22 UTF-16 code units, but 26 bytes, precede the call
    auto results = definition->GetDefinitions(KERNEL_FILE, {2, 22});
    ASSERT_EQ(results.size(), 1);

    const auto &selection = results.front().selectionRange;
    EXPECT_EQ(selection.start.line, 0);
    EXPECT_EQ(selection.start.character, 12);
    EXPECT_EQ(selection.end.character, 18);
}
