//
//  diagnostics.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 7/16/21.
//

#include "device.hpp"
#include "diagnostics.hpp"
#include "line_offsets.hpp"
#include "log.hpp"
#include "utils.hpp"

#include "embedded_headers.h"

#include <algorithm>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <optional>
#include <stdexcept> // std::runtime_error, std::invalid_argument
#include <sstream>
#include <unordered_map>

using namespace nlohmann;

namespace {

auto logger()
{
    return spdlog::get(ocls::LogName::diagnostics);
}

constexpr char clstdBuildOption[] = "-cl-std";

// The option with its value, which is the second group
constexpr char clstdPattern[] = R"((^|\s)-cl-std=(\S+))";

// Goes before the source: resets the compiler's line counter, so any preamble injected before
// it is invisible to error reporting, and names the source in the build log
std::string MakeSourcePrefix(const std::string& filePath)
{
    std::ostringstream prefix;
    prefix << "#line 1 " << std::quoted(filePath) << "\n";
    return prefix.str();
}

// A line of a build log, for what the compiler didn't say itself
std::string MakeBuildError(const std::string& message)
{
    return "<program source>:1:1: error: " + message + "\n";
}

} // namespace

namespace ocls {

std::string DescribeFailedBuild(
    const std::string& log, const std::string& options, const nlohmann::json& parsed)
{
    const bool hasError = std::any_of(parsed.begin(), parsed.end(), [](const nlohmann::json& diagnostic) {
        return diagnostic.at("severity") == static_cast<unsigned>(DiagnosticSeverity::error);
    });
    if (hasError)
    {
        return log;
    }

    // What the driver says without a location, as one line. A log with locations is left to them.
    std::string text;
    std::istringstream stream(parsed.empty() ? log : std::string());
    std::string line;
    while (std::getline(stream, line))
    {
        line.erase(std::remove(line.begin(), line.end(), '\0'), line.end());
        utils::Trim(line);
        if (!line.empty())
        {
            text += (text.empty() ? "" : " ") + line;
        }
    }
    const auto reason = text.empty() ? " with the options: " + options : ": " + text;
    return MakeBuildError("the device failed to build the program" + reason) + log;
}

std::string FindCLStandard(const std::string& buildOptions)
{
    // The last one wins, as in the compiler
    const std::regex option(clstdPattern);
    std::string standard;
    for (std::sregex_iterator it(buildOptions.begin(), buildOptions.end(), option), end; it != end; ++it)
    {
        standard = (*it)[2];
    }
    return standard;
}

std::string ComposeBuildOptions(
    const std::string& buildOptions, const ocls::Device& device, bool isCXX)
{
    const auto requested = FindCLStandard(buildOptions);
    const auto standard = SelectFileCLStandard(isCXX, requested, device.GetLanguageTarget());
    if (standard == requested)
    {
        return buildOptions;
    }
    // Drop a version of OpenCL C that was set for a C++ file
    auto options = std::regex_replace(buildOptions, std::regex(clstdPattern), "");
    utils::Trim(options);
    const auto separator = options.empty() ? "" : " ";
    return options + separator + clstdBuildOption + "=" + standard;
}

// From the bytes that the compiler counts to the UTF-16 code units that LSP counts
void ConvertColumn(nlohmann::json& position, const std::string& content, const std::vector<size_t>& lines)
{
    const auto line = position["line"].get<size_t>();
    if (line < lines.size())
    {
        const auto bytes = position["character"].get<size_t>();
        const auto text = std::string_view(content).substr(lines[line], bytes);
        position["character"] = utils::GetUTF16Length(text.substr(0, text.find_first_of("\r\n")));
    }
}

// - DiagnosticsParser

class DiagnosticsParser final : public IDiagnosticsParser
{
    std::regex m_regex {"^(.*):(\\d+):(\\d+): ((fatal )?error|warning|note): (.*)$"};
    std::regex m_includeRegex {"^In file included from (.*):(\\d+):\\s*$"};

public:
    DiagnosticSeverity ParseSeverity(const std::string& severity)
    {
        if (severity == "warning")
        {
            return DiagnosticSeverity::warning;
        }
        else if (utils::EndsWith(severity, "error"))
        {
            return DiagnosticSeverity::error;
        }
        else if(severity == "note")
        {
            return DiagnosticSeverity::information;
        }
        
        return DiagnosticSeverity::hint;
    }

    // example input: <program source>:13:5: warning: no previous prototype for function 'getChannel'
    std::tuple<std::string, long, long, DiagnosticSeverity, std::string> ParseMatch(const std::smatch& matches)
    {
        std::string source = matches[1];
        const long line = std::stol(matches[2]) - 1; // LSP assumes 0-indexed lines
        const long col = std::stol(matches[3]) - 1;  // LSP assumes 0-indexed columns
        const DiagnosticSeverity severity = ParseSeverity(matches[4]);
        // matches[5] - 'fatal '
        std::string message = matches[6];
        return std::make_tuple(std::move(source), line, col, severity, std::move(message));
    }

    // The name of what a line is about if it can't be shown: an OpenCL header, or one of the
    // compiler's own buffers. Empty for other files.
    std::string FindHiddenOrigin(const std::smatch& matches)
    {
        const std::string file = matches[1];
        if (file == "<built-in>" || file == "<command line>" || file == "<scratch space>")
        {
            return file;
        }
        // Drivers don't use the saved copies of the headers, so match the file name only
        const auto name = std::filesystem::u8path(file).filename().u8string();
        return resources::get_headers().count(name) > 0 ? name : std::string();
    }

    // For what's reported there, whose lines aren't the kernel's
    void MoveToFirstLine(nlohmann::json& diagnostic, const std::string& origin)
    {
        diagnostic["range"] = CreateRange(0, 0);
        diagnostic["message"] = origin + ": " + diagnostic["message"].get<std::string>();
    }

    // A note that can't be shown, placed where the problem that it explains is
    nlohmann::json CreateHiddenNote(
        const std::smatch& matches, const std::string& origin, const nlohmann::json& problem, const Source& source)
    {
        auto range = problem.at("range");
        const auto lines = GetLineOffsets(source.text);
        ConvertColumn(range["start"], source.text, lines);
        ConvertColumn(range["end"], source.text, lines);
        const auto path = std::filesystem::absolute(std::filesystem::u8path(source.filePath)).lexically_normal();
        return {
            {"location", {{"uri", utils::FilePathToUri(path.u8string())}, {"range", range}}},
            {"message", origin + ": " + matches[6].str()}};
    }

    nlohmann::json CreateDiagnostic(const std::smatch& matches, const std::string& name)
    {
        auto [source, line, col, severity, message] = ParseMatch(matches);
        return {
            {"source", name.empty() ? source : name},
            {"range", CreateRange(line, col)},
            {"severity", severity},
            {"message", message}};
    }

    nlohmann::json CreateRange(long line, long col)
    {
        const nlohmann::json position = {{"line", line}, {"character", col}};
        return {{"start", position}, {"end", position}};
    }

    // A header is a file on disk other than the source
    bool IsHeader(const std::string& file, const Source& source)
    {
        std::error_code error;
        return file != source.filePath && std::filesystem::is_regular_file(std::filesystem::u8path(file), error);
    }

    nlohmann::json CreateRelatedInformation(const std::smatch& matches)
    {
        auto [file, line, col, severity, message] = ParseMatch(matches);
        const auto path = std::filesystem::absolute(std::filesystem::u8path(file)).lexically_normal();
        const auto text = utils::ReadLine(path, line);
        const auto character = utils::GetUTF16Length(std::string_view(text).substr(0, col));
        const auto range = CreateRange(line, static_cast<long>(character));
        return {{"location", {{"uri", utils::FilePathToUri(path.u8string())}, {"range", range}}}, {"message", message}};
    }

    // The name of a header, with the line of the match unless related information links to it
    std::string GetHeaderLabel(const std::smatch& matches, bool hasRelatedInformationSupport)
    {
        const auto name = std::filesystem::u8path(matches[1].str()).filename().u8string();
        return hasRelatedInformationSupport ? name : name + ":" + matches[2].str();
    }

    // Puts a header's error or warning on the line of the source that includes the header
    nlohmann::json CreateHeaderDiagnostic(
        const std::smatch& matches, const std::string& name, long includeLine,
        bool hasRelatedInformationSupport)
    {
        auto diagnostic = CreateDiagnostic(matches, name);
        diagnostic["range"] = CreateRange(includeLine, 0);
        diagnostic["message"] = GetHeaderLabel(matches, hasRelatedInformationSupport) + ": " +
            diagnostic["message"].get<std::string>();
        if (hasRelatedInformationSupport)
        {
            diagnostic["relatedInformation"] =
                nlohmann::json::array({CreateRelatedInformation(matches)});
        }
        return diagnostic;
    }

    // A note as a diagnostic of its own, placed where the problem that it explains is
    nlohmann::json CreateSeparateNote(
        const std::smatch& matches, const std::string& name, const std::string& label,
        const nlohmann::json& problem)
    {
        auto note = CreateDiagnostic(matches, name);
        note["range"] = problem.at("range");
        note["message"] = label + ": " + note["message"].get<std::string>();
        return note;
    }

    nlohmann::json ParseDiagnostics(
        const std::string& buildLog, const Source& source, uint64_t problemsLimit, bool hasRelatedInformationSupport)
    {
        const auto name = std::filesystem::u8path(source.filePath).filename().u8string();
        nlohmann::json diagnostics = nlohmann::json::array();
        std::istringstream stream(buildLog);
        std::string errLine;
        uint64_t count = 0;
        std::smatch matches;
        // The source's line in the include stack being read, and the ones known for headers
        std::optional<long> stackLine;
        bool inStack = false;
        std::unordered_map<std::string, long> includeLines;
        // The last error or warning, which the notes that follow it explain
        std::optional<size_t> problem;
        while (std::getline(stream, errLine))
        {
            if (std::regex_search(errLine, matches, m_includeRegex))
            {
                // the stack starts from the source
                if (!inStack)
                {
                    inStack = true;
                    // lines of what -include pulls in aren't lines of the source
                    if (matches[1] != "<built-in>")
                    {
                        stackLine = std::stol(matches[2]) - 1;
                    }
                }
                continue;
            }
            if (!std::regex_search(errLine, matches, m_regex) || matches.size() != 7)
            {
                continue;
            }

            const std::string file = matches[1];
            inStack = false;
            if (stackLine)
            {
                includeLines[file] = *stackLine;
                stackLine.reset();
            }
            try {
                const auto origin = FindHiddenOrigin(matches);
                const bool isNote = ParseSeverity(matches[4]) == DiagnosticSeverity::information;
                const bool header = (origin.empty() || !isNote) && IsHeader(file, source);
                // a note of a problem, which can't be shown on a line of its own
                const bool isAttached = isNote && problem && (!origin.empty() || header);
                if (isAttached && hasRelatedInformationSupport)
                {
                    auto& explained = diagnostics[*problem];
                    explained["relatedInformation"].push_back(
                        origin.empty() ? CreateRelatedInformation(matches)
                                       : CreateHiddenNote(matches, origin, explained, source));
                    continue;
                }

                if (count >= problemsLimit)
                {
                    logger()->warn("Maximum number of problems reached, other problems will be skipped");
                    // notes of the last problem may still follow
                    if (isNote)
                    {
                        continue;
                    }
                    break;
                }
                ++count;
                if (isAttached)
                {
                    const auto label = origin.empty() ? GetHeaderLabel(matches, false) : origin;
                    diagnostics.emplace_back(CreateSeparateNote(matches, name, label, diagnostics[*problem]));
                    continue;
                }
                auto diagnostic = header
                    ? CreateHeaderDiagnostic(matches, name, includeLines[file], hasRelatedInformationSupport)
                    : CreateDiagnostic(matches, name);
                // a header that is on disk has its line linked already
                if (!header && !origin.empty())
                {
                    MoveToFirstLine(diagnostic, origin);
                }
                diagnostics.emplace_back(std::move(diagnostic));
                if (!isNote)
                {
                    problem = diagnostics.size() - 1;
                }
            } catch (std::exception& e) {
                logger()->error("Failed to create diagnostic message for '{}': {}", name, e.what());
            }
        }
        return diagnostics;
    }
};

// - Diagnostics

namespace {

// The compiler counts columns in bytes, LSP in UTF-16 code units
void ConvertColumns(nlohmann::json& diagnostics, const std::string& content)
{
    if (diagnostics.empty())
    {
        return;
    }

    const auto lines = GetLineOffsets(content);
    for (auto& diagnostic : diagnostics)
    {
        for (const char* end : {"start", "end"})
        {
            ConvertColumn(diagnostic["range"][end], content, lines);
        }
    }
}

} // namespace

class Diagnostics final : public IDiagnostics
{
public:
    Diagnostics(std::shared_ptr<ICLInfo> clInfo, std::shared_ptr<IDiagnosticsParser> parser);

    void SetBuildOptions(const nlohmann::json& options);
    void SetBuildOptions(const std::string& options);
    void SetMaxProblemsCount(uint64_t maxNumberOfProblems);
    void SetOpenCLDevice(uint32_t identifier);
    void SetRelatedInformationSupport(bool isSupported);
    std::optional<ocls::Device> GetDevice() const;
    std::string GetRequestedCLStandard() const;
    std::string GetBuildLog(const Source& source);
    nlohmann::json GetDiagnostics(const Source& source);

private:
    std::optional<ocls::Device> SelectOpenCLDevice(const std::vector<ocls::Device>& devices, uint32_t identifier);
    std::optional<ocls::Device> SelectOpenCLDeviceByPowerIndex(const std::vector<ocls::Device>& devices);
    std::string BuildSource(const Source& source) const;

private:
    std::shared_ptr<ICLInfo> m_clInfo;
    std::shared_ptr<IDiagnosticsParser> m_parser;
    std::optional<ocls::Device> m_device;
    std::string m_buildOptions;
    uint64_t m_maxNumberOfProblems = INT8_MAX;
    bool m_hasRelatedInformationSupport = true;
};

Diagnostics::Diagnostics(std::shared_ptr<ICLInfo> clInfo, std::shared_ptr<IDiagnosticsParser> parser)
    : m_clInfo {std::move(clInfo)}
    , m_parser {std::move(parser)}
{
    SetOpenCLDevice(0);
    SetBuildOptions(std::string());
    logger()->trace("Initialized");
}

// - IDiagnostics

void Diagnostics::SetBuildOptions(const json& options)
{
    try
    {
        auto concat = [](const std::string& acc, const json& j) { return acc + j.get<std::string>() + " "; };
        auto opts = std::accumulate(options.begin(), options.end(), std::string(), concat);
        SetBuildOptions(opts);
    }
    catch (std::exception& e)
    {
        logger()->error("Failed to parse build options, {}", e.what());
    }
}

void Diagnostics::SetBuildOptions(const std::string& options)
{
    logger()->trace("Set build options: {}", options);
    m_buildOptions = options;
}

std::string Diagnostics::GetRequestedCLStandard() const
{
    return FindCLStandard(m_buildOptions);
}

void Diagnostics::SetMaxProblemsCount(uint64_t maxNumberOfProblems)
{
    logger()->trace("Set max number of problems: {}", maxNumberOfProblems);
    m_maxNumberOfProblems = maxNumberOfProblems;
}

void Diagnostics::SetOpenCLDevice(uint32_t identifier)
{
    logger()->trace("Selecting OpenCL device [{}]...", identifier);

    const auto devices = m_clInfo->GetDevices();

    if (devices.empty())
    {
        return;
    }

    auto selectedDevice = SelectOpenCLDevice(devices, identifier);
    if (!selectedDevice)
    {
        return;
    }

    m_device = selectedDevice;
    logger()->debug("Selected OpenCL device: {}", (*m_device).GetDescription());
}

void Diagnostics::SetRelatedInformationSupport(bool isSupported)
{
    logger()->trace("Related information is supported: {}", isSupported);
    m_hasRelatedInformationSupport = isSupported;
}

std::optional<ocls::Device> Diagnostics::GetDevice() const
{
    return m_device;
}

std::string Diagnostics::GetBuildLog(const Source& source)
{
    if (!m_device.has_value())
    {
        throw std::runtime_error("missing OpenCL device");
    }
    logger()->trace("Getting diagnostics...");
    // Building would only fail on the first C++ construct. Unless C++ is asked for in the
    // build options, which may be for a device that doesn't report the extension, say why.
    const auto& capabilities = m_device->GetCapabilities();
    if (utils::IsCXXKernel(source.filePath) && capabilities && capabilities->cxxStandard.empty() &&
        !IsCXXStandard(FindCLStandard(m_buildOptions)))
    {
        return MakeBuildError(
            "the selected device can't build C++ for OpenCL, it doesn't support cl_ext_cxx_for_opencl");
    }
    return BuildSource(source);
}

nlohmann::json Diagnostics::GetDiagnostics(const Source& source)
{
    std::string buildLog = GetBuildLog(source);
    logger()->trace("BuildLog:\n{}", buildLog);
    auto diagnostics = m_parser->ParseDiagnostics(
        buildLog, source, m_maxNumberOfProblems, m_hasRelatedInformationSupport);
    ConvertColumns(diagnostics, source.text);
    return diagnostics;
}

// -

std::optional<ocls::Device> Diagnostics::SelectOpenCLDeviceByPowerIndex(const std::vector<ocls::Device>& devices)
{
    auto maxIt = std::max_element(devices.begin(), devices.end(), [](const ocls::Device& a, const ocls::Device& b) {
        return a.GetPowerIndex() < b.GetPowerIndex();
    });

    if (maxIt == devices.end())
    {
        return std::nullopt;
    }

    return *maxIt;
}

std::optional<ocls::Device> Diagnostics::SelectOpenCLDevice(
    const std::vector<ocls::Device>& devices, uint32_t identifier)
{
    if (identifier > 0)
    {
        logger()->trace("Searching for the device by ID '{}'...", identifier);
        auto it = std::find_if(devices.begin(), devices.end(), [&identifier](const ocls::Device& device) {
            try
            {
                return device.GetID() == identifier;
            }
            catch (const cl::Error&)
            {
                return false;
            }
        });

        if (it != devices.end())
        {
            return *it;
        }
    }

    // If device is not found by identifier, then find the device based on power index
    logger()->trace("Searching for the device by power index...");
    auto device = SelectOpenCLDeviceByPowerIndex(devices);
    if (device && (!m_device || (*device).GetPowerIndex() > (*m_device).GetPowerIndex()))
    {
        return device;
    }

    return std::nullopt;
}

std::string Diagnostics::BuildSource(const Source& source) const
{
    if (!m_device.has_value())
    {
        throw std::runtime_error("missing OpenCL device");
    }
    const auto options = ComposeBuildOptions(m_buildOptions, *m_device, utils::IsCXXKernel(source.filePath));

    logger()->debug("Building program with options: {}", options);
    std::vector<cl::Device> ds {(*m_device).getUnderlyingDevice()};
    cl::Context context(ds, nullptr, nullptr, nullptr);
    cl::Program program;
    bool failed = false;
    try
    {
        std::string patchedSource = MakeSourcePrefix(source.filePath) + source.text;
        program = cl::Program(context, patchedSource, false);
        program.build(ds, options.c_str());
    }
    catch (cl::Error& err)
    {
        if (err.err() != CL_BUILD_PROGRAM_FAILURE && err.err() != CL_INVALID_BUILD_OPTIONS)
        {
            logger()->error("Failed to build the program: {} ({})", err.what(), err.err());
            throw err;
        }
        failed = true;
    }

    std::string build_log;

    try
    {
        program.getBuildInfo(m_device->getUnderlyingDevice(), CL_PROGRAM_BUILD_LOG, &build_log);
    }
    catch (cl::Error& err)
    {
        logger()->error("Failed get build info, {}", err.what());
    }

    // Drivers may reject the options without a word, or without pointing anywhere
    if (failed)
    {
        const auto parsed = m_parser->ParseDiagnostics(build_log, source, m_maxNumberOfProblems);
        build_log = DescribeFailedBuild(build_log, options, parsed);
    }

    return build_log;
}

// -

std::shared_ptr<IDiagnosticsParser> CreateDiagnosticsParser()
{
    return std::make_shared<DiagnosticsParser>();
}

std::shared_ptr<IDiagnostics> CreateDiagnostics(std::shared_ptr<ICLInfo> clInfo)
{
    return std::make_shared<Diagnostics>(std::move(clInfo), CreateDiagnosticsParser());
}

std::shared_ptr<IDiagnostics> CreateDiagnostics(
    std::shared_ptr<ICLInfo> clInfo, std::shared_ptr<IDiagnosticsParser> parser)
{
    return std::make_shared<Diagnostics>(std::move(clInfo), parser);
}

} // namespace ocls
