//
//  spec.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 27/12/26.
//

#include "spec.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace {

using ocls::SpecEntry;

struct SpecName
{
    std::string_view name;
    std::uint16_t entry; // functions may share one
};

#include "spec_table.inc"

constexpr bool AreSorted()
{
    for (size_t i = 1; i < std::size(specNames); ++i)
    {
        if (specNames[i - 1].name >= specNames[i].name)
        {
            return false;
        }
    }
    return true;
}
static_assert(AreSorted(), "Names are found by binary search");

// Conversions have a name for every type and rounding mode, but one description
std::string_view FamilyName(std::string_view name)
{
    if (name.rfind("convert_", 0) == 0)
    {
        return "convert_destType";
    }
    if (name.rfind("as_", 0) == 0)
    {
        return "as_type";
    }
    return name;
}

} // namespace

namespace ocls {

const SpecEntry *FindSpecEntry(std::string_view name)
{
    const auto wanted = FamilyName(name);
    const auto isBefore = [](const SpecName &entry, std::string_view value) { return entry.name < value; };
    const auto it = std::lower_bound(std::begin(specNames), std::end(specNames), wanted, isBefore);
    if (it == std::end(specNames) || it->name != wanted)
    {
        return nullptr;
    }
    return &specEntries[it->entry];
}

} // namespace ocls
