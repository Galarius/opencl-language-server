//
//  hover-tests.cpp
//  opencl-language-server-tests
//
//  Created by Ilia Shoshin on 12/27/26.
//

#include "hover.hpp"
#include "spec.hpp"
#include "symbol.hpp"
#include "translation.hpp"
#include "utils.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>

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

// The section of the specification about a function
std::string SpecificationOf(const char *name)
{
    return std::string(OPENCL_C_SPECIFICATION_URL) + "#" + std::string(FindSpecEntry(name)->anchor);
}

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

TEST_F(HoverTest, BuiltinOverload_shouldShowWhatTheSpecificationSays)
{
    const auto result = hover->GetHover(KERNEL_FILE, {6, 12});

    ASSERT_TRUE(result);
    EXPECT_EQ(result->signature, "float4 fma(float4, float4, float4)");
    EXPECT_EQ(result->documentation, FindSpecEntry("fma")->description);
    EXPECT_NE(utils::WithoutMarkdown(result->notes).find("generic type name gentype"), std::string::npos);
    EXPECT_EQ(result->reference, SpecificationOf("fma"));
}

TEST_F(HoverTest, ConversionOfAnyType_shouldShowTheSpecificationOfConversions)
{
    store->OnFileChange(KERNEL_FILE, "void f(float x) { convert_int_sat_rte(x); }\n");

    const auto result = hover->GetHover(KERNEL_FILE, {0, 22});

    ASSERT_TRUE(result);
    EXPECT_EQ(result->reference, SpecificationOf("convert_destType"));
}

TEST_F(HoverTest, UserFunctionNamedAsABuiltin_shouldShowItsOwnComment)
{
    // An overload of a function that the specification describes
    store->OnFileChange(
        KERNEL_FILE,
        "struct S { int x; };\n"
        "/// mine\n"
        "int __attribute__((overloadable)) ctz(struct S s);\n"
        "void f(struct S s) { ctz(s); }\n");

    const auto result = hover->GetHover(KERNEL_FILE, {3, 22});

    ASSERT_TRUE(result);
    EXPECT_EQ(result->documentation, "mine");
    EXPECT_EQ(result->notes, "");
    EXPECT_EQ(result->reference, "");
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
    EXPECT_EQ(result->reference, SpecificationOf("read_pipe"));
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

TEST_F(HoverTest, BuiltinThatIsAnOperator_shouldShowWhatTheSpecificationSays)
{
    const auto options = BuildDefaultTranslationOptions("CL2.0");
    store->SetTranslationOptions({options, options});
    store->OnFileChange(
        KERNEL_FILE,
        "void f(global int* g) {\n"
        "    to_global(g); to_local(g); to_private(g); vec_step(int4);\n"
        "    to_global(); // to_global\n"
        "}\n");

    const std::pair<const char *, utils::Position> calls[] = {
        {"to_global", {1, 6}},
        {"to_local", {1, 20}},
        {"to_private", {1, 33}},
        {"vec_step", {1, 49}},
        {"to_global", {2, 6}}};
    for (const auto &[name, position] : calls)
    {
        const auto result = hover->GetHover(KERNEL_FILE, position);

        ASSERT_TRUE(result) << name;
        EXPECT_EQ(result->signature, FindSpecEntry(name)->prototypes) << name;
        EXPECT_EQ(result->documentation, FindSpecEntry(name)->description) << name;
        EXPECT_EQ(result->reference, SpecificationOf(name)) << name;
    }
    EXPECT_FALSE(hover->GetHover(KERNEL_FILE, {2, 22})); // in the comment
}

TEST_F(HoverTest, UserSymbolNamedAsAnOperator_shouldShowItsOwnComment)
{
    store->OnFileChange(
        KERNEL_FILE,
        "enum E { to_local = 1, /** enum constant */ to_private };\n"
        "/** empty macro */\n"
        "#define to_global\n"
        "void f(void) { to_private; }\n");

    const std::pair<utils::Position, const char *> symbols[] = {
        {{0, 46}, "enum constant"}, {{3, 17}, "enum constant"}, {{2, 10}, "empty macro"}};
    for (const auto &[position, comment] : symbols)
    {
        const auto result = hover->GetHover(KERNEL_FILE, position);

        ASSERT_TRUE(result) << position.line << ":" << position.character;
        EXPECT_EQ(result->documentation, comment);
        EXPECT_EQ(result->reference, "");
    }
}

TEST_F(HoverTest, MacroComment_shouldBeRightAboveOrAfterItsLastLine)
{
    store->OnFileChange(
        KERNEL_FILE,
        "/** @file of the project */\n"
        "\n"
        "#define WIDTH 8\n"
        "#define SUM(a, b) \\\n"
        "    ((a) + (b)) ///< after the last line\n"
        "void f(void) { WIDTH; SUM(1, 2); }\n");

    const std::pair<utils::Position, const char *> macros[] = {{{5, 16}, ""}, {{5, 23}, "after the last line"}};
    for (const auto &[position, comment] : macros)
    {
        const auto result = hover->GetHover(KERNEL_FILE, position);

        ASSERT_TRUE(result) << position.character;
        EXPECT_EQ(result->documentation, comment) << position.character;
    }
}

TEST_F(HoverTest, UserSymbols_shouldShowTheirComments)
{
    store->OnFileChange(
        KERNEL_FILE,
        "/** macro */\n"                                  // 0
        "#define LIMIT 10\n"                              // 1
        "/// lines of\n"                                  // 2
        "/// a macro\n"                                   // 3
        "#define TWICE(x) ((x) * 2)\n"                    // 4
        "#define SIZE 4 ///< after it\n"                  // 5
        "#define NEXT 5\n"                                // 6
        "int a; /** about a */\n"                         // 7
        "#define BARE 1\n"                                // 8
        "/** struct */\n"                                 // 9
        "struct Point { int x; /**< field */ };\n"        // 10
        "/** union */\n"                                  // 11
        "union Bits { int i; };\n"                        // 12
        "/// typedef\n"                                   // 13
        "typedef struct Point point_t;\n"                 // 14
        "/// enum\n"                                      // 15
        "enum Color { RED /**< constant */ };\n"          // 16
        "void f(void) {\n"                                // 17
        "    LIMIT; TWICE(1); SIZE; NEXT; BARE;\n"        // 18
        "    struct Point p; p.x; union Bits b;\n"        // 19
        "    point_t q; enum Color c = RED;\n"            // 20
        "}\n");

    const std::pair<utils::Position, const char *> symbols[] = {
        {{18, 5}, "macro"},
        {{18, 12}, "lines of\na macro"},
        {{18, 22}, "after it"},
        {{18, 28}, ""},
        {{18, 34}, ""},
        {{19, 12}, "struct"},
        {{19, 22}, "field"},
        {{19, 31}, "union"},
        {{20, 5}, "typedef"},
        {{20, 21}, "enum"},
        {{20, 31}, "constant"}};
    for (const auto &[position, comment] : symbols)
    {
        const auto result = hover->GetHover(KERNEL_FILE, position);

        ASSERT_TRUE(result) << position.line << ":" << position.character;
        EXPECT_EQ(result->documentation, comment) << position.line << ":" << position.character;
    }
}

TEST_F(HoverTest, MacroComments_shouldBeToldApartFromCodeAndStrings)
{
    store->OnFileChange(
        KERNEL_FILE,
        "/** about a */\n"
        "int a;\n"
        "// a stray end */\n"
        "#define STRAY 1\n"
        "#define URL \"///< not a comment\"\n"
        "/** about /* nesting */\n"
        "#define NESTED 2\n"
        "void f(void) { STRAY; URL; NESTED; }\n");

    const std::pair<utils::Position, const char *> macros[] = {
        {{7, 16}, ""}, {{7, 23}, ""}, {{7, 28}, "about /* nesting"}};
    for (const auto &[position, comment] : macros)
    {
        const auto result = hover->GetHover(KERNEL_FILE, position);

        ASSERT_TRUE(result) << position.character;
        EXPECT_EQ(result->documentation, comment) << position.character;
    }
}

TEST_F(HoverTest, UserSymbolsOfCpp_shouldShowTheirComments)
{
    const std::string file = (fs::temp_directory_path() / "hover.clcpp").string();
    const std::string source = "/// namespace\n"                                    // 0
                               "namespace geo {\n"                                  // 1
                               "/// class\n"                                        // 2
                               "class Circle {\n"                                   // 3
                               "public:\n"                                          // 4
                               "    /// constructor\n"                              // 5
                               "    Circle(int r) : radius(r) {}\n"                 // 6
                               "    /// method\n"                                   // 7
                               "    int area() const { return radius; }\n"          // 8
                               "    /// static method\n"                            // 9
                               "    static int unit() { return 1; }\n"              // 10
                               "    int radius; ///< member\n"                      // 11
                               "};\n"                                               // 12
                               "/// template\n"                                     // 13
                               "template <typename T> T twice(T v) { return v; }\n" // 14
                               "/// alias\n"                                        // 15
                               "using Disc = Circle;\n"                             // 16
                               "}\n"                                                // 17
                               "void f() {\n"                                       // 18
                               "    geo::Circle c(2);\n"                            // 19
                               "    c.area(); c.radius; geo::Circle::unit();\n"     // 20
                               "    geo::twice(1); geo::Disc d(1);\n"               // 21
                               "}\n";
    std::ofstream(file) << source;
    const auto options = BuildDefaultTranslationOptions("CL2.0");
    const auto cppOptions = BuildDefaultTranslationOptions("CLC++");
    store->SetTranslationOptions({options, cppOptions});
    store->OnFileOpen(file, source);

    const std::pair<utils::Position, const char *> symbols[] = {
        {{19, 5}, "namespace"},
        {{19, 10}, "class"},
        {{6, 6}, "constructor"},
        {{20, 7}, "method"},
        {{20, 17}, "member"},
        {{20, 38}, "static method"},
        {{21, 10}, "template"},
        {{21, 25}, "alias"}};
    for (const auto &[position, comment] : symbols)
    {
        const auto result = hover->GetHover(file, position);

        ASSERT_TRUE(result) << position.line << ":" << position.character;
        EXPECT_EQ(result->documentation, comment) << position.line << ":" << position.character;
    }
    store->OnFileClose(file);
    fs::remove(file);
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
    const Hover value {"int f(void)", "a * b\nsecond", "see:\n\n    x_y", "https://example.com", {{1, 2}, {1, 3}}};

    const auto markdown = value.toJson(true);
    EXPECT_EQ(markdown["contents"]["kind"], "markdown");
    EXPECT_EQ(
        markdown["contents"]["value"],
        "```opencl\nint f(void)\n```\n\na \\* b  \nsecond"
        "\n\n---\n\nsee:  \n  \n&nbsp;&nbsp;&nbsp;&nbsp;x\\_y"
        "\n\n[OpenCL C specification](https://example.com)");
    EXPECT_EQ(markdown["range"]["start"]["character"], 2);

    const auto plain = value.toJson(false);
    EXPECT_EQ(plain["contents"]["kind"], "plaintext");
    EXPECT_EQ(plain["contents"]["value"], "int f(void)\n\na * b\nsecond\n\nsee:\n\n    x_y\n\nhttps://example.com");
}

TEST(HoverJsonTest, markdownOfTheSpecification_shouldNotBeEscaped)
{
    const Hover value {"int f(void)", "*a* and `b_c`", "d\\_e", "", {}, true};

    const auto markdown = value.toJson(true);
    EXPECT_EQ(markdown["contents"]["value"], "```opencl\nint f(void)\n```\n\n*a* and `b_c`\n\n---\n\nd\\_e");

    const auto plain = value.toJson(false);
    EXPECT_EQ(plain["contents"]["value"], "int f(void)\n\na and b_c\n\nd_e");
}
