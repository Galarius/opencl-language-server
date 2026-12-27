//
//  utils.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 7/21/21.
//

#include "utils.hpp"

#include <cctype>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <functional>
#include <fstream>
#include <iomanip>
#include <random>
#include <regex>
#include <spdlog/spdlog.h>
#include <sstream>

#include <uriparser/Uri.h>

namespace ocls::utils {

// --- DefaultGenerator ---

class DefaultGenerator final : public IGenerator
{
public:
    DefaultGenerator() : gen(rd()), dis(0, 255) {}

    std::string GenerateID()
    {
        std::stringstream hex;
        hex << std::hex;
        for (auto i = 0; i < 16; ++i)
        {
            hex << std::setw(2) << std::setfill('0') << dis(gen);
        }
        return hex.str();
    }

private:
    std::random_device rd;
    std::mt19937 gen;
    std::uniform_int_distribution<> dis;
};

std::shared_ptr<IGenerator> CreateDefaultGenerator()
{
    return std::make_shared<DefaultGenerator>();
}

// --- DefaultExitHandler ---

class DefaultExitHandler final : public IExitHandler
{
public:
    DefaultExitHandler() = default;

    void OnExit(int code)
    {
        exit(code);
    }
};

std::shared_ptr<IExitHandler> CreateDefaultExitHandler()
{
    return std::make_shared<DefaultExitHandler>();
}

std::string GetCurrentDateTime() 
{
    auto now = std::chrono::system_clock::now();
    auto itt = std::chrono::system_clock::to_time_t(now);
    std::tm tm = {};

#if defined(WIN32)
    gmtime_s(&tm, &itt);
#else
    tm = *gmtime(&itt);
#endif

    std::stringstream ss;
    ss << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
    return ss.str();
}


// --- String Helpers ---

std::vector<std::string> SplitString(const std::string& str, const std::string& pattern)
{
    if (pattern.empty())
    {
        return {str};
    }
    std::vector<std::string> result;
    const std::regex re(pattern);
    std::sregex_token_iterator iter(str.begin(), str.end(), re, -1);
    for (std::sregex_token_iterator end; iter != end; ++iter)
    {
        result.push_back(iter->str());
    }
    return result;
}

bool IsIdentifierChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

void Trim(std::string& s)
{
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), [](unsigned char ch) { return !std::isspace(ch); }));
    s.erase(std::find_if(s.rbegin(), s.rend(), [](unsigned char ch) { return !std::isspace(ch); }).base(), s.end());
}

bool EndsWith(const std::string& str, const std::string& suffix)
{
    return str.size() >= suffix.size() && 0 == str.compare(str.size() - suffix.size(), suffix.size(), suffix);
}

std::string ToLower(std::string str)
{
    std::transform(str.begin(), str.end(), str.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return str;
}

namespace {

// A line of a paragraph or of a table, without the marks within it
std::string WithoutInlineMarks(std::string_view line)
{
    std::string result;
    bool isCode = false;
    for (size_t i = 0; i < line.size(); ++i)
    {
        const char c = line[i];
        const char next = i + 1 < line.size() ? line[i + 1] : '\0';
        // Within code only the bar of a table is escaped
        const bool isEscape = c == '\\' && (isCode ? next == '|' : next != '\0');
        if (isEscape)
        {
            result += next;
            ++i;
        }
        else if (c == '`')
        {
            isCode = !isCode;
        }
        else if (isCode || c != '*')
        {
            result += c;
        }
    }
    return result;
}

} // namespace

std::string WithoutMarkdown(const std::string& text)
{
    std::string result;
    std::istringstream stream(text);
    std::string line;
    bool isBlock = false;
    while (std::getline(stream, line))
    {
        const bool isFence = line.rfind("```", 0) == 0;
        const bool isSeparator = !isBlock && line.rfind("| --- |", 0) == 0;
        isBlock = isFence ? !isBlock : isBlock;
        if (isFence || isSeparator)
        {
            continue;
        }
        const bool isRow = !isBlock && line.size() > 3 && line.rfind("| ", 0) == 0 && EndsWith(line, " |");
        const auto content = isRow ? line.substr(2, line.size() - 4) : line;
        result += isBlock ? content : WithoutInlineMarks(content);
        result += '\n';
    }
    if (!result.empty())
    {
        result.pop_back();
    }
    return result;
}

bool IsCXXKernel(const std::string& filePath)
{
    return EndsWith(ToLower(filePath), ".clcpp");
}

// --- Text Position Helpers ---

namespace {

// UTF-16 code units contributed by one byte of UTF-8 text: the first byte of a character
// counts for the whole character, the following (continuation) bytes count as 0.
unsigned GetUTF16Units(char byte)
{
    const auto value = static_cast<unsigned char>(byte);
    if ((value & 0xC0) == 0x80)
    {
        return 0;
    }
    return value >= 0xF0 ? 2 : 1;
}

} // namespace

size_t GetUTF16Length(std::string_view text)
{
    size_t units = 0;
    for (const char byte : text)
    {
        units += GetUTF16Units(byte);
    }
    return units;
}

size_t GetUTF8Length(std::string_view text, size_t units)
{
    size_t length = 0;
    size_t count = 0;
    while (length < text.size() && text[length] != '\n' && text[length] != '\r')
    {
        const unsigned next = GetUTF16Units(text[length]);
        if (next > 0 && count >= units)
        {
            break;
        }
        count += next;
        ++length;
    }
    return length;
}

size_t PositionToOffset(const std::string& content, const std::vector<size_t>& lines, const Position& position)
{
    if (position.line >= lines.size())
    {
        return content.size();
    }

    const size_t start = lines[position.line];
    return start + GetUTF8Length(std::string_view(content).substr(start), position.character);
}

Position PositionCursor::MoveTo(size_t offset)
{
    for (; m_offset < offset; ++m_offset)
    {
        const char byte = m_content[m_offset];
        const bool isCRLF = byte == '\r' && m_offset + 1 < m_content.size() && m_content[m_offset + 1] == '\n';
        if (byte == '\n' || (byte == '\r' && !isCRLF))
        {
            ++m_position.line;
            m_position.character = 0;
        }
        else
        {
            m_position.character += GetUTF16Units(byte);
        }
    }
    return m_position;
}

// --- File Helpers ---

std::string UriToFilePath(const std::string& uri, bool isUnix)
{
    const size_t bytesNeeded = 8 + 3 * uri.length() + 1;
    char* fileName = (char*)malloc(bytesNeeded * sizeof(char));
    if (isUnix)
    {
        if (uriUriStringToUnixFilenameA(uri.c_str(), fileName) != URI_SUCCESS)
        {
            free(fileName);
            throw std::runtime_error("Failed to convert URI to Unix filename.");
        }
    }
    else
    {
        if (uriUriStringToWindowsFilenameA(uri.c_str(), fileName) != URI_SUCCESS)
        {
            free(fileName);
            throw std::runtime_error("Failed to convert URI to Windows filename.");
        }
    }
    std::string result(fileName);
    free(fileName);
    return result;
}

std::string UriToFilePath(const std::string& uri)
{
#if defined(WIN32)
    return UriToFilePath(uri, false);
#else
    return UriToFilePath(uri, true);
#endif
}

std::string FilePathToUri(const std::string& path, bool isUnix)
{
    // The longest result, as documented by uriparser
    std::string uri(8 + 3 * path.length() + 1, '\0');
    // uriparser only takes "\\" for a separator of Windows paths, which may use "/" as well
    std::string native = path;
    if (!isUnix)
    {
        std::replace(native.begin(), native.end(), '/', '\\');
    }
    const int result = isUnix ? uriUnixFilenameToUriStringA(native.c_str(), uri.data())
                              : uriWindowsFilenameToUriStringA(native.c_str(), uri.data());
    if (result != URI_SUCCESS)
    {
        throw std::runtime_error("Failed to convert filename to URI.");
    }
    uri.resize(std::strlen(uri.c_str()));
    return uri;
}

std::string FilePathToUri(const std::string& path)
{
#if defined(WIN32)
    return FilePathToUri(path, false);
#else
    return FilePathToUri(path, true);
#endif
}

std::optional<std::string> ReadFileContent(const std::filesystem::path& fileName)
{
    std::string content;
    std::ifstream file(fileName, std::ios::binary);
    if (file.is_open())
    {
        std::stringstream buffer;
        buffer << file.rdbuf();
        file.close();
        content = buffer.str();
    }
    else
    {
        spdlog::error("Unable to open file '{}'", fileName.u8string());
        return std::nullopt;
    }
    return content;
}

std::string ReadLine(const std::filesystem::path& fileName, long line)
{
    std::ifstream file(fileName, std::ios::binary);
    std::string text;
    for (long i = 0; i <= line; ++i)
    {
        if (!std::getline(file, text))
        {
            return {};
        }
    }
    if (!text.empty() && text.back() == '\r')
    {
        text.pop_back();
    }
    return text;
}

// --- CRC32 ---

namespace internal {
// Generates a lookup table for the checksums of all 8-bit values.
std::array<std::uint_fast32_t, 256> GenerateCRCLookupTable()
{
    auto const reversed_polynomial = std::uint_fast32_t {0xEDB88320uL};

    // This is a function object that calculates the checksum for a value,
    // then increments the value, starting from zero.
    struct byte_checksum
    {
        std::uint_fast32_t operator()() noexcept
        {
            auto checksum = static_cast<std::uint_fast32_t>(n++);
            for (auto i = 0; i < 8; ++i)
            {
                checksum = (checksum >> 1) ^ ((checksum & 0x1u) ? reversed_polynomial : 0);
            }
            return checksum;
        }

        unsigned n = 0;
    };

    auto table = std::array<std::uint_fast32_t, 256> {};
    std::generate(table.begin(), table.end(), byte_checksum {});

    return table;
}
} // namespace internal

} // namespace ocls::utils
