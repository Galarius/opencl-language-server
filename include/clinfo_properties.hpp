//
//  clinfo_properties.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 27.12.2026.
//

#pragma once

#include <nlohmann/json.hpp>
#include <optional>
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
    DeviceExecCapabilities,
    DeviceFPConfig,
    DeviceLocalMemType,
    DeviceMemCacheType,
    DevicePartitionProperties,
    DevicePartitionType,
    DeviceType,
    Extensions,
    Size,
    String,
    UnsignedInt,
    UnsignedLong,
    VectorOfSizes
};

// The value of a property from the bytes of its query, nothing if they don't fit the type
std::optional<nlohmann::json> DecodeProperty(PropertyType type, const std::vector<unsigned char>& value);

nlohmann::json GetPlatformProperties(_cl_platform_id* platform);

nlohmann::json GetDeviceProperties(_cl_device_id* device);

} // namespace ocls
