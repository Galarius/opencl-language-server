//
//  location.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 7/04/26.
//

#pragma once

#include "utils.hpp"

#include <clang-c/Index.h>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace ocls {

inline nlohmann::json ToJson(const utils::Position &position)
{
    return {{"line", position.line}, {"character", position.character}};
}

inline nlohmann::json ToJson(const utils::Range &range)
{
    return {{"start", ToJson(range.start)}, {"end", ToJson(range.end)}};
}

/**
 Represents a single resolved location, matching the fields needed to
 build either an LSP `Location` or `LocationLink`.
 */
struct Location
{
    std::string uri;
    utils::Range range;
    // Narrower "selection" range (usually just the identifier),
    // used for `targetSelectionRange` in `LocationLink`.
    utils::Range selectionRange;

    nlohmann::json toJson(bool linkSupport) const
    {
        if (linkSupport)
        {
            return nlohmann::json {
                {"targetUri", uri},
                {"targetRange", ToJson(range)},
                {"targetSelectionRange", ToJson(selectionRange)}};
        }
        return nlohmann::json {{"uri", uri}, {"range", ToJson(selectionRange)}};
    }
};

/**
 libclang counts columns in bytes and LSP in UTF-16 code units. Returns the location
 of \c position in \c file, converting between the two.
 */
CXSourceLocation GetSourceLocation(CXTranslationUnit tu, CXFile file, const utils::Position &position);

/**
 The position of a libclang location.
 */
utils::Position GetPosition(CXTranslationUnit tu, CXSourceLocation location);

/**
 Build a \c Location from a cursor, splitting the "full" extent (e.g. the
 whole function/struct body) from the narrower "selection" extent (just
 the identifier), matching what LocationLink needs. Returns \c std::nullopt
 if the cursor is null or its file cannot be resolved.
 */
std::optional<Location> MakeLocation(CXCursor cursor);

} // namespace ocls