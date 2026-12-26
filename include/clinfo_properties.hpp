//
//  clinfo_properties.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 27.12.2026.
//

#pragma once

#include <cstdint>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <vector>

// As cl_platform_id and cl_device_id, so that both cl.hpp and the Khronos headers fit
struct _cl_platform_id;
struct _cl_device_id;

namespace ocls {

enum class PropertyType
{
    Boolean,
    BuiltInKernels,
    CommandQueueProperties,
    DeviceAffinityDomain,
    DeviceAtomicCapabilities,
    DeviceEnqueueCapabilities,
    DeviceExecCapabilities,
    DeviceFPConfig,
    DeviceLocalMemType,
    DeviceMemCacheType,
    DeviceSVMCapabilities,
    DevicePartitionProperties,
    DevicePartitionType,
    DeviceType,
    Extensions,
    NameVersions,
    Size,
    String,
    UnsignedInt,
    UnsignedLong,
    VectorOfSizes,
    Version
};

// The cl_version of a CL_DEVICE_VERSION or CL_PLATFORM_VERSION string, 1.0 if there is none
uint32_t ParseOpenCLVersion(const std::string& version);

// The value of a property from the bytes of its query, nothing if they don't fit the type
std::optional<nlohmann::json> DecodeProperty(PropertyType type, const std::vector<unsigned char>& value);

nlohmann::json GetPlatformProperties(_cl_platform_id* platform);

nlohmann::json GetDeviceProperties(_cl_device_id* device);

} // namespace ocls
