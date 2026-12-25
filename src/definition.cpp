//
//  definition.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 7/04/26.
//

#include "definition.hpp"
#include "location.hpp"
#include "log.hpp"

#include <clang-c/Index.h>
#include <cstring>
#include <memory>
#include <vector>

namespace {

auto logger()
{
    return spdlog::get(ocls::LogName::definition);
}

struct VisitorContext
{
    CXCursor target;
    std::vector<CXCursor> *results;
};

CXChildVisitResult visitForDefinitions(CXCursor cursor, CXCursor /*parent*/, CXClientData clientData)
{
    auto *ctx = static_cast<VisitorContext *>(clientData);
    if (clang_isCursorDefinition(cursor))
    {
        // Compare canonical cursors so a definition matches its
        // corresponding (possibly separate) declaration/prototype.
        CXCursor canonicalCursor = clang_getCanonicalCursor(cursor);
        CXCursor canonicalTarget = clang_getCanonicalCursor(ctx->target);
        if (clang_equalCursors(canonicalCursor, canonicalTarget))
        {
            ctx->results->push_back(cursor);
        }
    }

    return CXChildVisit_Recurse;
}

} // namespace

namespace ocls {

class Definition final : public IDefinition
{
public:
    explicit Definition(std::shared_ptr<ITranslationUnitStore> store) : m_store(std::move(store)) {}

    std::vector<Location> GetDefinitions(
        const std::string &filePath, const utils::Position &position) override;

private:
    std::vector<CXCursor> FindDefinitions(CXTranslationUnit tu, CXCursor target);

private:
    std::shared_ptr<ITranslationUnitStore> m_store;
};

std::vector<CXCursor> Definition::FindDefinitions(CXTranslationUnit tu, CXCursor target)
{
    std::vector<CXCursor> results;
    VisitorContext ctx {target, &results};

    CXCursor root = clang_getTranslationUnitCursor(tu);
    clang_visitChildren(root, visitForDefinitions, &ctx);

    return results;
}

std::vector<Location> Definition::GetDefinitions(
    const std::string &filePath, const utils::Position &position)
{
    logger()->debug(
        "Get definitions for {}, position (0-based, UTF-16) {}:{}", filePath, position.line, position.character);

    CXTranslationUnit translationUnit = m_store->GetTranslationUnit(filePath);
    if (!translationUnit)
    {
        logger()->error("No translation unit for {}", filePath);
        return {};
    }
    CXFile file = clang_getFile(translationUnit, filePath.c_str());
    if (!file)
    {
        logger()->error("Unable to get file for {}", filePath);
        return {};
    }

    CXSourceLocation loc = GetSourceLocation(translationUnit, file, position);
    CXCursor cursor = clang_getCursor(translationUnit, loc);
    if (clang_Cursor_isNull(cursor))
    {
        logger()->debug("No cursor found at {}:{}:{}", filePath, position.line, position.character);
        return {};
    }

    // If we're sitting on a reference/use, resolve to the declaration first.
    CXCursor declCursor = clang_getCursorReferenced(cursor);
    if (clang_Cursor_isNull(declCursor))
    {
        declCursor = cursor;
    }

    // If the cursor we resolved to is already a definition, that's
    // the only "definition" - return it directly.
    std::vector<CXCursor> implCursors;
    if (clang_isCursorDefinition(declCursor))
    {
        implCursors.push_back(declCursor);
    }
    else
    {
        implCursors = FindDefinitions(translationUnit, declCursor);
    }

    std::vector<Location> locations;
    locations.reserve(implCursors.size());
    for (const auto &implCursor : implCursors)
    {
        auto location = MakeLocation(implCursor);
        if (location)
        {
            locations.push_back(std::move(*location));
        }
    }

    if (locations.empty())
    {
        logger()->debug("No definitions found for {}:{}:{}", filePath, position.line, position.character);
    }

    return locations;
}

std::shared_ptr<IDefinition> CreateDefinition(std::shared_ptr<ITranslationUnitStore> store)
{
    return std::make_shared<Definition>(std::move(store));
}

} // namespace ocls
