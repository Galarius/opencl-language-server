//
//  capabilities.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 26.12.2026.
//

#pragma once

#include "utils.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ocls {

/**
 What the selected device reports
 */
struct DeviceCapabilities
{
    std::vector<std::string> extensions; // CL_DEVICE_EXTENSIONS
    std::vector<std::string> features;   // CL_DEVICE_OPENCL_C_FEATURES, OpenCL 3.0 and newer
    uint32_t addressBits = 64;           // CL_DEVICE_ADDRESS_BITS
    std::string cxxStandard;             // -cl-std of the newest C++ for OpenCL it builds, empty if none
};

/**
 What files are parsed and built for. The defaults are for having no device: the newest
 versions, with everything enabled.
 */
struct LanguageTarget
{
    std::string cStandard = "CL3.0";                // of OpenCL C files
    std::string cxxStandard = "CLC++2021";          // of C++ for OpenCL files
    std::optional<DeviceCapabilities> capabilities; // without them, everything is enabled
};

inline bool IsCXXStandard(const std::string &standard)
{
    return utils::ToLower(standard).rfind("clc++", 0) == 0;
}

/**
 The \c -cl-std to parse and build a file with.

 \c requested is \c -cl-std from the build options, empty if not set. It applies to every
 file, except that a version of OpenCL C doesn't apply to a C++ file.
 */
inline std::string SelectFileCLStandard(bool isCXX, const std::string &requested, const LanguageTarget &target)
{
    if (!requested.empty() && (!isCXX || IsCXXStandard(requested)))
    {
        return requested;
    }
    return isCXX ? target.cxxStandard : target.cStandard;
}

} // namespace ocls
