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
#include <CL/cl_ext.h>
#include <cstring>
#include <regex>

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
    // The OpenCL version that brought the query, devices older than it aren't asked
    cl_version since;
    // Whether it takes an extension, a device without it rejects the query
    bool optional;
};

using Choices = std::vector<std::pair<cl_bitfield, const char*>>;

#define PROPERTY(field, type) {field, #field, PropertyType::type, CL_MAKE_VERSION(1, 0, 0), false}
#define PROPERTY_SINCE(major, minor, field, type) \
    {field, #field, PropertyType::type, CL_MAKE_VERSION(major, minor, 0), false}
#define EXTENSION_PROPERTY(field, type) {field, #field, PropertyType::type, CL_MAKE_VERSION(1, 0, 0), true}
#define CHOICE(value) {value, #value}

const Property platformProperties[] {
    PROPERTY(CL_PLATFORM_NAME, String),
    PROPERTY(CL_PLATFORM_VERSION, String),
    PROPERTY(CL_PLATFORM_VENDOR, String),
    PROPERTY(CL_PLATFORM_PROFILE, String),
    PROPERTY(CL_PLATFORM_EXTENSIONS, Extensions),
    PROPERTY_SINCE(2, 1, CL_PLATFORM_HOST_TIMER_RESOLUTION, UnsignedLong),
    PROPERTY_SINCE(3, 0, CL_PLATFORM_NUMERIC_VERSION, Version),
    PROPERTY_SINCE(3, 0, CL_PLATFORM_EXTENSIONS_WITH_VERSION, NameVersions),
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
    EXTENSION_PROPERTY(CL_DEVICE_HALF_FP_CONFIG, DeviceFPConfig),
    PROPERTY(CL_DEVICE_MIN_DATA_TYPE_ALIGN_SIZE, UnsignedInt),
    PROPERTY_SINCE(2, 0, CL_DEVICE_MAX_READ_WRITE_IMAGE_ARGS, UnsignedInt),
    PROPERTY_SINCE(2, 0, CL_DEVICE_MAX_GLOBAL_VARIABLE_SIZE, Size),
    PROPERTY_SINCE(2, 0, CL_DEVICE_GLOBAL_VARIABLE_PREFERRED_TOTAL_SIZE, Size),
    PROPERTY_SINCE(2, 0, CL_DEVICE_QUEUE_ON_DEVICE_PROPERTIES, CommandQueueProperties),
    PROPERTY_SINCE(2, 0, CL_DEVICE_QUEUE_ON_DEVICE_PREFERRED_SIZE, UnsignedInt),
    PROPERTY_SINCE(2, 0, CL_DEVICE_QUEUE_ON_DEVICE_MAX_SIZE, UnsignedInt),
    PROPERTY_SINCE(2, 0, CL_DEVICE_MAX_ON_DEVICE_QUEUES, UnsignedInt),
    PROPERTY_SINCE(2, 0, CL_DEVICE_MAX_ON_DEVICE_EVENTS, UnsignedInt),
    PROPERTY_SINCE(2, 0, CL_DEVICE_SVM_CAPABILITIES, DeviceSVMCapabilities),
    PROPERTY_SINCE(2, 0, CL_DEVICE_MAX_PIPE_ARGS, UnsignedInt),
    PROPERTY_SINCE(2, 0, CL_DEVICE_PIPE_MAX_ACTIVE_RESERVATIONS, UnsignedInt),
    PROPERTY_SINCE(2, 0, CL_DEVICE_PIPE_MAX_PACKET_SIZE, UnsignedInt),
    PROPERTY_SINCE(2, 0, CL_DEVICE_PREFERRED_PLATFORM_ATOMIC_ALIGNMENT, UnsignedInt),
    PROPERTY_SINCE(2, 0, CL_DEVICE_PREFERRED_GLOBAL_ATOMIC_ALIGNMENT, UnsignedInt),
    PROPERTY_SINCE(2, 0, CL_DEVICE_PREFERRED_LOCAL_ATOMIC_ALIGNMENT, UnsignedInt),
    PROPERTY_SINCE(2, 1, CL_DEVICE_IL_VERSION, String),
    PROPERTY_SINCE(2, 1, CL_DEVICE_MAX_NUM_SUB_GROUPS, UnsignedInt),
    PROPERTY_SINCE(2, 1, CL_DEVICE_SUB_GROUP_INDEPENDENT_FORWARD_PROGRESS, Boolean),
    PROPERTY_SINCE(3, 0, CL_DEVICE_NUMERIC_VERSION, Version),
    PROPERTY_SINCE(3, 0, CL_DEVICE_EXTENSIONS_WITH_VERSION, NameVersions),
    PROPERTY_SINCE(3, 0, CL_DEVICE_ILS_WITH_VERSION, NameVersions),
    PROPERTY_SINCE(3, 0, CL_DEVICE_BUILT_IN_KERNELS_WITH_VERSION, NameVersions),
    PROPERTY_SINCE(3, 0, CL_DEVICE_OPENCL_C_ALL_VERSIONS, NameVersions),
    PROPERTY_SINCE(3, 0, CL_DEVICE_OPENCL_C_FEATURES, NameVersions),
    PROPERTY_SINCE(3, 0, CL_DEVICE_ATOMIC_MEMORY_CAPABILITIES, DeviceAtomicCapabilities),
    PROPERTY_SINCE(3, 0, CL_DEVICE_ATOMIC_FENCE_CAPABILITIES, DeviceAtomicCapabilities),
    PROPERTY_SINCE(3, 0, CL_DEVICE_DEVICE_ENQUEUE_CAPABILITIES, DeviceEnqueueCapabilities),
    PROPERTY_SINCE(3, 0, CL_DEVICE_NON_UNIFORM_WORK_GROUP_SUPPORT, Boolean),
    PROPERTY_SINCE(3, 0, CL_DEVICE_WORK_GROUP_COLLECTIVE_FUNCTIONS_SUPPORT, Boolean),
    PROPERTY_SINCE(3, 0, CL_DEVICE_GENERIC_ADDRESS_SPACE_SUPPORT, Boolean),
    PROPERTY_SINCE(3, 0, CL_DEVICE_PIPE_SUPPORT, Boolean),
    PROPERTY_SINCE(3, 0, CL_DEVICE_PREFERRED_WORK_GROUP_SIZE_MULTIPLE, Size),
    PROPERTY_SINCE(3, 0, CL_DEVICE_LATEST_CONFORMANCE_VERSION_PASSED, String),
};

const Choices commandQueuePropertiesChoices {
    CHOICE(CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE),
    CHOICE(CL_QUEUE_PROFILING_ENABLE),
};
const Choices deviceAtomicCapabilitiesChoices {
    CHOICE(CL_DEVICE_ATOMIC_ORDER_RELAXED),
    CHOICE(CL_DEVICE_ATOMIC_ORDER_ACQ_REL),
    CHOICE(CL_DEVICE_ATOMIC_ORDER_SEQ_CST),
    CHOICE(CL_DEVICE_ATOMIC_SCOPE_WORK_ITEM),
    CHOICE(CL_DEVICE_ATOMIC_SCOPE_WORK_GROUP),
    CHOICE(CL_DEVICE_ATOMIC_SCOPE_DEVICE),
    CHOICE(CL_DEVICE_ATOMIC_SCOPE_ALL_DEVICES),
};
const Choices deviceEnqueueCapabilitiesChoices {
    CHOICE(CL_DEVICE_QUEUE_SUPPORTED),
    CHOICE(CL_DEVICE_QUEUE_REPLACEABLE_DEFAULT),
};
const Choices deviceSVMCapabilitiesChoices {
    CHOICE(CL_DEVICE_SVM_COARSE_GRAIN_BUFFER),
    CHOICE(CL_DEVICE_SVM_FINE_GRAIN_BUFFER),
    CHOICE(CL_DEVICE_SVM_FINE_GRAIN_SYSTEM),
    CHOICE(CL_DEVICE_SVM_ATOMICS),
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

std::string FormatVersion(cl_version version)
{
    return std::to_string(CL_VERSION_MAJOR(version)) + "." + std::to_string(CL_VERSION_MINOR(version)) + "." +
        std::to_string(CL_VERSION_PATCH(version));
}

// As "name 1.0.0"
json GetNameVersions(const std::vector<cl_name_version>& values)
{
    json entries = json::array();
    for (const auto& value : values)
    {
        const auto* end = std::find(std::begin(value.name), std::end(value.name), '\0');
        entries.emplace_back(std::string(std::begin(value.name), end) + " " + FormatVersion(value.version));
    }
    return entries;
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
cl_int ReadProperty(const Query& query, cl_uint field, std::vector<unsigned char>& value)
{
    size_t size = 0;
    cl_int error = query(field, 0, nullptr, &size);
    value.resize(size);
    if (error == CL_SUCCESS && size > 0)
    {
        error = query(field, size, value.data(), nullptr);
    }
    return error;
}

// \c versionField is the query of the OpenCL version of what \c query asks
template <typename Properties, typename Query>
json GetProperties(const Properties& properties, cl_uint versionField, const Query& query)
{
    std::vector<unsigned char> bytes;
    const bool hasVersion = ReadProperty(query, versionField, bytes) == CL_SUCCESS;
    const auto version = ocls::ParseOpenCLVersion(hasVersion ? ReadString(bytes) : "");

    json info = json::object();
    for (const auto& property : properties)
    {
        if (property.since > version)
        {
            continue;
        }
        logger()->trace("Getting property '{}' ...", property.name);
        const auto error = ReadProperty(query, property.field, bytes);
        // Apple answers an unknown query with either of the two
        if (property.optional && (error == CL_INVALID_VALUE || error == CL_INVALID_OPERATION))
        {
            continue;
        }
        if (error != CL_SUCCESS)
        {
            logger()->error("Failed to get info for the property '{}', error {}", property.name, error);
            continue;
        }
        if (auto value = ocls::DecodeProperty(property.type, bytes))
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

uint32_t ParseOpenCLVersion(const std::string& version)
{
    std::smatch match;
    if (std::regex_search(version, match, std::regex(R"(^OpenCL (\d+)\.(\d+))")))
    {
        return CL_MAKE_VERSION(std::stoi(match[1]), std::stoi(match[2]), 0);
    }
    return CL_MAKE_VERSION(1, 0, 0);
}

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
        case PropertyType::DeviceAtomicCapabilities:
            return bits(deviceAtomicCapabilitiesChoices);
        case PropertyType::DeviceEnqueueCapabilities:
            return bits(deviceEnqueueCapabilitiesChoices);
        case PropertyType::DeviceSVMCapabilities:
            return bits(deviceSVMCapabilitiesChoices);
        case PropertyType::Version:
        {
            const auto result = ReadValue<cl_version>(value);
            return result ? std::optional<json>(FormatVersion(*result)) : std::nullopt;
        }
        case PropertyType::NameVersions:
        {
            const auto result = ReadValues<cl_name_version>(value);
            return result ? std::optional<json>(GetNameVersions(*result)) : std::nullopt;
        }
        case PropertyType::DeviceMemCacheType:
            return name(ReadValue<cl_uint>(value), deviceMemCacheTypeChoices);
        case PropertyType::DeviceLocalMemType:
            return name(ReadValue<cl_uint>(value), deviceLocalMemTypeChoices);
    }
    return std::nullopt;
}

json GetPlatformProperties(_cl_platform_id* platform)
{
    return GetProperties(platformProperties, CL_PLATFORM_VERSION, [platform](cl_uint field, size_t size, void* value, size_t* sizeRet) {
        return clGetPlatformInfo(platform, field, size, value, sizeRet);
    });
}

json GetDeviceProperties(_cl_device_id* device)
{
    return GetProperties(deviceProperties, CL_DEVICE_VERSION, [device](cl_uint field, size_t size, void* value, size_t* sizeRet) {
        return clGetDeviceInfo(device, field, size, value, sizeRet);
    });
}

} // namespace ocls
