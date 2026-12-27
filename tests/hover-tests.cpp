//
//  hover-tests.cpp
//  opencl-language-server-tests
//
//  Created by Ilia Shoshin on 12/27/26.
//

#include "hover.hpp"
#include "symbol.hpp"
#include "translation.hpp"
#include "utils.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <filesystem>

using namespace ocls;
using namespace testing;

namespace fs = std::filesystem;

namespace {

const std::string KERNEL_FILE = (fs::path(__FILE__).parent_path() / "fixtures" / "kernel.cl").make_preferred().string();

// Lines and columns of the hovers below are 0-based
const std::string SOURCE = "#define SCALE(x) ((x) * 2)\n"                              // 0
                           "/**\n"                                                     // 1
                           " * \\brief Adds one to *a*.\n"                             // 2
                           " */\n"                                                     // 3
                           "int increment(int a) { return a + 1; }\n"                  // 4
                           "__kernel void f(__global float4* v, __global int* o) {\n"  // 5
                           "    v[0] = fma(v[1], v[2], v[3]);\n"                       // 6
                           "    o[0] = SCALE(increment(o[1]));\n"                      // 7
                           "    barrier(CLK_LOCAL_MEM_FENCE);\n"                       // 8
                           "    /* é𝄞 */ o[2] = increment(2); printf(\"%d\", o[2]);\n" // 9
                           "}\n";                                                      // 10

class HoverTest : public ::testing::Test
{
protected:
    std::shared_ptr<ITranslationUnitStore> store;
    std::shared_ptr<IHover> hover;

    void SetUp() override
    {
        auto options = BuildDefaultTranslationOptions("CL1.2");
        store = CreateTranslationUnitStore();
        store->SaveHeaders();
        store->SetTranslationOptions({options, options});
        hover = CreateHover(store);
        store->OnFileOpen(KERNEL_FILE, SOURCE);
    }

    void TearDown() override
    {
        store->OnFileClose(KERNEL_FILE);
    }
};

} // namespace

TEST_F(HoverTest, UserFunction_shouldShowItsDeclarationAndComment)
{
    const auto result = hover->GetHover(KERNEL_FILE, {7, 20});

    ASSERT_TRUE(result);
    EXPECT_EQ(result->signature, "int increment(int a)");
    EXPECT_EQ(result->documentation, "Adds one to *a*.");
    EXPECT_EQ(result->reference, "");
    EXPECT_EQ(result->range.start.character, 17);
    EXPECT_EQ(result->range.end.character, 26);
}

TEST_F(HoverTest, BuiltinOverload_shouldShowTheCommentOfItsName_andTheSpecification)
{
    const auto result = hover->GetHover(KERNEL_FILE, {6, 12});

    ASSERT_TRUE(result);
    EXPECT_EQ(result->signature, "float4 fma(float4, float4, float4)");
    EXPECT_NE(result->documentation.find("correctly rounded"), std::string::npos);
    EXPECT_EQ(result->reference, OPENCL_C_SPECIFICATION_URL);
}

TEST_F(HoverTest, VariadicBuiltin_shouldShowItsEllipsis)
{
    const auto result = hover->GetHover(KERNEL_FILE, {9, 35});

    ASSERT_TRUE(result);
    EXPECT_NE(result->signature.find("printf("), std::string::npos);
    EXPECT_NE(result->signature.find(", ...)"), std::string::npos);
}

TEST_F(HoverTest, CallThatFitsNoOverload_shouldShowTheFirstOne_andCountTheOthers)
{
    store->OnFileChange(KERNEL_FILE, "void f(float x) { fma(x); }\n");

    const auto result = hover->GetHover(KERNEL_FILE, {0, 19});

    ASSERT_TRUE(result);
    EXPECT_EQ(result->signature.rfind("float fma(float, float, float)\n// and ", 0), 0);
}

TEST_F(HoverTest, PrivateAddressSpace_shouldBeLeftOut)
{
    store->OnFileChange(KERNEL_FILE, "void f(float* p) { vload4(0, p); }\n");

    const auto result = hover->GetHover(KERNEL_FILE, {0, 20});

    ASSERT_TRUE(result);
    EXPECT_EQ(result->signature, "float4 vload4(size_t, const float *)");
}

TEST_F(HoverTest, FunctionWithoutDeclaration_shouldShowItsName)
{
    auto options = BuildDefaultTranslationOptions("CL2.0");
    store->SetTranslationOptions({options, options});
    store->OnFileChange(KERNEL_FILE, "kernel void f(read_only pipe int p) { int v; read_pipe(p, &v); }\n");

    const auto result = hover->GetHover(KERNEL_FILE, {0, 47});

    ASSERT_TRUE(result);
    EXPECT_EQ(result->signature, "read_pipe(...)");
    EXPECT_EQ(result->reference, OPENCL_C_SPECIFICATION_URL);
}

TEST_F(HoverTest, Macros_shouldShowTheirDefinition)
{
    const auto user = hover->GetHover(KERNEL_FILE, {7, 12});
    const auto builtin = hover->GetHover(KERNEL_FILE, {8, 14});

    ASSERT_TRUE(user);
    ASSERT_TRUE(builtin);
    EXPECT_EQ(user->signature, "#define SCALE(x) ((x) * 2)");
    EXPECT_EQ(builtin->signature.rfind("#define CLK_LOCAL_MEM_FENCE ", 0), 0);
    EXPECT_EQ(builtin->reference, OPENCL_C_SPECIFICATION_URL);
}

TEST_F(HoverTest, Columns_shouldBeCountedInUTF16)
{
    // 21 UTF-16 code units, but 24 bytes, precede the call
    const auto result = hover->GetHover(KERNEL_FILE, {9, 21});

    ASSERT_TRUE(result);
    EXPECT_EQ(result->signature, "int increment(int a)");
    EXPECT_EQ(result->range.start.character, 21);
}

TEST_F(HoverTest, CaretAfterAName_shouldDescribeIt)
{
    const auto result = hover->GetHover(KERNEL_FILE, {7, 26});

    ASSERT_TRUE(result);
    EXPECT_EQ(result->signature, "int increment(int a)");
    EXPECT_EQ(result->range.start.character, 17);
}

TEST_F(HoverTest, SymbolWithNothingToShow_shouldHaveNoHover)
{
    store->OnFileChange(KERNEL_FILE, "void f(void) { goto end; end: ; }\n");

    EXPECT_FALSE(hover->GetHover(KERNEL_FILE, {0, 21}));
}

TEST_F(HoverTest, ImageParameter_shouldHaveItsAccessQualifierOnce)
{
    store->OnFileChange(KERNEL_FILE, "void f(read_only image2d_t image) { image; }\n");

    const auto result = hover->GetHover(KERNEL_FILE, {0, 37});

    ASSERT_TRUE(result);
    EXPECT_EQ(result->signature, "read_only image2d_t image");
}

TEST_F(HoverTest, PipeParameter_shouldHaveItsAccessQualifierOnce)
{
    const auto options = BuildDefaultTranslationOptions("CL2.0");
    store->SetTranslationOptions({options, options});
    store->OnFileChange(KERNEL_FILE, "void f(read_only pipe int p) { p; }\n");

    const auto result = hover->GetHover(KERNEL_FILE, {0, 31});

    ASSERT_TRUE(result);
    EXPECT_EQ(result->signature, "read_only pipe int p");
}

TEST_F(HoverTest, BuiltinThatReturnsAnUnnamedVector_shouldNameItsType)
{
    store->OnFileChange(
        KERNEL_FILE,
        "void f(read_only image2d_t i, sampler_t s) {\n"
        "    read_imagef(i, s, (int2)(0));\n"
        "    read_imageui(i, s, (int2)(0));\n"
        "}\n");

    const auto floats = hover->GetHover(KERNEL_FILE, {1, 6});
    const auto unsignedInts = hover->GetHover(KERNEL_FILE, {2, 6});

    ASSERT_TRUE(floats && unsignedInts);
    EXPECT_EQ(floats->signature, "float4 read_imagef(read_only image2d_t, sampler_t, int2)");
    EXPECT_EQ(unsignedInts->signature, "uint4 read_imageui(read_only image2d_t, sampler_t, int2)");
}

TEST_F(HoverTest, CommentAfterADeclaration_shouldBeShownWithoutItsMarker)
{
    store->OnFileChange(KERNEL_FILE, "int flag; ///< the flag\nvoid f(void) { flag = 1; }\n");

    const auto result = hover->GetHover(KERNEL_FILE, {1, 15});

    ASSERT_TRUE(result);
    EXPECT_EQ(result->documentation, "the flag");
}

TEST_F(HoverTest, ConstantInitializer_shouldBeShownAsWritten)
{
    store->OnFileChange(KERNEL_FILE, "void f(void) { float limit = M_PI_F; limit; }\n");

    const auto result = hover->GetHover(KERNEL_FILE, {0, 37});

    ASSERT_TRUE(result);
    EXPECT_EQ(result->signature, "float limit = M_PI_F");
}

TEST(WithoutPrivateTest, shouldKeepTheNamesThatContainTheWord)
{
    EXPECT_EQ(WithoutPrivate("void f(__private int *__private)"), "void f(int *)");
    EXPECT_EQ(WithoutPrivate("int is__private"), "int is__private");
    EXPECT_EQ(WithoutPrivate("int __private_count"), "int __private_count");
}

TEST_F(HoverTest, AnythingButAnIdentifier_shouldHaveNoHover)
{
    EXPECT_FALSE(hover->GetHover(KERNEL_FILE, {5, 1}));  // __kernel
    EXPECT_FALSE(hover->GetHover(KERNEL_FILE, {6, 0}));  // indentation
    EXPECT_FALSE(hover->GetHover(KERNEL_FILE, {7, 9}));  // =
    EXPECT_FALSE(hover->GetHover(KERNEL_FILE, {50, 0})); // past the end
}

TEST(HoverJsonTest, shouldFollowTheFormatThatTheClientSupports)
{
    const Hover value {"int f(void)", "a * b\nsecond", "https://example.com", {{1, 2}, {1, 3}}};

    const auto markdown = value.toJson(true);
    EXPECT_EQ(markdown["contents"]["kind"], "markdown");
    EXPECT_EQ(
        markdown["contents"]["value"],
        "```opencl\nint f(void)\n```\n\na \\* b  \nsecond\n\n[OpenCL C specification](https://example.com)");
    EXPECT_EQ(markdown["range"]["start"]["character"], 2);

    const auto plain = value.toJson(false);
    EXPECT_EQ(plain["contents"]["kind"], "plaintext");
    EXPECT_EQ(plain["contents"]["value"], "int f(void)\n\na * b\nsecond\n\nhttps://example.com");
}
