//
//  location.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 7/04/26.
//

#include "location.hpp"

#include <filesystem>

namespace ocls {

namespace {

// The text that libclang has parsed for \c file, from \c offset to the end
std::string_view GetContents(CXTranslationUnit tu, CXFile file, size_t offset)
{
    size_t size = 0;
    const char *contents = file ? clang_getFileContents(tu, file, &size) : nullptr;
    return contents && offset <= size ? std::string_view(contents + offset, size - offset) : std::string_view();
}

} // namespace

CXSourceLocation GetSourceLocation(CXTranslationUnit tu, CXFile file, const utils::Position &position)
{
    // libclang's lines and columns are 1-based
    const auto line = static_cast<unsigned>(position.line) + 1;
    unsigned lineOffset = 0;
    clang_getSpellingLocation(clang_getLocation(tu, file, line, 1), nullptr, nullptr, nullptr, &lineOffset);
    const size_t bytes = utils::GetUTF8Length(GetContents(tu, file, lineOffset), position.character);
    return clang_getLocation(tu, file, line, static_cast<unsigned>(bytes) + 1);
}

utils::Position GetPosition(CXTranslationUnit tu, CXSourceLocation location)
{
    CXFile file;
    unsigned line = 0, column = 0, offset = 0;
    clang_getSpellingLocation(location, &file, &line, &column, &offset);
    if (line == 0 || column == 0)
    {
        return {};
    }

    const size_t bytes = column - 1;
    const auto text = GetContents(tu, file, offset - bytes).substr(0, bytes);
    return {line - 1, utils::GetUTF16Length(text)};
}

std::optional<Location> MakeLocation(CXCursor cursor)
{
    if (clang_Cursor_isNull(cursor))
    {
        return std::nullopt;
    }

    CXSourceRange fullRange = clang_getCursorExtent(cursor);
    CXSourceLocation nameLoc = clang_getCursorLocation(cursor);

    CXFile file;
    clang_getSpellingLocation(clang_getRangeStart(fullRange), &file, nullptr, nullptr, nullptr);

    if (!file)
    {
        return std::nullopt;
    }

    CXString fileNameStr = clang_getFileName(file);
    const char *fileNameC = clang_getCString(fileNameStr);
    if (!fileNameC)
    {
        clang_disposeString(fileNameStr);
        return std::nullopt;
    }
    std::string filePath = fileNameC;
    clang_disposeString(fileNameStr);

    CXString spelling = clang_getCursorSpelling(cursor);
    const char *spellingCStr = clang_getCString(spelling);
    const size_t nameLength = spellingCStr ? utils::GetUTF16Length(spellingCStr) : 0;
    clang_disposeString(spelling);

    CXTranslationUnit tu = clang_Cursor_getTranslationUnit(cursor);
    Location loc;
    // libclang paths are UTF-8
    loc.uri = utils::FilePathToUri(std::filesystem::absolute(std::filesystem::u8path(filePath)).u8string());
    loc.range = {GetPosition(tu, clang_getRangeStart(fullRange)), GetPosition(tu, clang_getRangeEnd(fullRange))};
    loc.selectionRange.start = GetPosition(tu, nameLoc);
    loc.selectionRange.end = {loc.selectionRange.start.line, loc.selectionRange.start.character + nameLength};

    return loc;
}

} // namespace ocls