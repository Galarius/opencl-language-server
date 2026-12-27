//
//  declaration-tests.hpp
//  opencl-language-server-tests
//
//  Created by Ilia Shoshin on 7/04/26.
//

#include "declaration.hpp"
#include "translation.hpp"
#include "utils.hpp"
#include "log.hpp"

#include <functional>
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
// 0-based, as in LSP. Editor line 28: "            return PM_RED(rgb);"
const ocls::utils::Position position {27, 22};

class DeclarationTest : public ::testing::Test
{
protected:
    std::shared_ptr<IDeclaration> declaration;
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
        declaration = CreateDeclaration(store);
        
        store->OnFileOpen(KERNEL_FILE, fileContent);
    }
    
    void TearDown() override
    {
        store->OnFileClose(KERNEL_FILE);
    }
};

} // namespace

// Test basic declaration at a function call site
TEST_F(DeclarationTest, DeclarationAtFunctionCall)
{
    auto results = declaration->GetDeclarations(KERNEL_FILE, position);
    ASSERT_GT(results.size(), 0);

    auto r = results.front();
    ASSERT_EQ(r.uri, ocls::utils::FilePathToUri(KERNEL_FILE));
    ASSERT_EQ(r.range.start.line, 12);
    ASSERT_EQ(r.range.start.character, 8);
    ASSERT_EQ(r.range.end.line, 12);
    ASSERT_EQ(r.range.end.character, 48);
    ASSERT_EQ(r.selectionRange.start.line, 12);
    ASSERT_EQ(r.selectionRange.start.character, 8);
    ASSERT_EQ(r.selectionRange.end.line, 12);
    ASSERT_EQ(r.selectionRange.end.character, 14);
}

namespace {

// Which built-ins called in fixtures/features.cl resolve to the embedded header
struct ResolvedBuiltins
{
    bool atomicFetchAdd = false; // an optional one
    bool getGlobalID = false;    // one that every device has
};

DeviceCapabilities AtomicCapableDevice(uint32_t addressBits)
{
    return {
        {"cl_khr_fp64", "cl_APPLE_gl_sharing"},
        {"__opencl_c_atomic_order_seq_cst", "__opencl_c_atomic_scope_device", "__opencl_c_generic_address_space"},
        addressBits,
        ""};
}

ResolvedBuiltins Resolve(const std::function<void(ITranslationUnitStore &)> &configure)
{
    const std::string kernel = (fs::path(TEST_FIXTURE_DIR) / "features.cl").make_preferred().string();
    std::ifstream f(kernel);
    EXPECT_TRUE(f.is_open());
    const std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());

    auto store = CreateTranslationUnitStore();
    store->SaveHeaders();
    configure(*store);
    store->OnFileOpen(kernel, content);

    auto declaration = CreateDeclaration(store);
    const auto resolves = [&](const utils::Position &position) {
        auto results = declaration->GetDeclarations(kernel, position);
        return !results.empty() && results.front().uri.find("opencl-c.h") != std::string::npos;
    };
    // 0-based: the two calls
    const ResolvedBuiltins result {resolves({2, 4}), resolves({3, 4})};
    store->OnFileClose(kernel);
    return result;
}

ResolvedBuiltins Resolve(const DeviceCapabilities &capabilities)
{
    return Resolve([&](ITranslationUnitStore &store) {
        store.SetTranslationOptions(BuildTranslationOptions({"CL3.0", "CLC++", capabilities}, ""));
    });
}

} // namespace

TEST(DeclarationFeatureTest, ResolvesOptionalBuiltinWithoutDevice)
{
    const auto result = Resolve([](ITranslationUnitStore &store) { store.SetTranslationOptions(BuildTranslationOptions({}, "")); });

    EXPECT_TRUE(result.atomicFetchAdd);
    EXPECT_TRUE(result.getGlobalID);
}

TEST(DeclarationFeatureTest, ResolvesOptionalBuiltinTheDeviceSupports)
{
    EXPECT_TRUE(Resolve(AtomicCapableDevice(64)).atomicFetchAdd);
    EXPECT_TRUE(Resolve(AtomicCapableDevice(32)).atomicFetchAdd);
}

TEST(DeclarationFeatureTest, DoesNotResolveBuiltinTheDeviceLacks)
{
    // the device has no images either, whose declarations make the header fail to compile
    const auto result = Resolve(DeviceCapabilities {});

    EXPECT_FALSE(result.atomicFetchAdd);
    EXPECT_TRUE(result.getGlobalID);
}

TEST_F(DeclarationTest, CaretAfterAName_shouldFindItsDeclaration)
{
    // Between PM_RED and its parenthesis
    EXPECT_EQ(declaration->GetDeclarations(KERNEL_FILE, {27, 25}).size(), 1);
}

TEST_F(DeclarationTest, CallThatFitsNoOverload_shouldGoToTheFirstOne)
{
    store->OnFileChange(KERNEL_FILE, "void f(float x) { fma(x); }\n");

    const auto results = declaration->GetDeclarations(KERNEL_FILE, {0, 19});

    ASSERT_EQ(results.size(), 1);
    EXPECT_NE(results.front().uri.find("opencl-c.h"), std::string::npos);
}
