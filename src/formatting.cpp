//
//  formatting.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 25/12/26.
//

#include "formatting.hpp"
#include "line_offsets.hpp"
#include "location.hpp"
#include "log.hpp"

#include <clang/Basic/SourceManager.h>
#include <clang/Format/Format.h>
#include <clang/Tooling/Core/Replacement.h>

#include <algorithm>
#include <stdexcept>
#include <vector>

using namespace nlohmann;
namespace format = clang::format;
namespace tooling = clang::tooling;

namespace {

constexpr auto FileStyle = "file";
constexpr auto VisualStudio = "Visual Studio";
// LibFormat has no "Visual Studio" preset. This is the style that the C/C++ extension for
// VS Code (vscode-cpptools) describes the `Visual Studio` value as similar to. 
// See `clang_format_style` in
// https://github.com/microsoft/vscode-cpptools/blob/main/Extension/package.nls.json
constexpr auto VisualStudioStyle =
    "{BasedOnStyle: LLVM, UseTab: Never, IndentWidth: 4, TabWidth: 4, BreakBeforeBraces: Allman, "
    "AllowShortIfStatementsOnASingleLine: false, IndentCaseLabels: false, ColumnLimit: 0, "
    "AccessModifierOffset: -4, NamespaceIndentation: All, FixNamespaceComments: false}";

auto logger()
{
    return spdlog::get(ocls::LogName::formatting);
}

// Whether the offset is between the "\r" and the "\n" of a line break, which a position can't express
bool SplitsCRLF(const std::string &content, size_t offset)
{
    return offset > 0 && offset < content.size() && content[offset - 1] == '\r' && content[offset] == '\n';
}

// The replacement as an LSP `TextEdit`, with the pair "\r\n" kept together
json ToTextEdit(
    const std::string &content, 
    const tooling::Replacement &replacement, 
    ocls::utils::PositionCursor &cursor)
{
    size_t start = replacement.getOffset();
    size_t end = start + replacement.getLength();
    std::string text = replacement.getReplacementText().str();

    if (SplitsCRLF(content, end))
    {
        if (end > start && !text.empty() && text.back() == '\r')
        {
            // The "\r" stays as it is
            --end;
            text.pop_back();
        }
        else
        {
            ++end;
            text += '\n';
        }
    }
    if (SplitsCRLF(content, start))
    {
        --start;
        text.insert(0, "\r");
    }

    const auto startPosition = cursor.MoveTo(start);
    const auto endPosition = cursor.MoveTo(end);
    return {{"range", ocls::ToJson(ocls::utils::Range {startPosition, endPosition})}, {"newText", text}};
}

tooling::Range GetAffectedRange(const std::string &content, const std::optional<ocls::utils::Range> &range)
{
    if (!range)
    {
        return tooling::Range(0, static_cast<unsigned>(content.size()));
    }

    const auto lines = ocls::GetLineOffsets(content);
    const size_t start = ocls::utils::PositionToOffset(content, lines, range->start);
    size_t end = ocls::utils::PositionToOffset(content, lines, range->end);
    // A selection that ends at the beginning of a line does not include that line
    if (end > start && range->end.character == 0)
    {
        --end;
    }
    end = std::max(start, end);
    return tooling::Range(
        static_cast<unsigned>(start), 
        static_cast<unsigned>(end - start));
}

} // namespace

namespace ocls {

class Formatter final : public IFormatter
{
public:
    explicit Formatter(std::shared_ptr<ITranslationUnitStore> store)
        : m_store {std::move(store)}
    {}

    void SetStyle(const std::string &style, const std::string &fallbackStyle) override;

    nlohmann::json Format(const std::string &filePath, const std::optional<utils::Range> &range) override;

    std::optional<std::string> FormatText(
        const std::string &filePath, 
        const std::optional<utils::Range> &range) override;

private:
    const std::string *GetContent(const std::string &filePath) const;
    tooling::Replacements GetReplacements(
        const std::string &filePath,
        const std::string &content,
        const std::optional<utils::Range> &range) const;

    format::FormatStyle GetStyle(const std::string &filePath, const std::string &content) const;

private:
    std::shared_ptr<ITranslationUnitStore> m_store;
    std::string m_style = FileStyle;
    std::string m_fallbackStyle = format::DefaultFallbackStyle;
};

void Formatter::SetStyle(const std::string &style, const std::string &fallbackStyle)
{
    m_style = style.empty() ? FileStyle : style;
    m_fallbackStyle = fallbackStyle.empty() ? format::DefaultFallbackStyle : fallbackStyle;
    logger()->debug("Style: '{}', fallback style: '{}'", m_style, m_fallbackStyle);
}

format::FormatStyle Formatter::GetStyle(const std::string &filePath, const std::string &content) const
{
    const std::string styleName = m_style == VisualStudio ? VisualStudioStyle : m_style;
    // "Visual Studio" is not a built-in style, so it can't be passed as a fallback to LibFormat.
    // Ask for "none" instead and replace it afterwards.
    const bool useVisualStudioFallback = m_fallbackStyle == VisualStudio;
    auto style = format::getStyle(styleName, filePath, useVisualStudioFallback ? "none" : m_fallbackStyle, content);
    if (style && useVisualStudioFallback && m_style == FileStyle && *style == format::getNoStyle())
    {
        style = format::getStyle(VisualStudioStyle, filePath, "none", content);
    }
    if (!style)
    {
        throw std::runtime_error(llvm::toString(style.takeError()));
    }
    return *style;
}

const std::string *Formatter::GetContent(const std::string &filePath) const
{
    const std::string *content = m_store->GetContent(filePath);
    if (!content)
    {
        logger()->error("Content is not available for {}", filePath);
    }
    return content;
}

tooling::Replacements Formatter::GetReplacements(
    const std::string &filePath,
    const std::string &content,
    const std::optional<utils::Range> &range) const
{
    if (const char *encoding = clang::SrcMgr::ContentCache::getInvalidBOM(content))
    {
        throw std::runtime_error(std::string("Unsupported encoding: ") + encoding);
    }

    const auto style = GetStyle(filePath, content);
    std::vector<tooling::Range> ranges {GetAffectedRange(content, range)};

    // Sort includes first, then reformat
    tooling::Replacements replacements = format::sortIncludes(style, content, ranges, filePath);
    auto sorted = tooling::applyAllReplacements(content, replacements);
    if (!sorted)
    {
        throw std::runtime_error(llvm::toString(sorted.takeError()));
    }
    ranges = tooling::calculateRangesAfterReplacements(replacements, ranges);
    return replacements.merge(format::reformat(style, *sorted, ranges, filePath));
}

std::optional<std::string> Formatter::FormatText(
    const std::string &filePath, 
    const std::optional<utils::Range> &range)
{
    const std::string *content = GetContent(filePath);
    if (!content)
    {
        return std::nullopt;
    }
    const auto replacements = GetReplacements(filePath, *content, range);
    auto result = tooling::applyAllReplacements(*content, replacements);
    if (!result)
    {
        throw std::runtime_error(llvm::toString(result.takeError()));
    }
    return *result;
}

nlohmann::json Formatter::Format(const std::string &filePath, const std::optional<utils::Range> &range)
{
    const std::string *contentPtr = GetContent(filePath);
    if (!contentPtr)
    {
        return nullptr;
    }
    const std::string &content = *contentPtr;
    const auto replacements = GetReplacements(filePath, content, range);

    json edits = json::array();
    // Replacements are sorted by offset and don't overlap
    utils::PositionCursor cursor(content);
    for (const auto &replacement : replacements)
    {
        edits.push_back(ToTextEdit(content, replacement, cursor));
    }
    return edits;
}

std::shared_ptr<IFormatter> CreateFormatter(std::shared_ptr<ITranslationUnitStore> store)
{
    return std::make_shared<Formatter>(std::move(store));
}

} // namespace ocls
