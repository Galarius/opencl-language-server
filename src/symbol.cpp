//
//  symbol.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 12/27/26.
//

#include "symbol.hpp"
#include "utils.hpp"

#include "embedded_headers.h"

#include <filesystem>
#include <sstream>

namespace {

// The overload that is declared first
CXCursor FirstOverload(CXCursor overloads)
{
    const auto offsetOf = [](CXCursor cursor) {
        unsigned offset = 0;
        clang_getSpellingLocation(clang_getCursorLocation(cursor), nullptr, nullptr, nullptr, &offset);
        return offset;
    };
    CXCursor first = clang_getOverloadedDecl(overloads, 0);
    for (unsigned i = 1; i < clang_getNumOverloadedDecls(overloads); ++i)
    {
        const CXCursor overload = clang_getOverloadedDecl(overloads, i);
        if (offsetOf(overload) < offsetOf(first))
        {
            first = overload;
        }
    }
    return first;
}

CXChildVisitResult visitForComments(CXCursor cursor, CXCursor /*parent*/, CXClientData clientData)
{
    auto *comments = static_cast<std::unordered_map<std::string, std::string> *>(clientData);
    if (clang_getCursorKind(cursor) == CXCursor_FunctionDecl)
    {
        // There are thousands of overloads, so the cheap checks come first
        auto name = ocls::ToString(clang_getCursorSpelling(cursor));
        if (comments->count(name) == 0)
        {
            auto comment = ocls::CommentText(cursor);
            if (!comment.empty() && ocls::IsBuiltin(cursor))
            {
                comments->emplace(std::move(name), std::move(comment));
            }
        }
    }
    return CXChildVisit_Continue;
}

} // namespace

namespace ocls {

std::string ToString(CXString value)
{
    const char *text = clang_getCString(value);
    std::string result = text ? text : "";
    clang_disposeString(value);
    return result;
}

Reference GetReference(CXCursor cursor)
{
    CXCursor declaration = clang_getCursorReferenced(cursor);
    if (clang_Cursor_isNull(declaration))
    {
        declaration = cursor;
    }
    // Arguments that fit no overload leave the call with all of them
    const bool isOverloaded = clang_getCursorKind(declaration) == CXCursor_OverloadedDeclRef;
    const unsigned overloads = isOverloaded ? clang_getNumOverloadedDecls(declaration) : 0;
    if (overloads > 0)
    {
        return {FirstOverload(declaration), overloads - 1};
    }
    return {declaration, 0};
}

bool IsMadeByCompiler(CXCursor cursor)
{
    if (clang_getCursorKind(cursor) != CXCursor_FunctionDecl)
    {
        return false;
    }
    // A declaration that is written starts with its result type instead of the name
    const auto start = clang_getRangeStart(clang_getCursorExtent(cursor));
    const bool startsAtName = clang_equalLocations(start, clang_getCursorLocation(cursor));
    const bool isVariadic = clang_isFunctionTypeVariadic(clang_getCursorType(cursor));
    const bool hasNoArguments = clang_Cursor_getNumArguments(cursor) == 0;
    return startsAtName && isVariadic && hasNoArguments;
}

bool IsBuiltin(CXCursor cursor)
{
    CXFile file = nullptr;
    clang_getSpellingLocation(clang_getCursorLocation(cursor), &file, nullptr, nullptr, nullptr);
    if (!file || IsMadeByCompiler(cursor))
    {
        return true;
    }
    const auto path = std::filesystem::u8path(ToString(clang_getFileName(file)));
    const auto name = path.filename().u8string();
    return resources::get_headers().count(name) > 0;
}

std::string WithoutPrivate(std::string signature)
{
    constexpr std::string_view qualifier = "__private";
    auto at = signature.find(qualifier);
    while (at != std::string::npos)
    {
        const auto end = at + qualifier.size();
        const bool continuesName = at > 0 && utils::IsIdentifierChar(signature[at - 1]);
        const bool isContinued = end < signature.size() && utils::IsIdentifierChar(signature[end]);
        if (continuesName || isContinued)
        {
            at = signature.find(qualifier, end);
            continue;
        }
        const bool isFollowedBySpace = end < signature.size() && signature[end] == ' ';
        const auto length = qualifier.size() + (isFollowedBySpace ? 1 : 0);
        signature.erase(at, length);
        at = signature.find(qualifier, at);
    }
    return signature;
}

std::string CommentText(CXCursor cursor)
{
    const auto comment = ToString(clang_Cursor_getRawCommentText(cursor));
    std::istringstream stream(comment);
    std::string text, line;
    while (std::getline(stream, line))
    {
        utils::Trim(line);
        // "/**", "///", "//!" or the "*" that starts a line of a block. Those with "<"
        // follow what they describe, and come before their prefixes.
        for (const char *marker : {"/**<", "/*!<", "///<", "//!<", "/**", "/*!", "///", "//!", "*/", "*"})
        {
            if (line.rfind(marker, 0) == 0)
            {
                line.erase(0, std::string_view(marker).size());
                break;
            }
        }
        if (utils::EndsWith(line, "*/"))
        {
            line.erase(line.size() - 2);
        }
        utils::Trim(line);
        // Doxygen's marker of the summary says nothing to a reader
        for (const char *command : {"\\brief ", "@brief "})
        {
            if (line.rfind(command, 0) == 0)
            {
                line.erase(0, std::string_view(command).size());
            }
        }
        if (!line.empty() || !text.empty())
        {
            text += line + "\n";
        }
    }
    utils::Trim(text);
    return text;
}

std::string BuiltinComments::Find(const std::string &name)
{
    if (!m_comments)
    {
        m_comments.emplace();
        const CXCursor root = clang_getTranslationUnitCursor(m_tu);
        clang_visitChildren(root, visitForComments, &*m_comments);
    }
    const auto it = m_comments->find(name);
    return it == m_comments->end() ? std::string() : it->second;
}

} // namespace ocls
