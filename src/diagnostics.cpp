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

#include <algorithm>
#include <filesystem>
#include <iomanip>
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
