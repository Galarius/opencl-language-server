//
//  clinfo_properties.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 27.12.2026.
//

// The Khronos headers, as Apple's stop at OpenCL 1.2
#define CL_TARGET_OPENCL_VERSION 300

#include "clinfo_properties.hpp"
#include "log.hpp"
#include "utils.hpp"

#include <CL/cl.h>
#include <cstring>

using namespace nlohmann;
using namespace ocls::utils;

namespace {

using ocls::PropertyType;

auto logger()
{
    return spdlog::get(ocls::LogName::clinfo);
}

struct Property
{
    cl_uint field;
    const char* name;
    PropertyType type;
};

using Choices = std::vector<std::pair<cl_bitfield, const char*>>;

#define PROPERTY(field, type) {field, #field, PropertyType::type}
#define CHOICE(value) {value, #value}

const Property platformProperties[] {
    PROPERTY(CL_PLATFORM_NAME, String),
    PROPERTY(CL_PLATFORM_VERSION, String),
    PROPERTY(CL_PLATFORM_VENDOR, String),
    PROPERTY(CL_PLATFORM_PROFILE, String),
    PROPERTY(CL_PLATFORM_EXTENSIONS, Extensions),
};

const Property deviceProperties[] {
    PROPERTY(CL_DEVICE_ADDRESS_BITS, UnsignedInt),
    PROPERTY(CL_DEVICE_BUILT_IN_KERNELS, BuiltInKernels),
    PROPERTY(CL_DEVICE_AVAILABLE, Boolean),
    PROPERTY(CL_DEVICE_COMPILER_AVAILABLE, Boolean),
    PROPERTY(CL_DEVICE_DOUBLE_FP_CONFIG, DeviceFPConfig),
    PROPERTY(CL_DEVICE_ENDIAN_LITTLE, Boolean),
    PROPERTY(CL_DEVICE_ERROR_CORRECTION_SUPPORT, Boolean),
    PROPERTY(CL_DEVICE_EXECUTION_CAPABILITIES, DeviceExecCapabilities),
    PROPERTY(CL_DEVICE_EXTENSIONS, Extensions),
    PROPERTY(CL_DEVICE_GLOBAL_MEM_CACHE_SIZE, UnsignedLong),
    PROPERTY(CL_DEVICE_GLOBAL_MEM_CACHE_TYPE, DeviceMemCacheType),
    PROPERTY(CL_DEVICE_GLOBAL_MEM_CACHELINE_SIZE, UnsignedInt),
    PROPERTY(CL_DEVICE_GLOBAL_MEM_SIZE, UnsignedLong),
    PROPERTY(CL_DEVICE_HOST_UNIFIED_MEMORY, Boolean),
    PROPERTY(CL_DEVICE_IMAGE_SUPPORT, Boolean),
    PROPERTY(CL_DEVICE_IMAGE_MAX_BUFFER_SIZE, Size),
    PROPERTY(CL_DEVICE_IMAGE_MAX_ARRAY_SIZE, Size),
    PROPERTY(CL_DEVICE_IMAGE_PITCH_ALIGNMENT, UnsignedInt),
    PROPERTY(CL_DEVICE_IMAGE_BASE_ADDRESS_ALIGNMENT, UnsignedInt),
    PROPERTY(CL_DEVICE_IMAGE2D_MAX_HEIGHT, Size),
    PROPERTY(CL_DEVICE_IMAGE2D_MAX_WIDTH, Size),
    PROPERTY(CL_DEVICE_IMAGE3D_MAX_DEPTH, Size),
    PROPERTY(CL_DEVICE_IMAGE3D_MAX_HEIGHT, Size),
    PROPERTY(CL_DEVICE_IMAGE3D_MAX_WIDTH, Size),
    PROPERTY(CL_DEVICE_LOCAL_MEM_SIZE, UnsignedLong),
    PROPERTY(CL_DEVICE_LOCAL_MEM_TYPE, DeviceLocalMemType),
    PROPERTY(CL_DEVICE_MAX_CLOCK_FREQUENCY, UnsignedInt),
    PROPERTY(CL_DEVICE_MAX_COMPUTE_UNITS, UnsignedInt),
    PROPERTY(CL_DEVICE_MAX_CONSTANT_ARGS, UnsignedInt),
    PROPERTY(CL_DEVICE_MAX_CONSTANT_BUFFER_SIZE, UnsignedLong),
    PROPERTY(CL_DEVICE_MAX_MEM_ALLOC_SIZE, UnsignedLong),
    PROPERTY(CL_DEVICE_MAX_PARAMETER_SIZE, Size),
    PROPERTY(CL_DEVICE_MAX_READ_IMAGE_ARGS, UnsignedInt),
    PROPERTY(CL_DEVICE_MAX_SAMPLERS, UnsignedInt),
    PROPERTY(CL_DEVICE_MAX_WORK_GROUP_SIZE, Size),
    PROPERTY(CL_DEVICE_MAX_WORK_ITEM_DIMENSIONS, UnsignedInt),
    PROPERTY(CL_DEVICE_MAX_WORK_ITEM_SIZES, VectorOfSizes),
    PROPERTY(CL_DEVICE_MAX_WRITE_IMAGE_ARGS, UnsignedInt),
    PROPERTY(CL_DEVICE_MEM_BASE_ADDR_ALIGN, UnsignedInt),
    PROPERTY(CL_DEVICE_NAME, String),
    PROPERTY(CL_DEVICE_LINKER_AVAILABLE, Boolean),
    PROPERTY(CL_DEVICE_NATIVE_VECTOR_WIDTH_CHAR, UnsignedInt),
    PROPERTY(CL_DEVICE_NATIVE_VECTOR_WIDTH_SHORT, UnsignedInt),
    PROPERTY(CL_DEVICE_NATIVE_VECTOR_WIDTH_INT, UnsignedInt),
    PROPERTY(CL_DEVICE_NATIVE_VECTOR_WIDTH_LONG, UnsignedInt),
    PROPERTY(CL_DEVICE_NATIVE_VECTOR_WIDTH_FLOAT, UnsignedInt),
    PROPERTY(CL_DEVICE_NATIVE_VECTOR_WIDTH_DOUBLE, UnsignedInt),
    PROPERTY(CL_DEVICE_NATIVE_VECTOR_WIDTH_HALF, UnsignedInt),
    PROPERTY(CL_DEVICE_OPENCL_C_VERSION, String),
    PROPERTY(CL_DEVICE_PARTITION_MAX_SUB_DEVICES, UnsignedInt),
    PROPERTY(CL_DEVICE_PARTITION_PROPERTIES, DevicePartitionProperties),
    PROPERTY(CL_DEVICE_PARTITION_AFFINITY_DOMAIN, DeviceAffinityDomain),
    PROPERTY(CL_DEVICE_PARTITION_TYPE, DevicePartitionType),
    PROPERTY(CL_DEVICE_PREFERRED_INTEROP_USER_SYNC, Boolean),
    PROPERTY(CL_DEVICE_PREFERRED_VECTOR_WIDTH_CHAR, UnsignedInt),
    PROPERTY(CL_DEVICE_PREFERRED_VECTOR_WIDTH_SHORT, UnsignedInt),
    PROPERTY(CL_DEVICE_PREFERRED_VECTOR_WIDTH_INT, UnsignedInt),
    PROPERTY(CL_DEVICE_PREFERRED_VECTOR_WIDTH_LONG, UnsignedInt),
    PROPERTY(CL_DEVICE_PREFERRED_VECTOR_WIDTH_FLOAT, UnsignedInt),
    PROPERTY(CL_DEVICE_PREFERRED_VECTOR_WIDTH_DOUBLE, UnsignedInt),
    PROPERTY(CL_DEVICE_PREFERRED_VECTOR_WIDTH_HALF, UnsignedInt),
    PROPERTY(CL_DEVICE_PRINTF_BUFFER_SIZE, Size),
    PROPERTY(CL_DEVICE_PROFILE, String),
    PROPERTY(CL_DEVICE_PROFILING_TIMER_RESOLUTION, Size),
    PROPERTY(CL_DEVICE_REFERENCE_COUNT, UnsignedInt),
    PROPERTY(CL_DEVICE_QUEUE_PROPERTIES, CommandQueueProperties),
    PROPERTY(CL_DEVICE_SINGLE_FP_CONFIG, DeviceFPConfig),
    PROPERTY(CL_DEVICE_TYPE, DeviceType),
    PROPERTY(CL_DEVICE_VENDOR, String),
    PROPERTY(CL_DEVICE_VENDOR_ID, UnsignedInt),
    PROPERTY(CL_DEVICE_VERSION, String),
    PROPERTY(CL_DRIVER_VERSION, String),
};

const Choices commandQueuePropertiesChoices {
    CHOICE(CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE),
    CHOICE(CL_QUEUE_PROFILING_ENABLE),
};
const Choices deviceExecCapabilitiesChoices {
    CHOICE(CL_EXEC_KERNEL),
    CHOICE(CL_EXEC_NATIVE_KERNEL),
};
const Choices devicePartitionChoices {
    CHOICE(CL_DEVICE_PARTITION_EQUALLY),
    CHOICE(CL_DEVICE_PARTITION_BY_COUNTS),
    CHOICE(CL_DEVICE_PARTITION_BY_AFFINITY_DOMAIN),
};
const Choices deviceFPConfigChoices {
    CHOICE(CL_FP_DENORM),
    CHOICE(CL_FP_INF_NAN),
    CHOICE(CL_FP_ROUND_TO_NEAREST),
    CHOICE(CL_FP_ROUND_TO_ZERO),
    CHOICE(CL_FP_ROUND_TO_INF),
    CHOICE(CL_FP_FMA),
    CHOICE(CL_FP_SOFT_FLOAT),
    CHOICE(CL_FP_CORRECTLY_ROUNDED_DIVIDE_SQRT),
};
const Choices deviceMemCacheTypeChoices {
    CHOICE(CL_NONE),
    CHOICE(CL_READ_ONLY_CACHE),
    CHOICE(CL_READ_WRITE_CACHE),
};
const Choices deviceLocalMemTypeChoices {
    CHOICE(CL_NONE),
    CHOICE(CL_LOCAL),
    CHOICE(CL_GLOBAL),
};
const Choices deviceTypeChoices {
    CHOICE(CL_DEVICE_TYPE_CPU),
    CHOICE(CL_DEVICE_TYPE_GPU),
    CHOICE(CL_DEVICE_TYPE_ACCELERATOR),
    CHOICE(CL_DEVICE_TYPE_DEFAULT),
    CHOICE(CL_DEVICE_TYPE_CUSTOM),
};
const Choices deviceAffinityDomainChoices {
    CHOICE(CL_DEVICE_AFFINITY_DOMAIN_NUMA),
    CHOICE(CL_DEVICE_AFFINITY_DOMAIN_L4_CACHE),
    CHOICE(CL_DEVICE_AFFINITY_DOMAIN_L3_CACHE),
    CHOICE(CL_DEVICE_AFFINITY_DOMAIN_L2_CACHE),
    CHOICE(CL_DEVICE_AFFINITY_DOMAIN_L1_CACHE),
    CHOICE(CL_DEVICE_AFFINITY_DOMAIN_NEXT_PARTITIONABLE),
};

json GetStringsArrayFromBitfield(cl_bitfield value, const Choices& choices)
{
    json values = json::array();
    for (const auto& [bitfield, label] : choices)
    {
        if (value & bitfield)
        {
            values.emplace_back(label);
        }
    }
    return values;
}

std::string GetStringFromEnum(cl_bitfield value, const Choices& choices)
{
    for (const auto& [bitfield, label] : choices)
    {
        if (value == bitfield)
        {
            return label;
        }
    }
    return "unknown";
}

template <typename T>
std::optional<T> ReadValue(const std::vector<unsigned char>& bytes)
{
    if (bytes.size() != sizeof(T))
    {
        return std::nullopt;
    }
    T value;
    std::memcpy(&value, bytes.data(), sizeof(T));
    return value;
}

template <typename T>
std::optional<std::vector<T>> ReadValues(const std::vector<unsigned char>& bytes)
{
    if (bytes.size() % sizeof(T) != 0)
    {
        return std::nullopt;
    }
    std::vector<T> values(bytes.size() / sizeof(T));
    if (!values.empty())
    {
        std::memcpy(values.data(), bytes.data(), bytes.size());
    }
    return values;
}

std::string ReadString(const std::vector<unsigned char>& bytes)
{
    return std::string(bytes.begin(), std::find(bytes.begin(), bytes.end(), '\0'));
}

// The entries of a list, without the empty ones
json GetList(const std::string& list, const char* separator)
{
    json entries = json::array();
    for (auto& entry : SplitString(list, separator))
    {
        if (!entry.empty())
        {
            entries.emplace_back(std::move(entry));
        }
    }
    return entries;
}

// The partition types that a device supports
json GetPartitionProperties(const std::vector<cl_device_partition_property>& values)
{
    json types = json::array();
    for (const auto value : values)
    {
        // A lone zero means that the device can't be partitioned
        if (value != 0)
        {
            types.emplace_back(GetStringFromEnum(value, devicePartitionChoices));
        }
    }
    return types;
}

// How a sub-device was created: a type and its arguments, ending with a zero
json GetPartitionType(const std::vector<cl_device_partition_property>& values)
{
    json result = json::array();
    if (values.empty() || values.front() == 0)
    {
        return result;
    }
    const auto type = values.front();
    result.emplace_back(GetStringFromEnum(type, devicePartitionChoices));
    for (size_t i = 1; i < values.size() && values[i] != 0; ++i)
    {
        result.emplace_back(
            type == CL_DEVICE_PARTITION_BY_AFFINITY_DOMAIN
                ? GetStringFromEnum(values[i], deviceAffinityDomainChoices)
                : std::to_string(values[i]));
    }
    return result;
}

// Calls a clGet*Info function for the size of a value, then for the value
template <typename Query>
std::optional<std::vector<unsigned char>> ReadProperty(const Query& query, const Property& property)
{
    size_t size = 0;
    cl_int error = query(property.field, 0, nullptr, &size);
    std::vector<unsigned char> value(size);
    if (error == CL_SUCCESS && size > 0)
    {
        error = query(property.field, size, value.data(), nullptr);
    }
    if (error != CL_SUCCESS)
    {
        logger()->error("Failed to get info for the property '{}', error {}", property.name, error);
        return std::nullopt;
    }
    return value;
}

template <typename Properties, typename Query>
json GetProperties(const Properties& properties, const Query& query)
{
    json info = json::object();
    for (const auto& property : properties)
    {
        logger()->trace("Getting property '{}' ...", property.name);
        const auto bytes = ReadProperty(query, property);
        if (!bytes)
        {
            continue;
        }
        if (auto value = ocls::DecodeProperty(property.type, *bytes))
        {
            info[property.name] = std::move(*value);
        }
        else
        {
            logger()->error("Unexpected value of the property '{}'", property.name);
        }
    }
    return info;
}

} // namespace

namespace ocls {

std::optional<json> DecodeProperty(PropertyType type, const std::vector<unsigned char>& value)
{
    const auto number = [&value](auto zero) -> std::optional<json> {
        const auto result = ReadValue<decltype(zero)>(value);
        return result ? std::optional<json>(*result) : std::nullopt;
    };
    const auto bits = [&value](const Choices& choices) -> std::optional<json> {
        const auto result = ReadValue<cl_bitfield>(value);
        return result ? std::optional<json>(GetStringsArrayFromBitfield(*result, choices)) : std::nullopt;
    };
    const auto name = [](auto result, const Choices& choices) -> std::optional<json> {
        return result ? std::optional<json>(GetStringFromEnum(*result, choices)) : std::nullopt;
    };
    switch (type)
    {
        case PropertyType::Boolean:
        {
            const auto result = ReadValue<cl_bool>(value);
            if (!result || (*result != CL_TRUE && *result != CL_FALSE))
            {
                return std::nullopt;
            }
            return json(*result == CL_TRUE ? "CL_TRUE" : "CL_FALSE");
        }
        case PropertyType::UnsignedInt:
            return number(cl_uint {});
        case PropertyType::UnsignedLong:
            return number(cl_ulong {});
        case PropertyType::Size:
            return number(size_t {});
        case PropertyType::String:
            return json(ReadString(value));
        case PropertyType::Extensions:
            return GetList(ReadString(value), " ");
        case PropertyType::BuiltInKernels:
            return GetList(ReadString(value), ";");
        case PropertyType::VectorOfSizes:
        {
            const auto result = ReadValues<size_t>(value);
            return result ? std::optional<json>(*result) : std::nullopt;
        }
        case PropertyType::DevicePartitionProperties:
        {
            const auto result = ReadValues<cl_device_partition_property>(value);
            return result ? std::optional<json>(GetPartitionProperties(*result)) : std::nullopt;
        }
        case PropertyType::DevicePartitionType:
        {
            const auto result = ReadValues<cl_device_partition_property>(value);
            return result ? std::optional<json>(GetPartitionType(*result)) : std::nullopt;
        }
        case PropertyType::CommandQueueProperties:
            return bits(commandQueuePropertiesChoices);
        case PropertyType::DeviceFPConfig:
            return bits(deviceFPConfigChoices);
        case PropertyType::DeviceExecCapabilities:
            return bits(deviceExecCapabilitiesChoices);
        case PropertyType::DeviceAffinityDomain:
            return bits(deviceAffinityDomainChoices);
        case PropertyType::DeviceType:
            return bits(deviceTypeChoices);
        case PropertyType::DeviceMemCacheType:
            return name(ReadValue<cl_uint>(value), deviceMemCacheTypeChoices);
        case PropertyType::DeviceLocalMemType:
            return name(ReadValue<cl_uint>(value), deviceLocalMemTypeChoices);
    }
    return std::nullopt;
}

json GetPlatformProperties(_cl_platform_id* platform)
{
    return GetProperties(platformProperties, [platform](cl_uint field, size_t size, void* value, size_t* sizeRet) {
        return clGetPlatformInfo(platform, field, size, value, sizeRet);
    });
}

json GetDeviceProperties(_cl_device_id* device)
{
    return GetProperties(deviceProperties, [device](cl_uint field, size_t size, void* value, size_t* sizeRet) {
        return clGetDeviceInfo(device, field, size, value, sizeRet);
    });
}

} // namespace ocls
