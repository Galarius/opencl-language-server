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

#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept> // std::runtime_error, std::invalid_argument
#include <sstream>

using namespace nlohmann;

namespace {

auto logger()
{
    return spdlog::get(ocls::LogName::diagnostics);
}

constexpr char clstdBuildOption[] = "-cl-std";

} // namespace

namespace ocls {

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
        const nlohmann::json position = {{"line", 0}, {"character", 0}};
        diagnostic["range"] = {{"start", position}, {"end", position}};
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
            {"range", {{"start", {{"line", line}, {"character", col}}}, {"end", {{"line", line}, {"character", col}}}}},
            {"severity", severity},
            {"message", message}};
    }

    nlohmann::json ParseDiagnostics(const std::string& buildLog, const Source& source, uint64_t problemsLimit)
    {
        const auto name = std::filesystem::u8path(source.filePath).filename().u8string();
        nlohmann::json diagnostics = nlohmann::json::array();
        std::istringstream stream(buildLog);
        std::string errLine;
        uint64_t count = 0;
        std::smatch matches;
        // The last error or warning, which the notes that follow it explain
        std::optional<size_t> problem;
        while (std::getline(stream, errLine))
        {
            if (!std::regex_search(errLine, matches, m_regex) || matches.size() != 7)
            {
                continue;
            }

            try {
                const auto origin = FindHiddenOrigin(matches);
                const bool isNote = ParseSeverity(matches[4]) == DiagnosticSeverity::information;
                if (!origin.empty() && isNote && problem)
                {
                    auto& explained = diagnostics[*problem];
                    explained["relatedInformation"].push_back(CreateHiddenNote(matches, origin, explained, source));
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
                auto diagnostic = CreateDiagnostic(matches, name);
                if (!origin.empty())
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
    std::optional<ocls::Device> GetDevice() const;
    std::string GetBuildLog(const Source& source);
    nlohmann::json GetDiagnostics(const Source& source);

private:
    std::optional<ocls::Device> SelectOpenCLDevice(const std::vector<ocls::Device>& devices, uint32_t identifier);
    std::optional<ocls::Device> SelectOpenCLDeviceByPowerIndex(const std::vector<ocls::Device>& devices);
    std::string BuildSource(const std::string& source) const;

private:
    std::shared_ptr<ICLInfo> m_clInfo;
    std::shared_ptr<IDiagnosticsParser> m_parser;
    std::optional<ocls::Device> m_device;
    std::string m_buildOptions;
    uint64_t m_maxNumberOfProblems = INT8_MAX;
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
    if (m_buildOptions.empty() || m_buildOptions.find(clstdBuildOption) == std::string::npos)
    {
        if (m_device.has_value())
        {
            auto clstd = m_device->GetCLStandard();
            logger()->trace("Adding build option {}={}", clstdBuildOption, clstd);
            if(!m_buildOptions.empty()) {
                m_buildOptions.append(" ");
            }
            m_buildOptions.append(std::string(clstdBuildOption) + "=" + clstd);
        }
    }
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
    return BuildSource(source.text);
}

nlohmann::json Diagnostics::GetDiagnostics(const Source& source)
{
    std::string buildLog = GetBuildLog(source);
    logger()->trace("BuildLog:\n{}", buildLog);
    auto diagnostics = m_parser->ParseDiagnostics(buildLog, source, m_maxNumberOfProblems);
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

std::string Diagnostics::BuildSource(const std::string& source) const
{
    if (!m_device.has_value())
    {
        throw std::runtime_error("missing OpenCL device");
    }

    std::vector<cl::Device> ds {(*m_device).getUnderlyingDevice()};
    cl::Context context(ds, nullptr, nullptr, nullptr);
    cl::Program program;
    try
    {
        logger()->debug("Building program with options: {}", m_buildOptions);
        // #line 1 resets the compiler's line counter to 1, so any runtime
        // preamble injected before this point is invisible to error reporting
        std::string patchedSource = "#line 1\n" + source;
        program = cl::Program(context, patchedSource, false);
        program.build(ds, m_buildOptions.c_str());
    }
    catch (cl::Error& err)
    {
        if (err.err() != CL_BUILD_PROGRAM_FAILURE)
        {
            logger()->error("Failed to build the program: {} ({})", err.what(), err.err());
            throw err;
        }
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
