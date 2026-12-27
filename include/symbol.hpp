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
 A signature without the default address space, which libclang spells out.
 Names that only contain the word are kept.
 */
std::string WithoutPrivate(std::string signature);

/**
 The comment of a declaration as plain text, without its markers
 */
std::string CommentText(CXCursor cursor);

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
