//
//  utils.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 7/21/21.
//

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ocls::utils {

struct IGenerator
{
    virtual ~IGenerator() = default;

    virtual std::string GenerateID() = 0;
};

struct IExitHandler
{
    virtual ~IExitHandler() = default;

    virtual void OnExit(int code) = 0;
};

std::shared_ptr<IGenerator> CreateDefaultGenerator();

std::shared_ptr<IExitHandler> CreateDefaultExitHandler();

std::string GetCurrentDateTime();

// --- String Helpers ---

std::vector<std::string> SplitString(const std::string& str, const std::string& pattern);

void Trim(std::string& s);

bool EndsWith(const std::string& str, const std::string& suffix);

// Whether a C identifier may consist of it, ASCII only
bool IsIdentifierChar(char c);

// ASCII only
std::string ToLower(std::string str);

// The text of markdown as the specification table writes it: without escapes, emphasis,
// code marks and the lines that only mark up a code block or a table
std::string WithoutMarkdown(const std::string& text);

// Whether the file is C++ for OpenCL, by its .clcpp extension in any case
bool IsCXXKernel(const std::string& filePath);

inline std::string FormatBool(bool flag)
{
    return flag ? "yes" : "no";
}

inline std::string FormatVector(const std::vector<std::string>& vec)
{
    std::string buffer;
    for (auto& value : vec)
    {
        buffer += value + ",";
    }
    if (!vec.empty())
    {
        buffer.pop_back();
    }
    return buffer;
}

// --- Text Position Helpers ---

// A position as LSP defines it: the line is 0-based, the character is counted in UTF-16 code units
struct Position
{
    size_t line = 0;
    size_t character = 0;
};

struct Range
{
    Position start;
    Position end;
};

// UTF-16 code units in UTF-8 text
size_t GetUTF16Length(std::string_view text);

// Bytes that \c units UTF-16 code units take at the start of \c text, up to the end of its first line
size_t GetUTF8Length(std::string_view text, size_t units);

// \c lines are the offsets of the first byte of every line of \c content.
// A position past the end of a line or of the content is clamped to it.
size_t PositionToOffset(const std::string& content, const std::vector<size_t>& lines, const Position& position);

// Converts byte offsets to positions in a single pass over the content,
// so the offsets must be passed in non-decreasing order.
class PositionCursor
{
public:
    explicit PositionCursor(const std::string& content) 
        : m_content {content} 
    {}

    Position MoveTo(size_t offset);

private:
    const std::string& m_content;
    size_t m_offset = 0;
    Position m_position;
};

// --- File Helpers ---

std::string UriToFilePath(const std::string& uri, bool isUnix);

std::string UriToFilePath(const std::string& uri);

// \c path must be absolute
std::string FilePathToUri(const std::string& path, bool isUnix);

std::string FilePathToUri(const std::string& path);

std::optional<std::string> ReadFileContent(const std::filesystem::path& fileName);

// The 0-based line of a file without its line break, empty if it can't be read
std::string ReadLine(const std::filesystem::path& fileName, long line);

// --- CRC32 ---

namespace internal {
// Generates a lookup table for the checksums of all 8-bit values.
std::array<std::uint_fast32_t, 256> GenerateCRCLookupTable();
} // namespace internal

// https://rosettacode.org/wiki/CRC-32#C++
//
// Calculates the CRC for any sequence of values.
template <typename InputIterator>
std::uint_fast32_t CRC32(InputIterator first, InputIterator last)
{
    // Generate lookup table only on first use then cache it - this is thread-safe.
    static auto const table = internal::GenerateCRCLookupTable();

    // Calculate the checksum - make sure to clip to 32 bits, for systems that don't
    // have a true (fast) 32-bit type.
    return std::uint_fast32_t {0xFFFFFFFFuL} &
        ~std::accumulate(
               first,
               last,
               ~std::uint_fast32_t {0} & std::uint_fast32_t {0xFFFFFFFFuL},
               [](std::uint_fast32_t checksum, std::uint_fast8_t value) {
                   return table[(checksum ^ value) & 0xFFu] ^ (checksum >> 8);
               });
}

} // namespace ocls::utils
