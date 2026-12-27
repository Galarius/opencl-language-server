//
//  hover.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 12/27/26.
//

#pragma once

#include "translation.hpp"
#include "location.hpp"

#include <nlohmann/json.hpp>
#include <memory>
#include <optional>
#include <string>

namespace ocls {

/**
 What is shown about the symbol under the cursor
 */
struct Hover
{
    std::string signature;
    std::string documentation; // from the specification or the comment of the declaration
    std::string notes;         // of the specification about related functions
    std::string reference;     // a link to the specification, for built-ins
    utils::Range range;        // of the symbol
    bool isMarkdown = false;   // whether \c documentation and \c notes are, as from the specification

    /**
     An LSP \c Hover, in markdown or, for a client without it, in plain text
     */
    nlohmann::json toJson(bool markdownSupport) const;
};

/**
 Provides `textDocument/hover` results
 */
struct IHover
{
    virtual ~IHover() = default;

    /**
     \note \c position is an LSP position: 0-based, \c character counted in UTF-16 code units
     */
    virtual std::optional<Hover> GetHover(const std::string &filePath, const utils::Position &position) = 0;
};

std::shared_ptr<IHover> CreateHover(std::shared_ptr<ITranslationUnitStore> store);

} // namespace ocls
