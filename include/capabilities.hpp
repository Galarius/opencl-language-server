//
//  capabilities.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 26.12.2026.
//

#pragma once

#include <string>

namespace ocls {

/**
 What files are parsed and built for. The default is for having no device: the newest version.
 */
struct LanguageTarget
{
    std::string cStandard = "CL3.0"; // of OpenCL C files
};

/**
 The \c -cl-std to parse and build a file with.

 \c requested is \c -cl-std from the build options, empty if not set.
 */
inline std::string SelectFileCLStandard(const std::string &requested, const LanguageTarget &target)
{
    return requested.empty() ? target.cStandard : requested;
}

} // namespace ocls
