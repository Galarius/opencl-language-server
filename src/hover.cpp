//
//  hover.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 12/27/26.
//

#include "hover.hpp"
#include "symbol.hpp"
#include "spec.hpp"
#include "log.hpp"

#include <clang-c/Index.h>

#include <algorithm>
#include <iterator>

namespace {

auto logger()
{
    return spdlog::get(ocls::LogName::hover);
}

using ocls::ToString;

// Built-ins that clang treats as operators, so that a call of one refers to no declaration
constexpr std::string_view operatorBuiltins[] = {"to_global", "to_local", "to_private", "vec_step"};

struct Identifier
{
    std::string name;
    unsigned offset; // where the cursor is asked for
    CXSourceRange range;
};

/**
 The identifier at a location, which may be in the middle of it or just after it, as a
 caret is. \c clang_getToken lexes from the location on, so it would only give the rest
 of the word.
 */
std::optional<Identifier> IdentifierAt(CXTranslationUnit tu, CXFile file, CXSourceLocation location)
{
    size_t size = 0;
    const char *contents = clang_getFileContents(tu, file, &size);
    unsigned offset = 0;
    clang_getSpellingLocation(location, nullptr, nullptr, nullptr, &offset);
    const auto isPart = [contents, size](size_t i) {
        return i < size && ocls::utils::IsIdentifierChar(contents[i]);
    };
    if (!contents)
    {
        return std::nullopt;
    }
    const bool isJustAfter = !isPart(offset) && offset > 0 && isPart(offset - 1);
    if (isJustAfter)
    {
        --offset;
    }
    if (!isPart(offset))
    {
        return std::nullopt;
    }

    size_t start = offset, end = offset;
    while (start > 0 && isPart(start - 1))
    {
        --start;
    }
    while (isPart(end))
    {
        ++end;
    }
    const auto locationOf = [tu, file](size_t at) {
        return clang_getLocationForOffset(tu, file, static_cast<unsigned>(at));
    };
    const std::string name(contents + start, end - start);
    const CXSourceRange range = clang_getRange(locationOf(start), locationOf(end));
    return Identifier {name, offset, range};
}

std::string Spelling(CXCursor cursor)
{
    return ToString(clang_getCursorSpelling(cursor));
}

// Whether a declaration is in the source. One that clang makes up is only its name.
bool IsWritten(CXCursor cursor)
{
    const CXSourceRange extent = clang_getCursorExtent(cursor);
    unsigned start = 0, end = 0;
    clang_getSpellingLocation(clang_getRangeStart(extent), nullptr, nullptr, nullptr, &start);
    clang_getSpellingLocation(clang_getRangeEnd(extent), nullptr, nullptr, nullptr, &end);
    return end - start != Spelling(cursor).size();
}

// Whether the code at an offset is a word of it, rather than of a comment or a string
bool IsCode(CXTranslationUnit tu, CXFile file, unsigned offset)
{
    const ocls::FileTokens tokens(tu, file);
    const unsigned i = tokens.Find(offset);
    if (i == tokens.Size())
    {
        return false;
    }
    return tokens.Kind(i) == CXToken_Identifier || tokens.Kind(i) == CXToken_Keyword;
}

// "#define" with the tokens of the macro, spaced as they are written
std::string MacroSignature(CXTranslationUnit tu, CXCursor cursor)
{
    CXToken *tokens = nullptr;
    unsigned count = 0;
    clang_tokenize(tu, clang_getCursorExtent(cursor), &tokens, &count);
    std::string signature = count > 0 ? "#define " : "";
    unsigned end = 0;
    for (unsigned i = 0; i < count; ++i)
    {
        const CXSourceRange extent = clang_getTokenExtent(tu, tokens[i]);
        unsigned start = 0;
        clang_getSpellingLocation(clang_getRangeStart(extent), nullptr, nullptr, nullptr, &start);
        if (i > 0 && start > end)
        {
            signature += " ";
        }
        clang_getSpellingLocation(clang_getRangeEnd(extent), nullptr, nullptr, nullptr, &end);
        signature += ToString(clang_getTokenSpelling(tu, tokens[i]));
    }
    clang_disposeTokens(tu, tokens, count);
    return signature;
}

std::string Signature(CXTranslationUnit tu, CXCursor cursor)
{
    const auto kind = clang_getCursorKind(cursor);
    if (ocls::IsMadeByCompiler(cursor))
    {
        return Spelling(cursor) + "(...)";
    }
    if (kind == CXCursor_MacroDefinition)
    {
        return MacroSignature(tu, cursor);
    }
    CXPrintingPolicy policy = clang_getCursorPrintingPolicy(cursor);
    clang_PrintingPolicy_setProperty(policy, CXPrintingPolicy_TerseOutput, 1);
    clang_PrintingPolicy_setProperty(policy, CXPrintingPolicy_PolishForDeclaration, 1);
    // "M_PI_F", not the digits that it expands to
    clang_PrintingPolicy_setProperty(policy, CXPrintingPolicy_ConstantsAsWritten, 1);
    auto signature = ToString(clang_getCursorPrettyPrinted(cursor, policy));
    clang_PrintingPolicy_dispose(policy);
    return signature;
}

// The policy spells an access qualifier of an image or a pipe twice
std::string WithoutRepeatedAccess(std::string signature)
{
    for (const std::string access : {"read_only", "write_only", "read_write"})
    {
        // An image gets "__read_only" the second time, a pipe the same word
        for (const auto &repeated : {access + " __" + access, access + " " + access})
        {
            const auto length = repeated.size() - access.size();
            auto at = signature.find(repeated);
            while (at != std::string::npos)
            {
                signature.erase(at + access.size(), length);
                at = signature.find(repeated);
            }
        }
    }
    return signature;
}

// Some built-ins return a vector that is not named by its type, so that the printer adds
// an attribute to their element type: "float f() __attribute__((ext_vector_type(4)))"
std::string WithNamedVectorResult(std::string signature, CXCursor cursor)
{
    const CXType result = clang_getCursorResultType(cursor);
    const auto spelling = ToString(clang_getTypeSpelling(result));
    const auto at = spelling.find(" __attribute__((ext_vector_type(");
    if (at == std::string::npos)
    {
        return signature;
    }
    const auto element = spelling.substr(0, at);
    const auto attribute = spelling.substr(at);
    const bool startsWithElement = signature.rfind(element + " ", 0) == 0;
    if (!startsWithElement || !ocls::utils::EndsWith(signature, attribute))
    {
        return signature;
    }

    // "unsigned int" makes "uint4"
    constexpr std::string_view unsignedPrefix = "unsigned ";
    auto name = element;
    if (name.rfind(unsignedPrefix, 0) == 0)
    {
        name.replace(0, unsignedPrefix.size(), "u");
    }
    const auto size = clang_getNumElements(clang_getCanonicalType(result));
    signature.erase(signature.size() - attribute.size());
    signature.replace(0, element.size(), name + std::to_string(size));
    return signature;
}

std::string EscapeMarkdown(const std::string &text)
{
    constexpr std::string_view special = "\\`*_[]<>#|~";
    std::string result;
    bool isIndentation = true;
    for (const char c : text)
    {
        isIndentation = isIndentation && c == ' ';
        const bool isSpecial = special.find(c) != std::string_view::npos;
        if (isSpecial)
        {
            result += '\\';
        }
        // Lines stay apart
        if (c == '\n')
        {
            result += "  ";
        }
        // Indented lines, as of an example, would make a code block that shows the escapes
        if (isIndentation)
        {
            result += "&nbsp;";
        }
        else
        {
            result += c;
        }
        isIndentation = isIndentation || c == '\n';
    }
    return result;
}

void DescribeFromSpecification(ocls::Hover &hover, const ocls::SpecEntry &entry)
{
    hover.documentation = entry.description;
    hover.notes = entry.notes;
    hover.isMarkdown = true;
    hover.reference = std::string(OPENCL_C_SPECIFICATION_URL) + "#" + std::string(entry.anchor);
}

// What the specification says about a built-in, and otherwise what its declaration says
void Describe(ocls::Hover &hover, CXTranslationUnit tu, CXCursor declaration, const std::string &name)
{
    const bool isBuiltin = ocls::IsBuiltin(declaration);
    const ocls::SpecEntry *entry = isBuiltin ? ocls::FindSpecEntry(name) : nullptr;
    if (entry)
    {
        DescribeFromSpecification(hover, *entry);
        return;
    }

    hover.documentation = ocls::CommentText(declaration);
    const bool isFunction = clang_getCursorKind(declaration) == CXCursor_FunctionDecl;
    const bool isUndocumentedBuiltin = hover.documentation.empty() && isBuiltin && isFunction;
    if (isUndocumentedBuiltin)
    {
        hover.documentation = ocls::BuiltinComments(tu).Find(name);
    }
    hover.reference = isBuiltin ? OPENCL_C_SPECIFICATION_URL : "";
}

} // namespace

namespace ocls {

nlohmann::json Hover::toJson(bool markdownSupport) const
{
    std::string value = signature;
    if (markdownSupport)
    {
        value = "```opencl\n" + signature + "\n```";
    }
    // Comments are shown as they are written
    const auto render = [this, markdownSupport](const std::string &text) {
        if (isMarkdown)
        {
            return markdownSupport ? text : utils::WithoutMarkdown(text);
        }
        return markdownSupport ? EscapeMarkdown(text) : text;
    };
    if (!documentation.empty())
    {
        const auto text = render(documentation);
        value += "\n\n" + text;
    }
    if (!notes.empty())
    {
        const auto text = render(notes);
        const std::string separator = markdownSupport ? "\n\n---\n\n" : "\n\n";
        value += separator + text;
    }
    if (!reference.empty())
    {
        const auto link = markdownSupport ? "[OpenCL C specification](" + reference + ")" : reference;
        value += "\n\n" + link;
    }
    const std::string kind = markdownSupport ? "markdown" : "plaintext";
    const nlohmann::json contents = {{"kind", kind}, {"value", value}};
    return {{"contents", contents}, {"range", ToJson(range)}};
}

class HoverProvider final : public IHover
{
public:
    explicit HoverProvider(std::shared_ptr<ITranslationUnitStore> store) : m_store(std::move(store)) {}

    std::optional<Hover> GetHover(const std::string &filePath, const utils::Position &position) override;

private:
    std::shared_ptr<ITranslationUnitStore> m_store;
};

std::optional<Hover> HoverProvider::GetHover(const std::string &filePath, const utils::Position &position)
{
    logger()->debug(
        "Get hover for {}, position (0-based, UTF-16) {}:{}", filePath, position.line, position.character);

    CXTranslationUnit tu = m_store->GetTranslationUnit(filePath);
    CXFile file = tu ? clang_getFile(tu, filePath.c_str()) : nullptr;
    if (!file)
    {
        logger()->error("No translation unit for {}", filePath);
        return std::nullopt;
    }

    const auto identifier = IdentifierAt(tu, file, GetSourceLocation(tu, file, position));
    if (!identifier)
    {
        return std::nullopt;
    }
    const CXSourceLocation location = clang_getLocationForOffset(tu, file, identifier->offset);
    const CXCursor cursor = clang_getCursor(tu, location);
    const auto [declaration, otherOverloads] = GetReference(cursor);
    // Otherwise the cursor is of something around the identifier, such as a keyword
    const bool isNull = clang_Cursor_isNull(declaration);
    const bool isOfIdentifier = !isNull && Spelling(declaration) == identifier->name;

    Hover hover;
    const CXSourceLocation start = clang_getRangeStart(identifier->range);
    const CXSourceLocation end = clang_getRangeEnd(identifier->range);
    hover.range = {GetPosition(tu, start), GetPosition(tu, end)};

    // A function of the user may have the name of such a built-in, before it became one
    // Only a function is made up by clang. An enum constant or an empty macro is just its name too.
    const bool isFunction = isOfIdentifier && clang_getCursorKind(declaration) == CXCursor_FunctionDecl;
    const bool isUsers = isOfIdentifier && (!isFunction || IsWritten(declaration));
    const auto *operators = std::begin(operatorBuiltins);
    const bool isOperator = std::find(operators, std::end(operatorBuiltins), identifier->name)
                            != std::end(operatorBuiltins);
    if (isOperator && !isUsers && IsCode(tu, file, identifier->offset))
    {
        const SpecEntry *entry = FindSpecEntry(identifier->name);
        if (entry)
        {
            // The compiler has no signature to show
            hover.signature = entry->prototypes;
            DescribeFromSpecification(hover, *entry);
            return hover;
        }
    }
    if (!isOfIdentifier)
    {
        logger()->debug("Nothing is known about '{}'", identifier->name);
        return std::nullopt;
    }

    const auto signature = Signature(tu, declaration);
    hover.signature = WithoutPrivate(signature);
    hover.signature = WithoutRepeatedAccess(hover.signature);
    hover.signature = WithNamedVectorResult(hover.signature, declaration);
    // Such as a label
    if (hover.signature.empty())
    {
        return std::nullopt;
    }
    if (otherOverloads > 0)
    {
        const auto count = std::to_string(otherOverloads);
        hover.signature += "\n// and " + count + " more overloads";
    }
    Describe(hover, tu, declaration, identifier->name);
    return hover;
}

std::shared_ptr<IHover> CreateHover(std::shared_ptr<ITranslationUnitStore> store)
{
    return std::make_shared<HoverProvider>(std::move(store));
}

} // namespace ocls
