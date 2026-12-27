//
//  symbol.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 12/27/26.
//

#pragma once

#include <clang-c/Index.h>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace ocls {

/**
 The text of \c value, which is disposed
 */
std::string ToString(CXString value);

/**
 What a cursor refers to
 */
struct Reference
{
    CXCursor declaration;    // or the cursor itself if it refers to nothing
    unsigned otherOverloads; // if a call fits no overload, \c declaration is the first
};

Reference GetReference(CXCursor cursor);

/**
 Functions such as \c read_pipe have no declaration, libclang makes one up where they are first called
 */
bool IsMadeByCompiler(CXCursor cursor);

/**
 Declared by the compiler itself or by one of its headers
 */
bool IsBuiltin(CXCursor cursor);

/**
 The section of the specification about a built-in
 */
std::string SpecificationUrl(std::string_view anchor);

/**
 A link to it, for a client with or without markdown
 */
std::string SpecificationLink(const std::string &url, bool markdownSupport);

/**
 A signature without the default address space, which libclang spells out.
 Names that only contain the word are kept.
 */
std::string WithoutPrivate(std::string signature);

/**
 The comment of a declaration as plain text, without its markers
 */
std::string CommentText(CXCursor cursor);

/**
 The tokens of a whole file, comments included
 */
class FileTokens
{
public:
    FileTokens(CXTranslationUnit tu, CXFile file);
    ~FileTokens();
    FileTokens(const FileTokens &) = delete;
    FileTokens &operator=(const FileTokens &) = delete;

    // The token that covers an offset, or \c Size() if there is none
    unsigned Find(unsigned offset) const;
    unsigned Size() const { return m_count; }
    CXTokenKind Kind(unsigned i) const { return clang_getTokenKind(m_tokens[i]); }
    // Empty unless the token is a comment
    std::string Comment(unsigned i) const;
    unsigned StartLine(unsigned i) const;
    unsigned EndLine(unsigned i) const;

private:
    CXTranslationUnit m_tu;
    CXToken *m_tokens = nullptr;
    unsigned m_count = 0;
};

/**
 The headers comment only one of the overloads of a built-in function, so the
 comments are looked up by name
 */
class BuiltinComments
{
public:
    explicit BuiltinComments(CXTranslationUnit tu) : m_tu {tu} {}

    // Empty if the headers say nothing about the function
    std::string Find(const std::string &name);

private:
    CXTranslationUnit m_tu;
    // Filled on the first search
    std::optional<std::unordered_map<std::string, std::string>> m_comments;
};

} // namespace ocls
