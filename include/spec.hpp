//
//  spec.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 27/12/26.
//

#pragma once

#include <string_view>

namespace ocls {

/**
 What the OpenCL C specification says about a built-in function.
 */
struct SpecEntry
{
    std::string_view prototypes;  // a line for each, notes between them as comments
    std::string_view description; // paragraphs, separated by empty lines
    std::string_view anchor;      // of the section in the specification
    std::string_view notes;       // about the functions of its reference page, may be empty
};

// nullptr if the specification says nothing about the name
const SpecEntry *FindSpecEntry(std::string_view name);

} // namespace ocls
