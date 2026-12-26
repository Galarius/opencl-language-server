//
//  diagnostics_parser.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 26.12.2026.
//

#include "diagnostics.hpp"
#include "line_offsets.hpp"
#include "log.hpp"
#include "utils.hpp"

#include "embedded_headers.h"

#include <filesystem>
#include <optional>
#include <sstream>
#include <unordered_map>

using namespace ocls;

namespace {

auto logger()
{
    return spdlog::get(ocls::LogName::diagnostics);
}

struct LogEntry
{
    std::string file;
    long line = 0;
    long column = 0;
    DiagnosticSeverity severity = DiagnosticSeverity::hint;
    std::string message;
};

// What an entry is about
enum class Origin
{
    source, // the kernel being built, whatever the compiler calls it
    header, // a file on disk
    hidden  // an OpenCL header or a buffer of the compiler, neither can be linked to
};

Origin FindOrigin(const std::string& file, const Source& source)
{
    if (file == source.filePath)
    {
        return Origin::source;
    }
    std::error_code error;
    const auto path = std::filesystem::u8path(file);
    if (std::filesystem::is_regular_file(path, error))
    {
        return Origin::header;
    }
    // Drivers don't use the saved copies of the headers, so match the file name only
    const bool isHidden = file == "<built-in>" || file == "<command line>" || file == "<scratch space>" ||
        resources::get_headers().count(path.filename().u8string()) > 0;
    return isHidden ? Origin::hidden : Origin::source;
}

/**
 The lines like "In file included from <file>:<line>:", which come before the entries of headers.
 */
class IncludeStack
{
public:
    // Takes a line of the log if it's a part of an include stack
    bool Read(const std::string& logLine)
    {
        std::smatch matches;
        if (!std::regex_search(logLine, matches, m_regex))
        {
            return false;
        }
        // the stack starts from the source
        if (!m_isReading)
        {
            m_isReading = true;
            // lines of what -include pulls in aren't lines of the source
            if (matches[1] != "<built-in>")
            {
                m_sourceLine = std::stol(matches[2]) - 1;
            }
        }
        return true;
    }

    // The line of the source that includes \c file, 0 if unknown. To be called for every entry,
    // as a stack is about the file of the entry that follows it.
    long GetIncludeLine(const std::string& file)
    {
        m_isReading = false;
        if (m_sourceLine)
        {
            m_includeLines[file] = *m_sourceLine;
            m_sourceLine.reset();
        }
        return m_includeLines[file];
    }

private:
    const std::regex m_regex {"^In file included from (.*):(\\d+):\\s*$"};
    bool m_isReading = false;
    std::optional<long> m_sourceLine;
    std::unordered_map<std::string, long> m_includeLines;
};

nlohmann::json CreateRange(long line, long column)
{
    const nlohmann::json position = {{"line", line}, {"character", column}};
    return {{"start", position}, {"end", position}};
}

/**
 Makes diagnostics of the entries of a build log. Errors and warnings of headers are put on the line
 that includes them. Notes of headers and of what's hidden are given with the diagnostic they explain.
 */
class DiagnosticsBuilder
{
public:
    DiagnosticsBuilder(const Source& source, uint64_t problemsLimit, bool hasRelatedInformationSupport)
        : m_source {source}
        , m_name {std::filesystem::u8path(source.filePath).filename().u8string()}
        , m_lines {GetLineOffsets(source.text)}
        , m_problemsLimit {problemsLimit}
        , m_hasRelatedInformationSupport {hasRelatedInformationSupport}
    {}

    // False once nothing else can be added
    bool Add(const LogEntry& entry, Origin origin, long includeLine)
    {
        const bool isNote = entry.severity == DiagnosticSeverity::information;
        // a note which can't be shown on a line of its own
        const bool isAttached = isNote && m_problem && origin != Origin::source;
        if (isAttached && m_hasRelatedInformationSupport)
        {
            auto& problem = m_diagnostics[*m_problem];
            problem["relatedInformation"].push_back(CreateRelatedInformation(entry, origin, problem));
            return true;
        }

        if (m_count >= m_problemsLimit)
        {
            logger()->warn("Maximum number of problems reached, other problems will be skipped");
            // notes of the last problem may still follow
            return isNote;
        }
        ++m_count;

        if (isAttached)
        {
            auto note = CreateDiagnostic(entry);
            note["range"] = m_diagnostics[*m_problem].at("range");
            note["message"] = GetLabel(entry, origin) + ": " + entry.message;
            m_diagnostics.emplace_back(std::move(note));
            return true;
        }

        auto diagnostic = CreateDiagnostic(entry);
        if (origin != Origin::source)
        {
            diagnostic["range"] = CreateRange(origin == Origin::header ? includeLine : 0, 0);
            diagnostic["message"] = GetLabel(entry, origin) + ": " + entry.message;
        }
        if (origin == Origin::header && m_hasRelatedInformationSupport)
        {
            diagnostic["relatedInformation"] =
                nlohmann::json::array({CreateRelatedInformation(entry, origin, diagnostic)});
        }
        m_diagnostics.emplace_back(std::move(diagnostic));
        if (!isNote)
        {
            m_problem = m_diagnostics.size() - 1;
        }
        return true;
    }

    nlohmann::json Take()
    {
        return std::move(m_diagnostics);
    }

private:
    nlohmann::json CreateDiagnostic(const LogEntry& entry) const
    {
        return {
            {"source", m_name.empty() ? entry.file : m_name},
            {"range", CreateRange(entry.line, entry.column)},
            {"severity", entry.severity},
            {"message", entry.message}};
    }

    // The file name, with the line if it's of a header that no related information links to
    std::string GetLabel(const LogEntry& entry, Origin origin) const
    {
        const auto name = std::filesystem::u8path(entry.file).filename().u8string();
        const bool needsLine = origin == Origin::header && !m_hasRelatedInformationSupport;
        return needsLine ? name + ":" + std::to_string(entry.line + 1) : name;
    }

    // A link to the line of a header. What's hidden is placed at the diagnostic in the source instead.
    nlohmann::json CreateRelatedInformation(
        const LogEntry& entry, Origin origin, const nlohmann::json& diagnostic) const
    {
        const bool isLinked = origin == Origin::header;
        const auto path = std::filesystem::absolute(
                              std::filesystem::u8path(isLinked ? entry.file : m_source.filePath))
                              .lexically_normal();
        nlohmann::json range;
        if (isLinked)
        {
            const auto text = utils::ReadLine(path, entry.line);
            const auto column = utils::GetUTF16Length(std::string_view(text).substr(0, entry.column));
            range = CreateRange(entry.line, static_cast<long>(column));
        }
        else
        {
            range = diagnostic.at("range");
            ConvertColumn(range["start"], m_source.text, m_lines);
            ConvertColumn(range["end"], m_source.text, m_lines);
        }
        return {
            {"location", {{"uri", utils::FilePathToUri(path.u8string())}, {"range", range}}},
            {"message", isLinked ? entry.message : GetLabel(entry, origin) + ": " + entry.message}};
    }

    const Source& m_source;
    const std::string m_name;
    const std::vector<size_t> m_lines;
    const uint64_t m_problemsLimit;
    const bool m_hasRelatedInformationSupport;
    nlohmann::json m_diagnostics = nlohmann::json::array();
    uint64_t m_count = 0;
    // The last error or warning, which the notes that follow it explain
    std::optional<size_t> m_problem;
};

class DiagnosticsParser final : public IDiagnosticsParser
{
public:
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

    nlohmann::json ParseDiagnostics(
        const std::string& buildLog, const Source& source, uint64_t problemsLimit, bool hasRelatedInformationSupport)
    {
        IncludeStack includes;
        DiagnosticsBuilder builder(source, problemsLimit, hasRelatedInformationSupport);
        std::istringstream stream(buildLog);
        std::string logLine;
        while (std::getline(stream, logLine))
        {
            if (includes.Read(logLine))
            {
                continue;
            }
            try
            {
                const auto entry = ParseEntry(logLine);
                if (!entry)
                {
                    continue;
                }
                const auto includeLine = includes.GetIncludeLine(entry->file);
                if (!builder.Add(*entry, FindOrigin(entry->file, source), includeLine))
                {
                    break;
                }
            }
            catch (std::exception& e)
            {
                logger()->error("Failed to create diagnostic message for '{}': {}", source.filePath, e.what());
            }
        }
        return builder.Take();
    }

private:
    std::optional<LogEntry> ParseEntry(const std::string& logLine)
    {
        std::smatch matches;
        if (!std::regex_search(logLine, matches, m_regex))
        {
            return std::nullopt;
        }
        auto [file, line, column, severity, message] = ParseMatch(matches);
        return LogEntry {std::move(file), line, column, severity, std::move(message)};
    }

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
        else if (severity == "note")
        {
            return DiagnosticSeverity::information;
        }

        return DiagnosticSeverity::hint;
    }

    const std::regex m_regex {"^(.*):(\\d+):(\\d+): ((fatal )?error|warning|note): (.*)$"};
};

} // namespace

namespace ocls {

std::shared_ptr<IDiagnosticsParser> CreateDiagnosticsParser()
{
    return std::make_shared<DiagnosticsParser>();
}

} // namespace ocls
