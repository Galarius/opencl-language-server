//
//  formatting-tests.cpp
//  opencl-language-server-tests
//

#include "formatting.hpp"
#include "translation-mock.hpp"

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <llvm/Support/ConvertUTF.h>

using namespace ocls;
using namespace nlohmann;
namespace fs = std::filesystem;

namespace {

class FormatterTest : public ::testing::Test
{
protected:
    std::shared_ptr<::testing::NiceMock<TranslationUnitStoreMock>> store =
        std::make_shared<::testing::NiceMock<TranslationUnitStoreMock>>();
    std::shared_ptr<IFormatter> formatter = CreateFormatter(store);
    std::string document;
    // Each test has its own folder, as `ctest -j` runs them at the same time
    fs::path dir = fs::temp_directory_path() /
                   (std::string("ocls-formatting-tests-") +
                    ::testing::UnitTest::GetInstance()->current_test_info()->name());

    void SetUp() override
    {
        fs::remove_all(dir);
        fs::create_directories(dir);
    }

    void TearDown() override
    {
        fs::remove_all(dir);
    }

    // Applies edits to ASCII or UTF-8 text the way an LSP client does (UTF-16 positions)
    static std::string Apply(std::string content, const json &edits)
    {
        const auto toOffset = [&content](const json &position) {
            size_t offset = 0;
            for (size_t line = 0; line < position["line"].get<size_t>(); ++line)
            {
                offset = content.find('\n', offset) + 1;
            }
            const auto character = position["character"].get<size_t>();
            for (size_t units = 0;;)
            {
                // A position past the end of a line defaults back to its end, as LSP says
                const bool isLineEnd = offset == content.size() || content[offset] == '\r' || content[offset] == '\n';
                if (isLineEnd || units >= character)
                {
                    break;
                }
                // A 4 byte character takes a surrogate pair in UTF-16
                const auto length = llvm::getNumBytesForUTF8(static_cast<llvm::UTF8>(content[offset]));
                units += length == 4 ? 2 : 1;
                offset += length;
            }
            return offset;
        };
        for (auto it = edits.rbegin(); it != edits.rend(); ++it)
        {
            const size_t start = toOffset((*it)["range"]["start"]);
            const size_t end = toOffset((*it)["range"]["end"]);
            content.replace(start, end - start, (*it)["newText"].get<std::string>());
        }
        return content;
    }

    json GetEdits(const std::string &content, const std::optional<ocls::utils::Range> &range = std::nullopt)
    {
        document = content;
        ON_CALL(*store, GetContent(::testing::_)).WillByDefault(::testing::Return(&document));
        return formatter->Format((dir / "kernel.cl").string(), range);
    }

    std::string Format(const std::string &content, const std::optional<ocls::utils::Range> &range = std::nullopt)
    {
        return Apply(content, GetEdits(content, range));
    }

    static ocls::utils::Range Range(size_t startLine, size_t startCharacter, size_t endLine, size_t endCharacter)
    {
        return {{startLine, startCharacter}, {endLine, endCharacter}};
    }
};

} // namespace

TEST_F(FormatterTest, Format_whenDocumentIsNotOpen_shouldReturnNull)
{
    EXPECT_TRUE(formatter->Format((dir / "kernel.cl").string(), std::nullopt).is_null());
}

TEST_F(FormatterTest, Format_withVisualStudioFallback_shouldUseIt)
{
    formatter->SetStyle("", "Visual Studio");

    EXPECT_EQ(Format("void a(){\nint x=1;}\n"), "void a()\n{\n    int x = 1;\n}\n");
}

TEST_F(FormatterTest, Format_withConfigurationFile_shouldUseIt)
{
    std::ofstream(dir / ".clang-format") << "BasedOnStyle: LLVM\nSpaceBeforeAssignmentOperators: false\n";

    EXPECT_EQ(Format("void a(){int x=1;}\n"), "void a() { int x= 1; }\n");
}

TEST_F(FormatterTest, Format_whenCRLFIncludesAreSorted_shouldKeepLineEndings)
{
    EXPECT_EQ(Format("#include \"b.h\"\r\n#include \"a.h\"\r\n"), "#include \"a.h\"\r\n#include \"b.h\"\r\n");
}

TEST_F(FormatterTest, Format_whenEncodingIsUnsupported_shouldThrow)
{
    // A UTF-16 byte order mark
    EXPECT_THROW(Format("\xFF\xFE"), std::runtime_error);
}

TEST_F(FormatterTest, Format_withRange_shouldOnlyFormatSelectedLines)
{
    // The selection ends at the beginning of the third line, so that line stays as is
    EXPECT_EQ(
        Format("int a=1;\nint b=2;\nint c=3;\n", Range(1, 0, 2, 0)), "int a=1;\nint b = 2;\nint c=3;\n");
    EXPECT_EQ(
        formatter->FormatText((dir / "kernel.cl").string(), Range(1, 0, 2, 0)), "int a=1;\nint b = 2;\nint c=3;\n");

    // A lone "\r" is a line break too. Like `clang-format`, LibFormat writes "\r\n" next to the selection.
    document = "int a=1;\rint b=2;\rint c=3;\r";
    EXPECT_EQ(
        formatter->FormatText((dir / "kernel.cl").string(), Range(1, 0, 2, 0)),
        "int a=1;\r\nint b = 2;\r\nint c=3;\r");
}

TEST_F(FormatterTest, Format_withNonAsciiText_shouldReturnUTF16Positions)
{
    const std::string content = "/* \xC3\xA9 \xF0\x9F\x98\x80 */ int a=1;\n";

    const auto edits = GetEdits(content);

    ASSERT_FALSE(edits.empty());
    // "/* é 😀 */ int a" takes 16 UTF-16 code units
    EXPECT_EQ(edits[0]["range"]["start"], (json {{"line", 0}, {"character", 16}}));
    EXPECT_EQ(Apply(content, edits), "/* \xC3\xA9 \xF0\x9F\x98\x80 */ int a = 1;\n");
}

TEST_F(FormatterTest, Format_withCRLF_shouldKeepLineEndings)
{
    formatter->SetStyle("", "Visual Studio");

    EXPECT_EQ(Format("void a(){\r\nint x=1;\r\n}\r\n"), "void a()\r\n{\r\n    int x = 1;\r\n}\r\n");
}

TEST_F(FormatterTest, Format_withInvalidStyle_shouldThrow)
{
    formatter->SetStyle("{NoSuchOption: 1}", "");

    EXPECT_THROW(Format("int a;\n"), std::runtime_error);
}
