//
//  diagnostics-parser-tests.cpp
//  opencl-language-server-tests
//
//  Created by Ilia Shoshin on 13/8/23.
//

#include "diagnostics.hpp"
#include "utils.hpp"

#include <filesystem>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>


using namespace ocls;
using namespace nlohmann;

class DiagnosticsParserRegexTest
    : public ::testing::TestWithParam<std::tuple<std::string, std::string, long, long, DiagnosticSeverity, std::string>>
{};

TEST_P(DiagnosticsParserRegexTest, CheckRegexParsing)
{
    auto [input, expectedSource, expectedLine, expectedCol, expectedSeverity, expectedMessage] = GetParam();
    std::regex r("^(.*):(\\d+):(\\d+): ((fatal )?error|warning|note): (.*)$");
    std::smatch match;
    EXPECT_TRUE(std::regex_search(input, match, r));

    auto parser = CreateDiagnosticsParser();
    auto [source, line, col, severity, message] = parser->ParseMatch(match);

    EXPECT_EQ(source, expectedSource);
    EXPECT_EQ(expectedLine, line);
    EXPECT_EQ(expectedCol, col);
    EXPECT_EQ(expectedSeverity, severity);
    EXPECT_EQ(expectedMessage, message);
}

INSTANTIATE_TEST_SUITE_P(
    DiagnosticsParserTest,
    DiagnosticsParserRegexTest,
    ::testing::Values(
        std::make_tuple(
            "<program source>:12:5: warning: no previous prototype for function 'getChannel'",
            "<program source>",
            11,
            4,
            DiagnosticSeverity::warning,
            "no previous prototype for function 'getChannel'"),
        std::make_tuple(
            "<program source>:16:27: error: use of undeclared identifier 'r'",
            "<program source>",
            15,
            26,
            DiagnosticSeverity::error,
            "use of undeclared identifier 'r'"),
        std::make_tuple(
            "<custom source>:100:2: fatal error: unexpected end of file",
            "<custom source>",
            99,
            1,
            DiagnosticSeverity::error,
            "unexpected end of file"),
        std::make_tuple(
            "<sample source>:5:14: note: reference missing for citation",
            "<sample source>",
            4,
            13,
            DiagnosticSeverity::information,
            "reference missing for citation")));

TEST(ParseDiagnosticsTest, NoDiagnosticMessages)
{
    std::string log = "This is a regular log with no diagnostic message.";
    auto parser = CreateDiagnosticsParser();
    auto result = parser->ParseDiagnostics(log, {"TestName", ""}, 10);
    EXPECT_EQ(result.size(), 0);
}

TEST(ParseDiagnosticsTest, SingleDiagnosticMessage)
{
    std::string log = "<program source>:12:5: warning: no previous prototype for function 'getChannel'";
    nlohmann::json expectedResult = R"([
        {
            "source": "TestName",
            "range": {
                "start": {
                    "line": 11,
                    "character": 4
                },
                "end": {
                    "line": 11,
                    "character": 4
                }
            },
            "severity": 2,
            "message": "no previous prototype for function 'getChannel'"
        }
    ])"_json;
    auto parser = CreateDiagnosticsParser();
    auto result = parser->ParseDiagnostics(log, {"TestName", ""}, 10);
    EXPECT_EQ(result, expectedResult);
}

TEST(ParseDiagnosticsTest, MultipleDiagnosticMessages)
{
    std::string log = "<program source>:12:5: warning: no previous prototype for function 'getChannel'\n"
                      "<program source>:16:27: error: use of undeclared identifier 'r'";
    nlohmann::json expectedResult = R"([
        {
            "source": "TestName",
            "range": {
                "start": {
                    "line": 11,
                    "character": 4
                },
                "end": {
                    "line": 11,
                    "character": 4
                }
            },
            "severity": 2,
            "message": "no previous prototype for function 'getChannel'"
        },
        {
            "source": "TestName",
            "range": {
                "start": {
                    "line": 15,
                    "character": 26
                },
                "end": {
                    "line": 15,
                    "character": 26
                }
            },
            "severity": 1,
            "message": "use of undeclared identifier 'r'"
        }
    ])"_json;
    auto parser = CreateDiagnosticsParser();
    auto result = parser->ParseDiagnostics(log, {"TestName", ""}, 10);
    EXPECT_EQ(result, expectedResult);
}

TEST(ParseDiagnosticsTest, ExceedProblemsLimit)
{
    std::string log = "<program source>:12:5: warning: no previous prototype for function 'getChannel'\n"
                      "<program source>:16:27: error: use of undeclared identifier 'r'\n"
                      "<program source>:25:7: warning: no previous prototype for function 'quadric'\n";
    nlohmann::json expectedResult = R"([
        {
            "source": "TestName",
            "range": {
                "start": {
                    "line": 11,
                    "character": 4
                },
                "end": {
                    "line": 11,
                    "character": 4
                }
            },
            "severity": 2,
            "message": "no previous prototype for function 'getChannel'"
        },
        {
            "source": "TestName",
            "range": {
                "start": {
                    "line": 15,
                    "character": 26
                },
                "end": {
                    "line": 15,
                    "character": 26
                }
            },
            "severity": 1,
            "message": "use of undeclared identifier 'r'"
        }
    ])"_json;
    auto parser = CreateDiagnosticsParser();
    auto result = parser->ParseDiagnostics(log, {"TestName", ""}, 2);
    EXPECT_EQ(result, expectedResult);
}

TEST(ParseDiagnosticsTest, MalformedDiagnosticMessage)
{
    std::string log = "<sample source>:5:14: reference missing for citation";
    auto parser = CreateDiagnosticsParser();
    auto result = parser->ParseDiagnostics(log, {"TestName", ""}, 10);
    EXPECT_EQ(result.size(), 0);
}

TEST(ParseDiagnosticsTest, AttachesNotesThatCannotBeShownToTheirProblem)
{
    const std::string log = "input.cl:3:8: error: use of undeclared identifier 'x1y'\n"
                            "input.cl:1:19: note: expanded from macro 'CAT'\n"
                            "<scratch space>:4:1: note: expanded from here\n"
                            "<built-in>:403:13: note: expanded from macro 'fma'\n"
                            "/remapped/opencl-c.h:14013:13: note: 'atomic_or' declared here\n"
                            "C:\\cache/opencl-c-base.h:5:1: note: declared here\n"
                            "include/user.h:1:6: note: 'helper' declared here\n";
    const Source source {"TestName", "\n\n/*\u00e4*/ x\n"};

    // the attached notes don't count toward the limit
    auto result = CreateDiagnosticsParser()->ParseDiagnostics(log, source, 3);

    ASSERT_EQ(result.size(), 3);
    EXPECT_EQ(result[1]["message"], "expanded from macro 'CAT'");
    EXPECT_EQ(result[2]["message"], "'helper' declared here");
    const auto& notes = result[0]["relatedInformation"];
    ASSERT_EQ(notes.size(), 4);
    EXPECT_EQ(notes[0]["message"], "<scratch space>: expanded from here");
    EXPECT_EQ(notes[1]["message"], "<built-in>: expanded from macro 'fma'");
    EXPECT_EQ(notes[2]["message"], "opencl-c.h: 'atomic_or' declared here");
    EXPECT_EQ(notes[3]["message"], "opencl-c-base.h: declared here");
    const auto path = std::filesystem::absolute("TestName").string();
    EXPECT_EQ(notes[0]["location"]["uri"], utils::FilePathToUri(path));
    // where the error is, in UTF-16 code units
    EXPECT_EQ(notes[0]["location"]["range"]["start"], (nlohmann::json {{"line", 2}, {"character", 6}}));
}

TEST(ParseDiagnosticsTest, PutsAnErrorOfAnOpenCLHeaderOnTheFirstLine)
{
    const std::string log = "/remapped/opencl-c.h:7957:21: error: expected identifier or '('\n";

    auto result = CreateDiagnosticsParser()->ParseDiagnostics(log, {"TestName", ""}, 10);

    ASSERT_EQ(result.size(), 1);
    EXPECT_EQ(result[0]["range"]["start"], (nlohmann::json {{"line", 0}, {"character", 0}}));
    EXPECT_EQ(result[0]["message"], "opencl-c.h: expected identifier or '('");
    EXPECT_EQ(result[0]["severity"], 1);
}
