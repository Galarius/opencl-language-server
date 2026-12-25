//
//  formatting.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 25/12/26.
//

#pragma once

#include "translation.hpp"
#include "utils.hpp"

#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace ocls {

/**
 Provides text document formatting and range formatting.
 */
struct IFormatter
{
    virtual ~IFormatter() = default;

    /**
     * Set the value of the `-style` and `-fallback-style` options of `clang-format`.
     * "Visual Studio" is accepted in addition to the values supported by LibFormat.
     * An empty string restores the default of `clang-format`.
     */
    virtual void SetStyle(const std::string &style, const std::string &fallbackStyle) = 0;

    /**
     * Returns an array of LSP `TextEdit` for the whole document,
     * or for the lines touched by \c range when it is provided.
     * Returns null if the document is not open.
     *
     * \throws std::runtime_error if the style is invalid or formatting fails.
     */
    virtual nlohmann::json Format(
        const std::string &filePath, 
        const std::optional<utils::Range> &range) = 0;

    /**
     * Same as \c Format, but returns the formatted document instead of the edits,
     * or \c std::nullopt if the document is not open.
     */
    virtual std::optional<std::string> FormatText(
        const std::string &filePath, 
        const std::optional<utils::Range> &range) = 0;
};

std::shared_ptr<IFormatter> CreateFormatter(std::shared_ptr<ITranslationUnitStore> store);

} // namespace ocls
