//
//  capabilities.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 26.12.2026.
//

#pragma once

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
};

/**
 What files are parsed and built for. The default is for having no device: the newest version, with everything enabled.
 */
struct LanguageTarget
{
    std::string cStandard = "CL3.0";                // of OpenCL C files
    std::optional<DeviceCapabilities> capabilities; // without them, everything is enabled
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
