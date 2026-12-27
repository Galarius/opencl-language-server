//
//  lsp-event-handler-tests.cpp
//  opencl-language-server-tests
//
//  Created by Ilia Shoshin on 7/25/23.
//

#include "lsp.hpp"
#include "utils.hpp"
#include "exit-handler-mock.hpp"
#include "jsonrpc-mock.hpp"
#include "translation-mock.hpp"
#include "diagnostics-mock.hpp"
#include "completion-mock.hpp"
#include "definition-mock.hpp"
#include "typedef-mock.hpp"
#include "declaration-mock.hpp"
#include "hover-mock.hpp"
#include "formatting-mock.hpp"
#include "generator-mock.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <tuple>

using namespace ocls;
using namespace nlohmann;

namespace {

class LSPTest : public ::testing::Test
{
protected:
    std::shared_ptr<JsonRPCMock> mockJsonRPC;
    std::shared_ptr<TranslationUnitStoreMock> mockStore;
    std::shared_ptr<DiagnosticsMock> mockDiagnostics;
    std::shared_ptr<CompletionMock> mockCompletion;
    std::shared_ptr<DefinitionMock> mockDefinition;
    std::shared_ptr<TypeDefinitionMock> mockTypeDefinition;
    std::shared_ptr<DeclarationMock> mockDeclaration;
    std::shared_ptr<HoverMock> mockHover;
    std::shared_ptr<FormatterMock> mockFormatter;
    std::shared_ptr<GeneratorMock> mockGenerator;
    std::shared_ptr<ExitHandlerMock> mockExitHandler;
    std::shared_ptr<ILSPServerEventsHandler> handler;

    void SetUp() override
    {
        mockJsonRPC = std::make_shared<JsonRPCMock>();
        mockStore = std::make_shared<TranslationUnitStoreMock>();
        mockDiagnostics = std::make_shared<DiagnosticsMock>();
        mockCompletion = std::make_shared<CompletionMock>();
        mockDefinition = std::make_shared<DefinitionMock>();
        mockTypeDefinition = std::make_shared<TypeDefinitionMock>();
        mockDeclaration = std::make_shared<DeclarationMock>();
        mockHover = std::make_shared<HoverMock>();
        mockFormatter = std::make_shared<FormatterMock>();
        mockGenerator = std::make_shared<GeneratorMock>();
        mockExitHandler = std::make_shared<ExitHandlerMock>();

        auto device = ocls::Device(12345678, "Some Device", 128, "3.0");

        ON_CALL(*mockGenerator, GenerateID()).WillByDefault(::testing::Return("12345678"));
        ON_CALL(*mockDiagnostics, GetDevice()).WillByDefault(::testing::Return(device));

        handler = CreateLSPEventsHandler(mockJsonRPC, mockStore, mockDiagnostics, mockCompletion, mockDefinition, mockTypeDefinition, mockDeclaration, mockHover, mockFormatter, mockGenerator, mockExitHandler);
    }

    std::tuple<std::string, std::string> GetTestSource() const
    {
        std::string uri = "kernel.cl";
        std::string content =
            R"(__kernel void add(__global double* a, __global double* b, __global double* c, const unsigned int n) {
            int id = get_global_id(0);
            if (id < n) {
                c[id] = a[id] + b[id];
            }
        })";
        return std::make_tuple(uri, content);
    }

    nlohmann::json GetTestDiagnostics(const std::string& uri) const
    {
        return {
            {{"source", uri},
             {"range",
              {
                  {"start",
                   {
                       {"line", 1},
                       {"character", 1},
                   }},
                  {"end",
                   {
                       {"line", 1},
                       {"character", 2},
                   }},
                  {"severity", 2},
                  {"message", "message"},
              }}}};
    }

    nlohmann::json GetTestDiagnosticsResponse(const std::string& uri) const
    {
        return {
            {"method", "textDocument/publishDiagnostics"},
            {"params",
             {
                 {"uri", uri},
                 {"diagnostics", GetTestDiagnostics(uri)},
             }}};
    }
};

} // namespace


// OnInitialize

TEST_F(LSPTest, OnInitialize_shouldBuildResponse_andCallDiagnosticsSetters)
{
    nlohmann::json testData = R"({
        "params": {
            "capabilities": {
                "workspace": {
                    "configuration": true,
                    "didChangeConfiguration": {"dynamicRegistration": true}
                }
            },
            "initializationOptions": {
                "configuration": {
                    "buildOptions": [ "-I", "/usr/local/include" ],
                    "maxNumberOfProblems": 10,
                    "deviceID": 1,
                    "formattingStyle": "Google"
                }
            }
        },
        "id": 1
    })"_json;

    nlohmann::json expectedResponse = R"({
        "id": 1,
        "result": {
            "capabilities": {
                "textDocumentSync": {
                    "openClose": true,
                    "change": 1,
                    "willSave": false,
                    "willSaveWaitUntil": false,
                    "save": false
                },
                "completionProvider": {
                    "resolveProvider": true,
                    "triggerCharacters": [".", ":"]
                },
                "definitionProvider": true,
                "typeDefinitionProvider": true,
                "hoverProvider": true,
                "declarationProvider": true,
                "documentFormattingProvider": true,
                "documentRangeFormattingProvider": true
            }
        }
    })"_json;

    EXPECT_CALL(
        *mockDiagnostics, SetBuildOptions(testData["params"]["initializationOptions"]["configuration"]["buildOptions"]))
        .Times(1);
    EXPECT_CALL(*mockDiagnostics, SetMaxProblemsCount(10)).Times(1);
    EXPECT_CALL(*mockDiagnostics, SetOpenCLDevice(1)).Times(1);
    EXPECT_CALL(*mockFormatter, SetStyle("Google", "")).Times(1);

    handler->OnInitialize(testData);
    auto response = handler->GetNextResponse();

    EXPECT_TRUE(response.has_value());
    EXPECT_EQ(*response, expectedResponse);
}

TEST_F(LSPTest, OnInitialize_shouldPassRelatedInformationSupportToDiagnostics)
{
    ::testing::InSequence sequence;
    EXPECT_CALL(*mockDiagnostics, SetRelatedInformationSupport(true));
    EXPECT_CALL(*mockDiagnostics, SetRelatedInformationSupport(false));

    handler->OnInitialize(
        R"({"id": "1", "params": {"capabilities": {"textDocument": {"publishDiagnostics": {"relatedInformation": true}}}}})"_json);
    handler->OnInitialize(R"({"id": "2", "params": {"capabilities": {}}})"_json);
}

TEST_F(LSPTest, OnInitialize_withMissingConfigurationFields_shouldBuildResponse_andNotCallDiagnosticsSetters)
{
    nlohmann::json testData = R"({
        "params": {
            "capabilities": {
                "workspace": {
                    "configuration": true,
                    "didChangeConfiguration": {"dynamicRegistration": true}
                }
            },
            "initializationOptions": {
                "configuration": {

                }
            }
        },
        "id": "1"
    })"_json;

    nlohmann::json expectedResponse = R"({
        "id": "1",
        "result": {
            "capabilities": {
                "textDocumentSync": {
                    "openClose": true,
                    "change": 1,
                    "willSave": false,
                    "willSaveWaitUntil": false,
                    "save": false
                },
                "completionProvider": {
                    "resolveProvider": true,
                    "triggerCharacters": [".", ":"]
                },
                "definitionProvider": true,
                "typeDefinitionProvider": true,
                "hoverProvider": true,
                "declarationProvider": true,
                "documentFormattingProvider": true,
                "documentRangeFormattingProvider": true
            }
        }
    })"_json;

    handler->OnInitialize(testData);
    auto response = handler->GetNextResponse();

    EXPECT_TRUE(response.has_value());
    EXPECT_EQ(*response, expectedResponse);
}

// OnInitialized

TEST_F(LSPTest, OnInitialized_withDidChangeConfigurationSupport_shouldBuildResponse)
{
    nlohmann::json initData = R"({
        "params": {
            "capabilities": {
                "workspace": {
                    "didChangeConfiguration": {"dynamicRegistration": true}
                }
            },
            "initializationOptions": {
                "configuration": {
                }
            }
        },
        "id": "1"
    })"_json;

    nlohmann::json expectedResponse = R"({
        "id": "12345678",
        "method": "client/registerCapability",
        "params": {
            "registrations": [{
                "id": "12345678",
                "method": "workspace/didChangeConfiguration"
            }]
        }
    })"_json;

    handler->OnInitialize(initData);
    handler->GetNextResponse();

    EXPECT_CALL(*mockGenerator, GenerateID()).Times(2);

    handler->OnInitialized({});
    auto response = handler->GetNextResponse();

    EXPECT_TRUE(response.has_value());
    EXPECT_EQ(*response, expectedResponse);
}

TEST_F(LSPTest, OnInitialized_withoutDidChangeConfigurationSupport_shouldNotBuildResponse)
{
    nlohmann::json initData = R"({
        "params": {
            "capabilities": {
                "workspace": {
                    "didChangeConfiguration": {"dynamicRegistration": false}
                }
            },
            "initializationOptions": {
                "configuration": {
                }
            }
        },
        "id": "1"
    })"_json;

    handler->OnInitialize(initData);
    handler->GetNextResponse();

    handler->OnInitialized(R"({"id": "1"})"_json);
    auto response = handler->GetNextResponse();

    EXPECT_FALSE(response.has_value());
}

// BuildDiagnosticsRespond

TEST_F(LSPTest, BuildDiagnosticsRespond_shouldBuildResponse)
{
    auto [uri, content] = GetTestSource();
    auto expectedDiagnostics = GetTestDiagnostics(uri);
    auto expectedResponse = GetTestDiagnosticsResponse(uri);
    auto filePath = utils::UriToFilePath(uri);

    ON_CALL(*mockDiagnostics, GetDiagnostics(testing::_)).WillByDefault(::testing::Return(expectedDiagnostics));
    EXPECT_CALL(*mockDiagnostics, GetDiagnostics(Source {uri, content})).Times(1);

    handler->BuildDiagnosticsRespond(uri, filePath, content);
    auto response = handler->GetNextResponse();

    EXPECT_TRUE(response.has_value());
    EXPECT_EQ(*response, expectedResponse);
}

TEST_F(LSPTest, BuildDiagnosticsRespond_withException_shouldReplyWithError)
{
    auto [uri, content] = GetTestSource();
    auto filePath = utils::UriToFilePath(uri);
    Source expectedSource {uri, content};

    ON_CALL(*mockDiagnostics, GetDiagnostics(testing::_))
        .WillByDefault(::testing::Throw(std::runtime_error("Exception")));
    EXPECT_CALL(*mockDiagnostics, GetDiagnostics(expectedSource)).Times(1);
    EXPECT_CALL(*mockJsonRPC, WriteError(JRPCErrorCode::InternalError, "Failed to get diagnostics: Exception"))
        .Times(1);

    handler->BuildDiagnosticsRespond(uri, filePath, content);
}

// OnTextOpen

TEST_F(LSPTest, OnTextOpen_shouldBuildResponse)
{
    auto [uri, content] = GetTestSource();
    auto expectedDiagnostics = GetTestDiagnostics(uri);
    auto expectedResponse = GetTestDiagnosticsResponse(uri);
    nlohmann::json request = {{"params", {{"textDocument", {{"uri", uri}, {"text", content}}}}}};

    ON_CALL(*mockDiagnostics, GetDiagnostics(testing::_)).WillByDefault(::testing::Return(expectedDiagnostics));
    EXPECT_CALL(*mockDiagnostics, GetDiagnostics(Source {uri, content})).Times(1);

    handler->OnTextOpen(request);
    auto response = handler->GetNextResponse();

    EXPECT_TRUE(response.has_value());
    EXPECT_EQ(*response, expectedResponse);
}

// OnTextChanged

TEST_F(LSPTest, OnTextChanged_shouldBuildResponse)
{
    auto [uri, content] = GetTestSource();
    auto expectedDiagnostics = GetTestDiagnostics(uri);
    auto expectedResponse = GetTestDiagnosticsResponse(uri);
    nlohmann::json request = {
        {"params",
         {{"textDocument",
           {
               {"uri", uri},
           }},
          {"contentChanges", {{{"text", content}}}}}}};

    ON_CALL(*mockDiagnostics, GetDiagnostics(testing::_)).WillByDefault(::testing::Return(expectedDiagnostics));
    EXPECT_CALL(*mockDiagnostics, GetDiagnostics(Source {uri, content})).Times(1);

    handler->OnTextChanged(request);
    auto response = handler->GetNextResponse();

    EXPECT_TRUE(response.has_value());
    EXPECT_EQ(*response, expectedResponse);
}

// OnConfiguration

TEST_F(LSPTest, OnConfiguration_shouldUpdateSettings)
{
    nlohmann::json data = R"({
        "result": [
            ["-I", "/usr/local/include"],
            100,
            1,
            "LLVM",
            null
        ]
    })"_json;

    EXPECT_CALL(*mockDiagnostics, SetBuildOptions(R"(["-I", "/usr/local/include"])"_json)).Times(1);
    EXPECT_CALL(*mockDiagnostics, SetMaxProblemsCount(100)).Times(1);
    EXPECT_CALL(*mockFormatter, SetStyle("LLVM", "")).Times(1);
    EXPECT_CALL(*mockDiagnostics, SetOpenCLDevice(1)).Times(1);

    handler->OnConfiguration(data);
}

// GetConfiguration

TEST_F(LSPTest, GetConfiguration_whenHasConfigurationCapabilityNotSet_shouldDoNothing)
{
    handler->GetConfiguration();
    EXPECT_FALSE(handler->GetNextResponse().has_value());
}

TEST_F(LSPTest, GetConfiguration_whenHasConfigurationCapability_shouldBuildResponse)
{
    nlohmann::json initialData = R"({
        "params": {
            "capabilities": {
                "workspace": {
                    "configuration": true,
                    "didChangeConfiguration": {"dynamicRegistration": true}
                }
            },
            "initializationOptions": {
                "configuration": {

                }
            }
        },
        "id": "1"
    })"_json;

    nlohmann::json expectedResponse = R"({
        "id": "12345678",
        "method": "workspace/configuration",
        "params": {
            "items": [
                {"section": "OpenCL.server.buildOptions"},
                {"section": "OpenCL.server.maxNumberOfProblems"},
                {"section": "OpenCL.server.deviceID"},
                {"section": "OpenCL.server.formattingStyle"},
                {"section": "OpenCL.server.formattingFallbackStyle"}
            ]
        }
    })"_json;

    EXPECT_CALL(*mockGenerator, GenerateID()).Times(1);

    handler->OnInitialize(initialData);
    handler->GetNextResponse();
    handler->GetConfiguration();

    auto response = handler->GetNextResponse();
    EXPECT_TRUE(response.has_value());
    EXPECT_EQ(*response, expectedResponse);
}

// OnRespond

TEST_F(LSPTest, OnRespond_whenConfigurationRespond_shouldUpdateSettings)
{
    nlohmann::json initialData = R"({
        "params": {
            "capabilities": {
                "workspace": {
                    "configuration": true,
                    "didChangeConfiguration": {"dynamicRegistration": true}
                }
            },
            "initializationOptions": {
                "configuration": {

                }
            }
        },
        "id": "1"
    })"_json;

    nlohmann::json data = R"({
        "id": "12345678",
        "result": [
            ["-I", "/usr/local/include"],
            100,
            1,
            "LLVM",
            null
        ]
    })"_json;

    EXPECT_CALL(*mockGenerator, GenerateID()).Times(1);
    EXPECT_CALL(*mockDiagnostics, SetBuildOptions(R"(["-I", "/usr/local/include"])"_json)).Times(1);
    EXPECT_CALL(*mockDiagnostics, SetMaxProblemsCount(100)).Times(1);
    EXPECT_CALL(*mockFormatter, SetStyle("LLVM", "")).Times(1);
    EXPECT_CALL(*mockDiagnostics, SetOpenCLDevice(1)).Times(1);

    handler->OnInitialize(initialData);
    handler->GetNextResponse();
    handler->GetConfiguration();
    handler->GetNextResponse();
    handler->OnRespond(data);
    handler->OnRespond(data); // the second call shouldn't trigger settings update
}

TEST_F(LSPTest, OnRespond_whenFormattingSettingsAreNull_shouldKeepInitializationOptions)
{
    EXPECT_CALL(*mockGenerator, GenerateID()).WillOnce(::testing::Return("1"));
    EXPECT_CALL(*mockFormatter, SetStyle("Google", "")).Times(2);

    handler->OnInitialize(R"({"params": {
        "capabilities": {"workspace": {"configuration": true}},
        "initializationOptions": {"configuration": {"formattingStyle": "Google"}}}, "id": "0"})"_json);
    handler->GetConfiguration();
    handler->OnRespond(R"({"id": "1", "result": [null, null, null, null, null]})"_json);
}

// OnFormatting

TEST_F(LSPTest, OnFormatting_shouldRespondWithEdits)
{
    EXPECT_CALL(*mockFormatter, Format(::testing::_, ::testing::Eq(std::nullopt)))
        .WillOnce(::testing::Return(nlohmann::json::array()));

    handler->OnFormatting(R"({"id": 1, "params": {"textDocument": {"uri": "kernel.cl"}}})"_json);

    EXPECT_EQ(*handler->GetNextResponse(), R"({"id": 1, "result": []})"_json);
}

TEST_F(LSPTest, OnFormatting_withRange_shouldPassItToFormatter)
{
    std::optional<ocls::utils::Range> range;
    EXPECT_CALL(*mockFormatter, Format)
        .WillOnce(::testing::DoAll(::testing::SaveArg<1>(&range), ::testing::Return(nlohmann::json::array())));

    handler->OnFormatting(
        R"({"id": 1, "params": {"textDocument": {"uri": "kernel.cl"},
            "range": {"start": {"line": 1, "character": 2}, "end": {"line": 3, "character": 4}}}})"_json);

    ASSERT_TRUE(range.has_value());
    EXPECT_EQ(range->start.line, 1u);
    EXPECT_EQ(range->start.character, 2u);
    EXPECT_EQ(range->end.line, 3u);
    EXPECT_EQ(range->end.character, 4u);
}

TEST_F(LSPTest, OnFormatting_whenFormatterThrows_shouldReturnError)
{
    EXPECT_CALL(*mockFormatter, Format).WillOnce(::testing::Throw(std::runtime_error("Invalid style")));

    handler->OnFormatting(R"({"id": 1, "params": {"textDocument": {"uri": "kernel.cl"}}})"_json);

    const auto response = *handler->GetNextResponse();
    EXPECT_EQ(response["id"], 1);
    EXPECT_TRUE(response.contains("error"));
    // Whether to show the error is up to the client
    EXPECT_FALSE(handler->GetNextResponse().has_value());
}

// Failed requests

TEST_F(LSPTest, OnDefinition_whenItThrows_shouldOnlyReturnError)
{
    EXPECT_CALL(*mockDefinition, GetDefinitions).WillOnce(::testing::Throw(std::runtime_error("Exception")));

    handler->OnDefinition(
        R"({"id": 1, "params": {"textDocument": {"uri": "kernel.cl"}, "position": {"line": 0, "character": 0}}})"_json);

    const auto response = *handler->GetNextResponse();
    EXPECT_EQ(response["id"], 1);
    EXPECT_TRUE(response.contains("error"));
    EXPECT_FALSE(handler->GetNextResponse().has_value());
}

TEST_F(LSPTest, OnCompletion_whenItThrows_shouldReturnError)
{
    EXPECT_CALL(*mockCompletion, GetCompletions).WillOnce(::testing::Throw(std::runtime_error("Exception")));

    handler->OnCompletion(
        R"({"id": 1, "params": {"textDocument": {"uri": "kernel.cl"}, "position": {"line": 0, "character": 0}}})"_json);

    const auto response = *handler->GetNextResponse();
    EXPECT_EQ(response["id"], 1);
    EXPECT_TRUE(response.contains("error"));
}

// OnShutdown

TEST_F(LSPTest, OnShutdown_shouldBuildResponse)
{
    nlohmann::json data = R"({
        "id": "12345678"
    })"_json;
    nlohmann::json expectedResponse = R"({
        "id": "12345678",
        "result": null
    })"_json;

    handler->OnShutdown(data);

    auto response = handler->GetNextResponse();
    EXPECT_TRUE(response.has_value());
    EXPECT_EQ(*response, expectedResponse);
}

// OnExit

TEST_F(LSPTest, OnExit_shouldExitWithFailureByDefault)
{
    EXPECT_CALL(*mockExitHandler, OnExit(EXIT_FAILURE)).Times(1);
    handler->OnExit();
}

TEST_F(LSPTest, OnExit_shouldExitWithSuccessAfterShutdownCall)
{
    nlohmann::json data = R"({
        "id": "12345678"
    })"_json;
    handler->OnShutdown(data);
    EXPECT_CALL(*mockExitHandler, OnExit(EXIT_SUCCESS)).Times(1);
    handler->OnExit();
}

TEST_F(LSPTest, OnConfiguration_shouldSetTranslationOptionsWithTheRequestedStandard)
{
    nlohmann::json data = R"({"result": [["-cl-std=CL1.2"], 100, 1, "LLVM", ""]})"_json;
    EXPECT_CALL(*mockDiagnostics, GetRequestedCLStandard()).WillOnce(::testing::Return("CL1.2"));
    const auto withStandard =
        ::testing::Field(&ocls::TranslationOptions::c, ::testing::Contains("-cl-std=CL1.2"));
    EXPECT_CALL(*mockStore, SetTranslationOptions(withStandard)).Times(1);

    handler->OnConfiguration(data);
}

// OnHover

TEST_F(LSPTest, OnHover_shouldRespondWithMarkdownForAClientThatSupportsIt)
{
    handler->OnInitialize(R"({"id": 1, "params": {"capabilities": {"textDocument":
        {"hover": {"contentFormat": ["markdown", "plaintext"]}}}}})"_json);
    handler->GetNextResponse();
    EXPECT_CALL(*mockHover, GetHover).WillOnce(::testing::Return(ocls::Hover {"int x", "", "", "", {}}));

    handler->OnHover(R"({"id": 2, "params": {"textDocument": {"uri": "file:///kernel.cl"},
        "position": {"line": 0, "character": 0}}})"_json);

    const auto response = handler->GetNextResponse();
    ASSERT_TRUE(response);
    EXPECT_EQ((*response)["result"]["contents"]["kind"], "markdown");
}

TEST_F(LSPTest, OnHover_whenThereIsNothingToShow_shouldRespondWithNull)
{
    EXPECT_CALL(*mockHover, GetHover).WillOnce(::testing::Return(std::nullopt));

    handler->OnHover(R"({"id": 2, "params": {"textDocument": {"uri": "file:///kernel.cl"},
        "position": {"line": 0, "character": 0}}})"_json);

    const auto response = handler->GetNextResponse();
    ASSERT_TRUE(response);
    EXPECT_TRUE((*response)["result"].is_null());
}
