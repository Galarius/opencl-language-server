//
//  diagnostics.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 7/16/21.
//

#pragma once

#include <clinfo.hpp>

#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <regex>
#include <tuple>
#include <optional>
#include <vector>

namespace ocls {

enum class DiagnosticSeverity: unsigned {
    error = 1,
    warning = 2,
    information = 3,
    hint = 4
};

struct Source
{
    std::string filePath;
    std::string text;

    bool operator==(const Source& other) const
    {
        return filePath == other.filePath && text == other.text;
    }
};

struct IDiagnosticsParser
{
    virtual ~IDiagnosticsParser() = default;

    virtual std::tuple<std::string, long, long, DiagnosticSeverity, std::string> ParseMatch(const std::smatch& matches) = 0;
    // Entries of the headers that \c source includes, and notes that point at what can't be shown,
    // are given as \c relatedInformation of their diagnostic. For clients that don't support it,
    // such notes are diagnostics of their own.
    virtual nlohmann::json ParseDiagnostics(
        const std::string& buildLog, const Source& source, uint64_t problemsLimit,
        bool hasRelatedInformationSupport = true) = 0;
};

struct IDiagnostics
{
    virtual ~IDiagnostics() = default;

    virtual void SetBuildOptions(const nlohmann::json& options) = 0;
    virtual void SetBuildOptions(const std::string& options) = 0;
    virtual void SetMaxProblemsCount(uint64_t maxNumberOfProblems) = 0;
    virtual void SetOpenCLDevice(uint32_t identifier) = 0;
    // Whether the client takes \c relatedInformation, it does unless said otherwise
    virtual void SetRelatedInformationSupport(bool isSupported) = 0;

    virtual std::optional<ocls::Device> GetDevice() const = 0;
    // \c -cl-std from the build options, empty if not set
    virtual std::string GetRequestedCLStandard() const = 0;
    virtual std::string GetBuildLog(const Source& source) = 0;
    virtual nlohmann::json GetDiagnostics(const Source& source) = 0;
};

// The column of a position from the bytes that the compiler counts to the UTF-16 code units that
// LSP counts. \c lines are the offsets of the lines of \c content.
void ConvertColumn(nlohmann::json& position, const std::string& content, const std::vector<size_t>& lines);

// \c -cl-std in the build options, empty if not set
std::string FindCLStandard(const std::string& buildOptions);

// The options to build a file with: its \c -cl-std is set as \c SelectFileCLStandard decides
std::string ComposeBuildOptions(
    const std::string& buildOptions, const ocls::Device& device, bool isCXX = false);

// The log of a failed build. An error is added if none could be read from it into \c parsed,
// so that the failure doesn't go unnoticed.
std::string DescribeFailedBuild(
    const std::string& log, const std::string& options, const nlohmann::json& parsed);

std::shared_ptr<IDiagnosticsParser> CreateDiagnosticsParser();
std::shared_ptr<IDiagnostics> CreateDiagnostics(std::shared_ptr<ICLInfo> clInfo);
std::shared_ptr<IDiagnostics> CreateDiagnostics(
    std::shared_ptr<ICLInfo> clInfo, std::shared_ptr<IDiagnosticsParser> parser);

} // namespace ocls
