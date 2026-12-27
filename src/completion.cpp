//
//  completion.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 8/30/23.
//

#include "completion.hpp"
#include "symbol.hpp"
#include "spec.hpp"
#include "location.hpp"
#include "log.hpp"

#include <clang-c/Index.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

auto logger()
{
    return spdlog::get(ocls::LogName::completion);
}

std::unordered_map<CXCompletionChunkKind, std::string> completeChunkKindSpellingMap = {
    {CXCompletionChunk_Optional, "Optional"},
    {CXCompletionChunk_TypedText, "TypedText"},
    {CXCompletionChunk_Text, "Text"},
    {CXCompletionChunk_Placeholder, "Placeholder"},
    {CXCompletionChunk_Informative, "Informative"},
    {CXCompletionChunk_CurrentParameter, "CurrentParameter"},
    {CXCompletionChunk_LeftParen, "LeftParen"},
    {CXCompletionChunk_RightParen, "RightParen"},
    {CXCompletionChunk_LeftBracket, "LeftBracket"},
    {CXCompletionChunk_RightBracket, "RightBracket"},
    {CXCompletionChunk_LeftBrace, "LeftBrace"},
    {CXCompletionChunk_RightBrace, "RightBrace"},
    {CXCompletionChunk_LeftAngle, "LeftAngle"},
    {CXCompletionChunk_RightAngle, "RightAngle"},
    {CXCompletionChunk_Comma, "Comma"},
    {CXCompletionChunk_ResultType, "ResultType"},
    {CXCompletionChunk_Colon, "Colon"},
    {CXCompletionChunk_SemiColon, "SemiColon"},
    {CXCompletionChunk_Equal, "Equal"},
    {CXCompletionChunk_HorizontalSpace, "HorizontalSpace"},
    {CXCompletionChunk_VerticalSpace, "VerticalSpace"}};

std::string getCompleteChunkKindSpelling(CXCompletionChunkKind chunkKind)
{
    auto valueIt = completeChunkKindSpellingMap.find(chunkKind);
    if (valueIt == completeChunkKindSpellingMap.end())
    {
        return "Unknown";
    }
    return valueIt->second;
}

ocls::CompletionItemKind mapCursorKindToCompletionKind(CXCursorKind cursorKind)
{
    switch (cursorKind)
    {
        case CXCursor_FunctionDecl:
        case CXCursor_CXXMethod:
        case CXCursor_FunctionTemplate:
            return ocls::CompletionItemKind::function;

        case CXCursor_VarDecl:
        case CXCursor_ParmDecl:
            return ocls::CompletionItemKind::variable;

        case CXCursor_StructDecl:
            return ocls::CompletionItemKind::struct_;

        case CXCursor_UnionDecl:
            return ocls::CompletionItemKind::struct_;

        case CXCursor_ClassDecl:
            return ocls::CompletionItemKind::class_;

        case CXCursor_EnumDecl:
            return ocls::CompletionItemKind::enum_;

        case CXCursor_EnumConstantDecl:
            return ocls::CompletionItemKind::enumMember;

        case CXCursor_FieldDecl:
            return ocls::CompletionItemKind::field;

        case CXCursor_TypedefDecl:
        case CXCursor_TypeAliasDecl:
            return ocls::CompletionItemKind::typeParameter;

        case CXCursor_MacroDefinition:
            return ocls::CompletionItemKind::snippet;

        case CXCursor_Constructor:
            return ocls::CompletionItemKind::constructor;

        case CXCursor_Namespace:
            return ocls::CompletionItemKind::module_;

        default:
            return ocls::CompletionItemKind::text;
    }
}

std::string getCompletionDetail(CXCompletionString compString)
{
    std::string detail;

    // Extract return type and parameters from completion chunks
    unsigned numChunks = clang_getNumCompletionChunks(compString);
    for (unsigned i = 0; i < numChunks; ++i)
    {
        CXCompletionChunkKind chunkKind = clang_getCompletionChunkKind(compString, i);
        CXString chunkText = clang_getCompletionChunkText(compString, i);
        const char *text = clang_getCString(chunkText);

        if (!text)
        {
            clang_disposeString(chunkText);
            continue;
        }

        switch (chunkKind)
        {
            case CXCompletionChunk_ResultType:
                detail += text;
                detail += " ";
                break;
            case CXCompletionChunk_LeftParen:
            case CXCompletionChunk_RightParen:
            case CXCompletionChunk_LeftBracket:
            case CXCompletionChunk_RightBracket:
            case CXCompletionChunk_Comma:
            case CXCompletionChunk_Colon:
            case CXCompletionChunk_SemiColon:
                detail += text;
                break;
            case CXCompletionChunk_Placeholder:
                detail += text;
                break;
            default:
                break;
        }
        clang_disposeString(chunkText);
    }

    return detail;
}

std::string getCompletionInsertText(CXCompletionString compString, bool &isSnippet)
{
    std::string insertText;
    isSnippet = false;
    int placeholderIndex = 1;

    unsigned numChunks = clang_getNumCompletionChunks(compString);
    for (unsigned i = 0; i < numChunks; ++i)
    {
        CXCompletionChunkKind chunkKind = clang_getCompletionChunkKind(compString, i);
        CXString chunkText = clang_getCompletionChunkText(compString, i);
        const char *text = clang_getCString(chunkText);

        if (!text)
        {
            clang_disposeString(chunkText);
            continue;
        }

        switch (chunkKind)
        {
            case CXCompletionChunk_TypedText:
                insertText += text;
                break;

            case CXCompletionChunk_Placeholder:
                // Turn placeholders into snippet tab stops: ${1:paramName}
                insertText += "${" + std::to_string(placeholderIndex++) + ":" + text + "}";
                isSnippet = true;
                break;

            case CXCompletionChunk_LeftParen:
            case CXCompletionChunk_RightParen:
            case CXCompletionChunk_LeftBracket:
            case CXCompletionChunk_RightBracket:
            case CXCompletionChunk_LeftBrace:
            case CXCompletionChunk_RightBrace:
            case CXCompletionChunk_LeftAngle:
            case CXCompletionChunk_RightAngle:
            case CXCompletionChunk_Comma:
            case CXCompletionChunk_Colon:
            case CXCompletionChunk_SemiColon:
            case CXCompletionChunk_HorizontalSpace:
                insertText += text;
                break;

            case CXCompletionChunk_ResultType:
            case CXCompletionChunk_Informative:
            case CXCompletionChunk_Optional:
            case CXCompletionChunk_VerticalSpace:
                // Skip — not part of the inserted text
                break;

            default:
                insertText += text;
                break;
        }

        clang_disposeString(chunkText);
    }

    // Add final cursor position $0 after the closing paren if it's a snippet
    if (isSnippet)
    {
        insertText += "$0";
    }

    return insertText;
}

std::string getBriefComment(CXCompletionString compString)
{
    std::string doc;
    CXString brief = clang_getCompletionBriefComment(compString);
    const char *cstr = clang_getCString(brief);
    if (cstr)
    {
        doc += cstr;
    }
    clang_disposeString(brief);
    return doc;
}

std::string getSortText(unsigned priority)
{
    char buffer[32];
    snprintf(buffer, sizeof(buffer), "%05u", priority);
    return std::string(buffer);
}

std::vector<std::string> getCommitCharacters(ocls::CompletionItemKind kind)
{
    // Functions auto-commit with ( and ;
    if (kind == ocls::CompletionItemKind::function || kind == ocls::CompletionItemKind::constructor ||
        kind == ocls::CompletionItemKind::method)
    {
        return {"(", ";"};
    }
    // Other items auto-commit with ;
    return {";"};
}

std::vector<unsigned> getTags(bool deprecated)
{
    std::vector<unsigned> tags;
    if (deprecated)
    {
        tags.push_back(1); // CompletionItemTag::Deprecated
    }
    return tags;
}

bool shouldPreselect(unsigned priority)
{
    // Preselect very high priority items (priority <= 5)
    return priority <= 5;
}

// Functions and macros of the source that have the name of a built-in. A completion item
// has no cursor, so it is recognized as one of them by its name and signature.
class UserDeclarations
{
public:
    explicit UserDeclarations(CXTranslationUnit tu) : m_tu {tu} {}

    bool Contains(const std::string &name, const std::string &detail)
    {
        if (!m_isFilled)
        {
            m_isFilled = true;
            clang_visitChildren(clang_getTranslationUnitCursor(m_tu), Visit, this);
        }
        return m_keys.count(MakeKey(name, detail)) > 0;
    }

private:
    static std::string MakeKey(const std::string &name, const std::string &detail)
    {
        return name + '\n' + detail;
    }

    // What is declared in these is completed by its name alone
    static bool IsTransparent(CXCursor cursor)
    {
        const auto kind = clang_getCursorKind(cursor);
        const bool isAnonymousNamespace = kind == CXCursor_Namespace && clang_Cursor_isAnonymous(cursor);
        return kind == CXCursor_LinkageSpec || isAnonymousNamespace;
    }

    static CXChildVisitResult Visit(CXCursor cursor, CXCursor /*parent*/, CXClientData clientData)
    {
        if (IsTransparent(cursor))
        {
            return CXChildVisit_Recurse;
        }
        static_cast<UserDeclarations *>(clientData)->Add(cursor);
        return CXChildVisit_Continue;
    }

    void Add(CXCursor cursor)
    {
        const auto kind = clang_getCursorKind(cursor);
        if (kind != CXCursor_FunctionDecl && kind != CXCursor_MacroDefinition)
        {
            return;
        }
        const auto name = ocls::ToString(clang_getCursorSpelling(cursor));
        if (!ocls::FindSpecEntry(name) || IsInBuiltinFile(cursor))
        {
            return;
        }
        const auto detail = getCompletionDetail(clang_getCursorCompletionString(cursor));
        m_keys.insert(MakeKey(name, ocls::WithoutPrivate(detail)));
    }

    // There are thousands of built-ins in a few files, so a file is asked about once
    bool IsInBuiltinFile(CXCursor cursor)
    {
        CXFile file = nullptr;
        clang_getSpellingLocation(clang_getCursorLocation(cursor), &file, nullptr, nullptr, nullptr);
        const auto known = m_builtinFiles.find(file);
        if (known != m_builtinFiles.end())
        {
            return known->second;
        }
        const bool isBuiltin = ocls::IsBuiltin(cursor);
        m_builtinFiles.emplace(file, isBuiltin);
        return isBuiltin;
    }

    CXTranslationUnit m_tu;
    bool m_isFilled = false;
    std::unordered_set<std::string> m_keys;
    std::unordered_map<CXFile, bool> m_builtinFiles;
};

// The entry about a built-in function or macro, or nullptr
const ocls::SpecEntry *FindBuiltinEntry(
    const CXCompletionResult &result,
    const std::string &name,
    const std::string &detail,
    UserDeclarations &userDeclarations)
{
    const bool isFunction = result.CursorKind == CXCursor_FunctionDecl;
    const bool isMacro = result.CursorKind == CXCursor_MacroDefinition;
    // A function of a namespace or a class is the user's, whatever its name
    const bool isGlobal = ocls::ToString(clang_getCompletionParent(result.CompletionString, nullptr)).empty();
    if (!(isFunction || isMacro) || !isGlobal)
    {
        return nullptr;
    }
    const ocls::SpecEntry *entry = ocls::FindSpecEntry(name);
    return entry && !userDeclarations.Contains(name, detail) ? entry : nullptr;
}

} // namespace

namespace ocls {

class Completion final : public ICompletion
{
public:
    explicit Completion(std::shared_ptr<ITranslationUnitStore> store) 
        : m_store(std::move(store)) {
        }

    std::vector<CompletionResult> GetCompletions(
        const std::string &filePath, const utils::Position &position) override;

private:
    std::vector<CompletionResult> FilterCompletions(
        CXCodeCompleteResults *compResults,
        const std::string &prefix,
        BuiltinComments &comments,
        UserDeclarations &userDeclarations);

    std::optional<std::string> GetPrefix(
        const CXTranslationUnit &translationUnit,
        const std::string &filePath,
        unsigned lineno,
        unsigned columnno,
        unsigned &startColumnno);

private:
    std::shared_ptr<ITranslationUnitStore> m_store;
};

std::optional<std::string> Completion::GetPrefix(
    const CXTranslationUnit &translationUnit,
    const std::string &filePath,
    unsigned lineno,
    unsigned columnno,
    unsigned &startColumnno)
{
    std::string prefix;
    CXFile file = clang_getFile(translationUnit, filePath.c_str());
    if (!file)
    {
        logger()->error("Unable to get file for {}", filePath);
        return std::nullopt;
    }

    CXSourceLocation startLoc = clang_getLocation(translationUnit, file, lineno, 1);
    CXSourceLocation endLoc = clang_getLocation(translationUnit, file, lineno, columnno);
    CXSourceRange safeRange = clang_getRange(startLoc, endLoc);
    CXToken *tokens = NULL;
    unsigned ntokens = 0;

    clang_tokenize(translationUnit, safeRange, &tokens, &ntokens);

    // Scan backwards from the end of the extracted tokens array
    bool found = false;
    for (int i = static_cast<int>(ntokens) - 1; i >= 0; --i)
    {
        CXSourceRange tokenRange = clang_getTokenExtent(translationUnit, tokens[i]);

        unsigned tLine, tStartCol, tEndCol;
        clang_getSpellingLocation(clang_getRangeStart(tokenRange), NULL, &tLine, &tStartCol, NULL);
        clang_getSpellingLocation(clang_getRangeEnd(tokenRange), NULL, NULL, &tEndCol, NULL);

        // - Must be on our target line
        // - The cursor column must intersect or directly touch this token
        if (tLine == lineno && columnno >= tStartCol && columnno <= tEndCol)
        {
            CXString spelling = clang_getTokenSpelling(translationUnit, tokens[i]);
            prefix = clang_getCString(spelling);
            // Save the start of the token
            startColumnno = tStartCol;
            clang_disposeString(spelling);
            found = true;
            break;
        }
    }

    if (tokens)
    {
        clang_disposeTokens(translationUnit, tokens, ntokens);
    }

    if (found)
    {
        logger()->debug("Target token: {}", prefix.c_str());
        return prefix;
    }
    else
    {
        logger()->warn("Cursor is sitting on a trailing newline or whitespace block.");
    }

    return std::nullopt;
}

std::vector<CompletionResult> Completion::FilterCompletions(
    CXCodeCompleteResults *compResults,
    const std::string &prefix,
    BuiltinComments &comments,
    UserDeclarations &userDeclarations)
{
    std::vector<CompletionResult> completions;
    for (auto i = 0U; i < compResults->NumResults; ++i)
    {
        const CXCompletionResult &result = compResults->Results[i];
        const CXCompletionString &compString = result.CompletionString;

        CXAvailabilityKind availability = clang_getCompletionAvailability(compString);
        // Skip items that are truly unavailable, but allow deprecated items
        if (availability == CXAvailability_NotAvailable || availability == CXAvailability_NotAccessible)
        {
            continue;
        }

        const bool isDeprecated = (availability == CXAvailability_Deprecated);
        const unsigned priority = clang_getCompletionPriority(compString);
        const unsigned numChunks = clang_getNumCompletionChunks(compString);
        for (auto j = 0U; j < numChunks; j++)
        {
            CXCompletionChunkKind chunkKind = clang_getCompletionChunkKind(compString, j);
            if (chunkKind != CXCompletionChunk_TypedText)
            {
                continue;
            }

            CXString chunkText = clang_getCompletionChunkText(compString, j);
            const char *completionCStr = clang_getCString(chunkText);

            if (!completionCStr || strlen(completionCStr) == 0)
            {
                clang_disposeString(chunkText);
                continue;
            }

            if (!prefix.empty() && strncmp(completionCStr, prefix.c_str(), prefix.length()) != 0)
            {
                clang_disposeString(chunkText);
                continue;
            }

            std::string label = completionCStr;
            clang_disposeString(chunkText);

            bool isSnippet;
            std::string detail = WithoutPrivate(getCompletionDetail(compString));
            std::string insertText = WithoutPrivate(getCompletionInsertText(compString, isSnippet));
            CompletionItemKind itemKind = mapCursorKindToCompletionKind(result.CursorKind);
            std::string documentation;
            std::string reference;
            const SpecEntry *entry = FindBuiltinEntry(result, label, detail, userDeclarations);
            if (entry)
            {
                documentation = entry->description;
                reference = SpecificationUrl(entry->anchor);
            }
            else
            {
                documentation = getBriefComment(compString);
                // A function of a namespace or a class is the user's, whatever its name
                if (documentation.empty() && itemKind == CompletionItemKind::function &&
                    ToString(clang_getCompletionParent(compString, nullptr)).empty())
                {
                    documentation = comments.Find(label);
                }
            }
            std::string sortText = getSortText(priority);
            std::vector<std::string> commitChars = getCommitCharacters(itemKind);
            std::vector<unsigned> itemTags = getTags(isDeprecated);
            const bool preselect = shouldPreselect(priority);
            const unsigned resIndex = i;

            if (logger()->should_log(spdlog::level::trace))
            {
                CXString kindName = clang_getCursorKindSpelling(result.CursorKind);
                logger()->trace(
                    "  Index: {}; Priority: {}; Label: {}; Kind: {}; Text {}",
                    resIndex,
                    priority,
                    label,
                    clang_getCString(kindName),
                    getCompleteChunkKindSpelling(chunkKind));
                clang_disposeString(kindName);
            }

            completions.push_back(
                CompletionResult {
                    resIndex,
                    label,
                    detail,
                    insertText,
                    isSnippet,
                    documentation,
                    itemKind,
                    sortText,
                    isDeprecated,
                    commitChars,
                    itemTags,
                    preselect,
                    reference});

            // Stop after the first match.
            break;
        }
    }
    return completions;
}

std::vector<CompletionResult> Completion::GetCompletions(
    const std::string &filePath, const utils::Position &position)
{
    logger()->debug(
        "Get completions for {}, position (0-based, UTF-16) {}:{}", filePath, position.line, position.character);

    CXTranslationUnit translationUnit = m_store->GetTranslationUnit(filePath);
    if (!translationUnit)
    {
        logger()->error("No translation unit for {}", filePath);
        return {};
    }

    const std::string *contentPtr = m_store->GetContent(filePath);
    if (!contentPtr)
    {
        logger()->error("Content is not available for {}", filePath);
        return {};
    }

    CXFile file = clang_getFile(translationUnit, filePath.c_str());
    if (!file)
    {
        logger()->error("Unable to get file for {}", filePath);
        return {};
    }

    // From here on lines and columns are libclang's: 1-based, columns count bytes
    unsigned lineno = 0, columnno = 0;
    clang_getSpellingLocation(GetSourceLocation(translationUnit, file, position), nullptr, &lineno, &columnno, nullptr);

    unsigned completionColumn = columnno;
    auto prefix = GetPrefix(translationUnit, filePath, lineno, columnno, completionColumn);
    if (!prefix)
    {
        logger()->error("Unable to get prefix under cursor in {}", filePath);
        return {};
    }

    CXUnsavedFile unsavedFile;
    unsavedFile.Filename = filePath.c_str();
    unsavedFile.Contents = contentPtr->data();
    unsavedFile.Length = static_cast<unsigned long>(contentPtr->size());

    const unsigned flags = clang_defaultCodeCompleteOptions() | CXCodeComplete_IncludeBriefComments;
    CXCodeCompleteResults *compResults =
        clang_codeCompleteAt(translationUnit, filePath.c_str(), lineno, completionColumn, &unsavedFile, 1, flags);

    std::vector<CompletionResult> completions;
    do
    {
        if (!compResults)
        {
            logger()->trace("No completions available");
            break;
        }

        logger()->trace("Completions: {}", compResults->NumResults);
        BuiltinComments comments(translationUnit);
        UserDeclarations userDeclarations(translationUnit);
        completions = FilterCompletions(compResults, *prefix, comments, userDeclarations);
    } while (false);

    clang_disposeCodeCompleteResults(compResults);
    return completions;
}

std::shared_ptr<ICompletion> CreateCompletion(std::shared_ptr<ITranslationUnitStore> store)
{
    return std::make_shared<Completion>(std::move(store));
}

} // namespace ocls
