//
//  clinfo.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 5.2.2023.
//

#include "clinfo.hpp"
#include "log.hpp"
#include "utils.hpp"

#include <array>
#include <sstream>
#include <regex>
#include <unordered_map>

using namespace nlohmann;
using namespace ocls::utils;
using ocls::ICLInfo;

namespace {

auto logger()
{
    return spdlog::get(ocls::LogName::clinfo);
}

// Apple's headers stop at OpenCL 1.2
#ifdef CL_VERSION_3_0
using NameVersion = cl_name_version;
#else
struct NameVersion
{
    cl_uint version;
    char name[64];
};
#define CL_DEVICE_OPENCL_C_ALL_VERSIONS 0x1066
#define CL_DEVICE_OPENCL_C_FEATURES 0x106F
#endif

// Apple's headers don't have cl_ext_cxx_for_opencl
#ifndef CL_DEVICE_CXX_FOR_OPENCL_NUMERIC_VERSION_EXT
#define CL_DEVICE_CXX_FOR_OPENCL_NUMERIC_VERSION_EXT 0x4230
#endif

const std::unordered_map<cl_bool, std::string> booleanChoices {
    {CL_TRUE, "CL_TRUE"},
    {CL_FALSE, "CL_FALSE"},
};
const std::unordered_map<cl_bitfield, std::string> commandQueuePropertiesChoices {
    {CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE, "CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE"},
    {CL_QUEUE_PROFILING_ENABLE, "CL_QUEUE_PROFILING_ENABLE"},
};
const std::unordered_map<cl_bitfield, std::string> deviceFPConfigChoices {
    {CL_FP_DENORM, "CL_FP_DENORM"},
    {CL_FP_INF_NAN, "CL_FP_INF_NAN"},
    {CL_FP_ROUND_TO_NEAREST, "CL_FP_ROUND_TO_NEAREST"},
    {CL_FP_ROUND_TO_ZERO, "CL_FP_ROUND_TO_ZERO"},
    {CL_FP_ROUND_TO_INF, "CL_FP_ROUND_TO_INF"},
    {CL_FP_FMA, "CL_FP_FMA"},
};
const std::unordered_map<cl_bitfield, std::string> deviceExecCapabilitiesChoices {
    {CL_EXEC_KERNEL, "CL_EXEC_KERNEL"},
    {CL_EXEC_NATIVE_KERNEL, "CL_EXEC_NATIVE_KERNEL"},
};
const std::unordered_map<cl_bitfield, std::string> deviceMemCacheTypeChoices {
    {CL_NONE, "CL_NONE"}, {CL_READ_ONLY_CACHE, "CL_READ_ONLY_CACHE"}, {CL_READ_WRITE_CACHE, "CL_READ_WRITE_CACHE"}};
const std::unordered_map<cl_bitfield, std::string> deviceLocalMemTypeChoices {
    {CL_LOCAL, "CL_LOCAL"},
    {CL_GLOBAL, "CL_GLOBAL"},
};
const std::unordered_map<cl_bitfield, std::string> deviceTypeChoices {
    {CL_DEVICE_TYPE_CPU, "CL_DEVICE_TYPE_CPU"},
    {CL_DEVICE_TYPE_GPU, "CL_DEVICE_TYPE_GPU"},
    {CL_DEVICE_TYPE_ACCELERATOR, "CL_DEVICE_TYPE_ACCELERATOR"},
    {CL_DEVICE_TYPE_DEFAULT, "CL_DEVICE_TYPE_DEFAULT"},
};
const std::unordered_map<intptr_t, std::string> devicePartitionPropertyChoices {
    {CL_DEVICE_PARTITION_EQUALLY, "CL_DEVICE_PARTITION_EQUALLY"},
    {CL_DEVICE_PARTITION_BY_COUNTS, "CL_DEVICE_PARTITION_BY_COUNTS"},
    {CL_DEVICE_PARTITION_BY_AFFINITY_DOMAIN, "CL_DEVICE_PARTITION_BY_AFFINITY_DOMAIN"},
};
const std::unordered_map<cl_device_affinity_domain, std::string> deviceAffinityDomainChoices {
    {CL_DEVICE_AFFINITY_DOMAIN_NUMA, "CL_DEVICE_AFFINITY_DOMAIN_NUMA"},
    {CL_DEVICE_AFFINITY_DOMAIN_L4_CACHE, "CL_DEVICE_AFFINITY_DOMAIN_L4_CACHE"},
    {CL_DEVICE_AFFINITY_DOMAIN_L3_CACHE, "CL_DEVICE_AFFINITY_DOMAIN_L3_CACHE"},
    {CL_DEVICE_AFFINITY_DOMAIN_L2_CACHE, "CL_DEVICE_AFFINITY_DOMAIN_L2_CACHE"},
    {CL_DEVICE_AFFINITY_DOMAIN_L1_CACHE, "CL_DEVICE_AFFINITY_DOMAIN_L1_CACHE"},
    {CL_DEVICE_AFFINITY_DOMAIN_NEXT_PARTITIONABLE, "CL_DEVICE_AFFINITY_DOMAIN_NEXT_PARTITIONABLE"},
};

enum class PropertyType
{
    Boolean,
    CommandQueueProperties,
    DeviceAffinityDomain,
    DeviceExecCapabilities,
    DeviceFPConfig,
    DeviceLocalMemType,
    DeviceMemCacheType,
    DeviceType,
    Size,
    String,
    UnsignedInt,
    UnsignedLong,
    VectorOfSizes,
    VectorOfDevicePartitionProperties
};

struct CLPlatformInfo
{
    cl_platform_info field;
    std::string name;
};

struct CLDeviceInfo
{
    cl_device_info field;
    std::string name;
    PropertyType type;
};

std::array<CLPlatformInfo, 4> platformProperties {{
    {CL_PLATFORM_NAME, "CL_PLATFORM_NAME"},
    {CL_PLATFORM_VERSION, "CL_PLATFORM_VERSION"},
    {CL_PLATFORM_VENDOR, "CL_PLATFORM_VENDOR"},
    {CL_PLATFORM_PROFILE, "CL_PLATFORM_PROFILE"},
}};

std::array<CLDeviceInfo, 72> deviceProperties {{
    {CL_DEVICE_ADDRESS_BITS, "CL_DEVICE_ADDRESS_BITS", PropertyType::UnsignedInt},
    {CL_DEVICE_BUILT_IN_KERNELS, "CL_DEVICE_BUILT_IN_KERNELS", PropertyType::String},
    {CL_DEVICE_AVAILABLE, "CL_DEVICE_AVAILABLE", PropertyType::Boolean},
    {CL_DEVICE_COMPILER_AVAILABLE, "CL_DEVICE_COMPILER_AVAILABLE", PropertyType::Boolean},
    {CL_DEVICE_DOUBLE_FP_CONFIG, "CL_DEVICE_DOUBLE_FP_CONFIG", PropertyType::DeviceFPConfig},
    {CL_DEVICE_ENDIAN_LITTLE, "CL_DEVICE_ENDIAN_LITTLE", PropertyType::Boolean},
    {CL_DEVICE_ERROR_CORRECTION_SUPPORT, "CL_DEVICE_ERROR_CORRECTION_SUPPORT", PropertyType::Boolean},
    {CL_DEVICE_EXECUTION_CAPABILITIES, "CL_DEVICE_EXECUTION_CAPABILITIES", PropertyType::DeviceExecCapabilities},
    {CL_DEVICE_EXTENSIONS, "CL_DEVICE_EXTENSIONS", PropertyType::String},
    {CL_DEVICE_GLOBAL_MEM_CACHE_SIZE, "CL_DEVICE_GLOBAL_MEM_CACHE_SIZE", PropertyType::UnsignedLong},
    {CL_DEVICE_GLOBAL_MEM_CACHE_TYPE, "CL_DEVICE_GLOBAL_MEM_CACHE_TYPE", PropertyType::DeviceMemCacheType},
    {CL_DEVICE_GLOBAL_MEM_CACHELINE_SIZE, "CL_DEVICE_GLOBAL_MEM_CACHELINE_SIZE", PropertyType::UnsignedInt},
    {CL_DEVICE_GLOBAL_MEM_SIZE, "CL_DEVICE_GLOBAL_MEM_SIZE", PropertyType::UnsignedLong},
    {CL_DEVICE_HOST_UNIFIED_MEMORY, "CL_DEVICE_HOST_UNIFIED_MEMORY", PropertyType::Boolean},
    {CL_DEVICE_IMAGE_SUPPORT, "CL_DEVICE_IMAGE_SUPPORT", PropertyType::Boolean},
    {CL_DEVICE_IMAGE_MAX_BUFFER_SIZE, "CL_DEVICE_IMAGE_MAX_BUFFER_SIZE", PropertyType::Size},
    {CL_DEVICE_IMAGE_MAX_ARRAY_SIZE, "CL_DEVICE_IMAGE_MAX_ARRAY_SIZE", PropertyType::Size},
    {CL_DEVICE_IMAGE_PITCH_ALIGNMENT, "CL_DEVICE_IMAGE_PITCH_ALIGNMENT", PropertyType::UnsignedInt},
    {CL_DEVICE_IMAGE_BASE_ADDRESS_ALIGNMENT, "CL_DEVICE_IMAGE_BASE_ADDRESS_ALIGNMENT", PropertyType::UnsignedInt},
    {CL_DEVICE_IMAGE2D_MAX_HEIGHT, "CL_DEVICE_IMAGE2D_MAX_HEIGHT", PropertyType::Size},
    {CL_DEVICE_IMAGE2D_MAX_WIDTH, "CL_DEVICE_IMAGE2D_MAX_WIDTH", PropertyType::Size},
    {CL_DEVICE_IMAGE3D_MAX_DEPTH, "CL_DEVICE_IMAGE3D_MAX_DEPTH", PropertyType::Size},
    {CL_DEVICE_IMAGE3D_MAX_HEIGHT, "CL_DEVICE_IMAGE3D_MAX_HEIGHT", PropertyType::Size},
    {CL_DEVICE_IMAGE3D_MAX_WIDTH, "CL_DEVICE_IMAGE3D_MAX_WIDTH", PropertyType::Size},
    {CL_DEVICE_LOCAL_MEM_SIZE, "CL_DEVICE_LOCAL_MEM_SIZE", PropertyType::Size},
    {CL_DEVICE_LOCAL_MEM_TYPE, "CL_DEVICE_LOCAL_MEM_TYPE", PropertyType::UnsignedLong},
    {CL_DEVICE_MAX_CLOCK_FREQUENCY, "CL_DEVICE_MAX_CLOCK_FREQUENCY", PropertyType::UnsignedInt},
    {CL_DEVICE_MAX_COMPUTE_UNITS, "CL_DEVICE_MAX_COMPUTE_UNITS", PropertyType::UnsignedInt},
    {CL_DEVICE_MAX_CONSTANT_ARGS, "CL_DEVICE_MAX_CONSTANT_ARGS", PropertyType::UnsignedInt},
    {CL_DEVICE_MAX_CONSTANT_BUFFER_SIZE, "CL_DEVICE_MAX_CONSTANT_BUFFER_SIZE", PropertyType::UnsignedLong},
    {CL_DEVICE_MAX_MEM_ALLOC_SIZE, "CL_DEVICE_MAX_MEM_ALLOC_SIZE", PropertyType::UnsignedLong},
    {CL_DEVICE_MAX_PARAMETER_SIZE, "CL_DEVICE_MAX_PARAMETER_SIZE", PropertyType::Size},
    {CL_DEVICE_MAX_READ_IMAGE_ARGS, "CL_DEVICE_MAX_READ_IMAGE_ARGS", PropertyType::UnsignedInt},
    {CL_DEVICE_MAX_SAMPLERS, "CL_DEVICE_MAX_SAMPLERS", PropertyType::UnsignedInt},
    {CL_DEVICE_MAX_WORK_GROUP_SIZE, "CL_DEVICE_MAX_WORK_GROUP_SIZE", PropertyType::Size},
    {CL_DEVICE_MAX_WORK_ITEM_DIMENSIONS, "CL_DEVICE_MAX_WORK_ITEM_DIMENSIONS", PropertyType::UnsignedInt},
    {CL_DEVICE_MAX_WORK_ITEM_SIZES, "CL_DEVICE_MAX_WORK_ITEM_SIZES", PropertyType::VectorOfSizes},
    {CL_DEVICE_MAX_WRITE_IMAGE_ARGS, "CL_DEVICE_MAX_WRITE_IMAGE_ARGS", PropertyType::UnsignedInt},
    {CL_DEVICE_MEM_BASE_ADDR_ALIGN, "CL_DEVICE_MEM_BASE_ADDR_ALIGN", PropertyType::UnsignedInt},
    {CL_DEVICE_NAME, "CL_DEVICE_NAME", PropertyType::String},
    {CL_DEVICE_LINKER_AVAILABLE, "CL_DEVICE_LINKER_AVAILABLE", PropertyType::Boolean},
    {CL_DEVICE_NATIVE_VECTOR_WIDTH_CHAR, "CL_DEVICE_NATIVE_VECTOR_WIDTH_CHAR", PropertyType::UnsignedInt},
    {CL_DEVICE_NATIVE_VECTOR_WIDTH_SHORT, "CL_DEVICE_NATIVE_VECTOR_WIDTH_SHORT", PropertyType::UnsignedInt},
    {CL_DEVICE_NATIVE_VECTOR_WIDTH_INT, "CL_DEVICE_NATIVE_VECTOR_WIDTH_INT", PropertyType::UnsignedInt},
    {CL_DEVICE_NATIVE_VECTOR_WIDTH_LONG, "CL_DEVICE_NATIVE_VECTOR_WIDTH_LONG", PropertyType::UnsignedInt},
    {CL_DEVICE_NATIVE_VECTOR_WIDTH_FLOAT, "CL_DEVICE_NATIVE_VECTOR_WIDTH_FLOAT", PropertyType::UnsignedInt},
    {CL_DEVICE_NATIVE_VECTOR_WIDTH_DOUBLE, "CL_DEVICE_NATIVE_VECTOR_WIDTH_DOUBLE", PropertyType::UnsignedInt},
    {CL_DEVICE_NATIVE_VECTOR_WIDTH_HALF, "CL_DEVICE_NATIVE_VECTOR_WIDTH_HALF", PropertyType::UnsignedInt},
    {CL_DEVICE_OPENCL_C_VERSION, "CL_DEVICE_OPENCL_C_VERSION", PropertyType::String},
    {CL_DEVICE_PARTITION_MAX_SUB_DEVICES, "CL_DEVICE_PARTITION_MAX_SUB_DEVICES", PropertyType::UnsignedInt},
    {CL_DEVICE_PARTITION_PROPERTIES, "CL_DEVICE_PARTITION_PROPERTIES", PropertyType::VectorOfDevicePartitionProperties},
    {CL_DEVICE_PARTITION_AFFINITY_DOMAIN, "CL_DEVICE_PARTITION_AFFINITY_DOMAIN", PropertyType::DeviceAffinityDomain},
    {CL_DEVICE_PARTITION_TYPE, "CL_DEVICE_PARTITION_TYPE", PropertyType::VectorOfDevicePartitionProperties},
    {CL_DEVICE_PREFERRED_INTEROP_USER_SYNC, "CL_DEVICE_PREFERRED_INTEROP_USER_SYNC", PropertyType::Boolean},
    {CL_DEVICE_PREFERRED_VECTOR_WIDTH_CHAR, "CL_DEVICE_PREFERRED_VECTOR_WIDTH_CHAR", PropertyType::UnsignedInt},
    {CL_DEVICE_PREFERRED_VECTOR_WIDTH_SHORT, "CL_DEVICE_PREFERRED_VECTOR_WIDTH_SHORT", PropertyType::UnsignedInt},
    {CL_DEVICE_PREFERRED_VECTOR_WIDTH_INT, "CL_DEVICE_PREFERRED_VECTOR_WIDTH_INT", PropertyType::UnsignedInt},
    {CL_DEVICE_PREFERRED_VECTOR_WIDTH_LONG, "CL_DEVICE_PREFERRED_VECTOR_WIDTH_LONG", PropertyType::UnsignedInt},
    {CL_DEVICE_PREFERRED_VECTOR_WIDTH_FLOAT, "CL_DEVICE_PREFERRED_VECTOR_WIDTH_FLOAT", PropertyType::UnsignedInt},
    {CL_DEVICE_PREFERRED_VECTOR_WIDTH_DOUBLE, "CL_DEVICE_PREFERRED_VECTOR_WIDTH_DOUBLE", PropertyType::UnsignedInt},
    {CL_DEVICE_PREFERRED_VECTOR_WIDTH_HALF, "CL_DEVICE_PREFERRED_VECTOR_WIDTH_HALF", PropertyType::UnsignedInt},
    {CL_DEVICE_PRINTF_BUFFER_SIZE, "CL_DEVICE_PRINTF_BUFFER_SIZE", PropertyType::Size},
    {CL_DEVICE_PROFILE, "CL_DEVICE_PROFILE", PropertyType::String},
    {CL_DEVICE_PROFILING_TIMER_RESOLUTION, "CL_DEVICE_PROFILING_TIMER_RESOLUTION", PropertyType::Size},
    {CL_DEVICE_REFERENCE_COUNT, "CL_DEVICE_REFERENCE_COUNT", PropertyType::UnsignedInt},
    {CL_DEVICE_QUEUE_PROPERTIES, "CL_DEVICE_QUEUE_PROPERTIES", PropertyType::DeviceLocalMemType},
    {CL_DEVICE_SINGLE_FP_CONFIG, "CL_DEVICE_SINGLE_FP_CONFIG", PropertyType::DeviceFPConfig},
    {CL_DEVICE_TYPE, "CL_DEVICE_TYPE", PropertyType::DeviceType},
    {CL_DEVICE_VENDOR, "CL_DEVICE_VENDOR", PropertyType::String},
    {CL_DEVICE_VENDOR_ID, "CL_DEVICE_VENDOR_ID", PropertyType::UnsignedInt},
    {CL_DEVICE_VERSION, "CL_DEVICE_VERSION", PropertyType::String},
    {CL_DRIVER_VERSION, "CL_DRIVER_VERSION", PropertyType::String},
}};

json GetStringsArrayFromBitfield(cl_bitfield value, const std::unordered_map<cl_bitfield, std::string>& options)
{
    json values;
    for (auto& [bitfield, label] : options)
    {
        if (value & bitfield)
        {
            values.emplace_back(label);
        }
    }
    return values;
}

std::string GetStringFromEnum(cl_bitfield value, const std::unordered_map<cl_bitfield, std::string>& options)
{
    for (auto& [bitfield, label] : options)
    {
        if (value == bitfield)
        {
            return label;
        }
    }
    return "unknown";
}

json GetExtensions(const std::string& strExtensions)
{
    auto extensions = SplitString(strExtensions, " ");
    return json(extensions);
}

json GetKernels(const std::string& strKernels)
{
    auto kernels = SplitString(strKernels, ";");
    if (kernels.size() == 1 && kernels.front().empty())
    {
        return {};
    }
    return json(kernels);
}

json::object_t GetDeviceJSONInfo(const cl::Device& device)
{
    logger()->trace("Getting device info...");
    json info;
    for (auto& property : deviceProperties)
    {
        logger()->trace("Getting device property '{}' ...", property.name);
        try
        {
            switch (property.type)
            {
                case PropertyType::UnsignedInt:
                {
                    cl_uint value = 0;
                    device.getInfo(property.field, &value);
                    info[property.name] = value;
                    break;
                }
                case PropertyType::Boolean:
                {
                    cl_bool value = 0;
                    device.getInfo(property.field, &value);
                    info[property.name] = booleanChoices.at(value);
                    break;
                }
                case PropertyType::DeviceFPConfig:
                {
                    cl_bitfield value = 0;
                    device.getInfo(property.field, &value);
                    info[property.name] = GetStringsArrayFromBitfield(value, deviceFPConfigChoices);
                    break;
                }
                case PropertyType::DeviceExecCapabilities:
                {
                    cl_bitfield value = 0;
                    device.getInfo(property.field, &value);
                    info[property.name] = GetStringsArrayFromBitfield(value, deviceFPConfigChoices);
                    break;
                }
                case PropertyType::String:
                {
                    std::string value;
                    device.getInfo(property.field, &value);
                    if (property.name == "CL_DEVICE_EXTENSIONS")
                    {
                        info[property.name] = GetExtensions(value);
                    }
                    else if (property.name == "CL_DEVICE_BUILT_IN_KERNELS")
                    {
                        info[property.name] = GetKernels(value);
                    }
                    else
                    {
                        info[property.name] = value;
                    }
                    break;
                }
                case PropertyType::UnsignedLong:
                {
                    cl_ulong value = 0;
                    device.getInfo(property.field, &value);
                    info[property.name] = value;
                    break;
                }
                case PropertyType::DeviceMemCacheType:
                {
                    cl_bitfield value = 0;
                    device.getInfo(property.field, &value);
                    info[property.name] = GetStringFromEnum(value, deviceMemCacheTypeChoices);
                    break;
                }
                case PropertyType::Size:
                {
                    std::size_t value = 0;
                    device.getInfo(property.field, &value);
                    info[property.name] = value;
                    break;
                }
                case PropertyType::VectorOfSizes:
                {
                    std::vector<std::size_t> values;
                    device.getInfo(property.field, &values);
                    info[property.name] = json(values);
                    break;
                }
                case PropertyType::DeviceLocalMemType:
                {
                    cl_bitfield value = 0;
                    device.getInfo(property.field, &value);
                    info[property.name] = GetStringFromEnum(value, deviceLocalMemTypeChoices);
                    break;
                }
                case PropertyType::CommandQueueProperties:
                {
                    cl_bitfield value = 0;
                    device.getInfo(property.field, &value);
                    info[property.name] = GetStringsArrayFromBitfield(value, commandQueuePropertiesChoices);
                    break;
                }
                case PropertyType::DeviceType:
                {
                    cl_bitfield value = 0;
                    device.getInfo(property.field, &value);
                    info[property.name] = GetStringsArrayFromBitfield(value, deviceTypeChoices);
                    break;
                }
                case PropertyType::VectorOfDevicePartitionProperties:
                {
                    std::vector<cl_device_partition_property> values;
                    device.getInfo(property.field, &values);
                    json partitionProperties;
                    for (size_t i = 0; i < values.size(); ++i)
                    {
                        auto value = values[i];
                        switch (value)
                        {
                            case CL_DEVICE_PARTITION_EQUALLY:
                            case CL_DEVICE_PARTITION_BY_AFFINITY_DOMAIN:
                                partitionProperties.emplace_back(devicePartitionPropertyChoices.at(value));
                                if (i + 1 < values.size())
                                {
                                    partitionProperties.emplace_back(std::to_string(values[i++]));
                                }
                                break;
                            case CL_DEVICE_PARTITION_BY_COUNTS:
                                partitionProperties.emplace_back(devicePartitionPropertyChoices.at(value));
                                while (i + 1 < values.size() && values[i + 1] != CL_DEVICE_PARTITION_BY_COUNTS_LIST_END)
                                {
                                    partitionProperties.emplace_back(std::to_string(values[i++]));
                                }
                                break;
                            case 0:
                                // The device cannot be partitioned (i.e. there is no partitioning scheme supported by
                                // the device that will return at least two sub-devices)
                                break;
                            default:
                                logger()->warn("Unexpected value '{}' (property '{}')", value, property.name);
                                break;
                        }
                    }
                    info[property.name] = partitionProperties;
                    break;
                }
                case PropertyType::DeviceAffinityDomain:
                {
                    cl_bitfield value = 0;
                    device.getInfo(property.field, &value);
                    info[property.name] = GetStringsArrayFromBitfield(value, deviceAffinityDomainChoices);
                    break;
                }
            }
        }
        catch (const cl::Error& err)
        {
            logger()->error("Failed to get info for the property '{}', {}", property.name, err.what());
        }
        catch (const std::out_of_range& err)
        {
            logger()->error("Unexpected value for the property '{}', {}", property.name, err.what());
        }
    }
    return info;
}

uint32_t CalculateDeviceID(const cl::Device& device)
{
    logger()->trace("Calculating device ID...");
    try
    {
        auto name = device.getInfo<CL_DEVICE_NAME>();
        auto type = device.getInfo<CL_DEVICE_TYPE>();
        auto version = device.getInfo<CL_DEVICE_VERSION>();
        auto vendor = device.getInfo<CL_DEVICE_VENDOR>();
        auto vendorID = device.getInfo<CL_DEVICE_VENDOR_ID>();
        auto driverVersion = device.getInfo<CL_DRIVER_VERSION>();
        auto identifier = std::move(name) + std::to_string(type) + std::move(version) + std::move(vendor) +
            std::to_string(vendorID) + std::move(driverVersion);
        return CRC32(identifier.begin(), identifier.end());
    }
    catch (const cl::Error& err)
    {
        logger()->error("Failed to calculate the device uuid, {}", err.what());
    }
    return 0;
}

uint32_t CalculatePlatformID(const cl::Platform& platform)
{
    logger()->trace("Calculating platform ID...");
    try
    {
        const auto name = platform.getInfo<CL_PLATFORM_NAME>();
        const auto version = platform.getInfo<CL_PLATFORM_VERSION>();
        const auto vendor = platform.getInfo<CL_PLATFORM_VENDOR>();
        const auto profile = platform.getInfo<CL_PLATFORM_PROFILE>();
        const auto identifier = name + version + vendor + profile;
        return CRC32(identifier.begin(), identifier.end());
    }
    catch (const cl::Error& err)
    {
        logger()->error("Failed to calculate the platform uuid, {}", err.what());
    }
    return 0;
}

std::vector<cl::Platform> GetPlatforms()
{
    logger()->trace("Getting platforms...");
    std::vector<cl::Platform> platforms;
    try
    {
        cl::Platform::get(&platforms);
    }
    catch (cl::Error& err)
    {
        logger()->error("Failed to find OpenCL platforms, {}", err.what());
    }
    return platforms;
}

std::string GetPlatformDescription(const cl::Platform& platform)
{
    try
    {
        auto name = platform.getInfo<CL_PLATFORM_NAME>();
        auto vendor = platform.getInfo<CL_PLATFORM_VENDOR>();
        auto version = platform.getInfo<CL_PLATFORM_VERSION>();
        auto profile = platform.getInfo<CL_PLATFORM_PROFILE>();
        auto description = "name: " + std::move(name) + "; " + "vendor: " + std::move(vendor) + "; " +
            "version: " + std::move(version) + "; " + "profile: " + std::move(profile);
        return description;
    }
    catch (cl::Error& err)
    {
        logger()->error("Failed to get the platform's description, {}", err.what());
    }
    return "unknown";
}

size_t GetDevicePowerIndex(const cl::Device& device)
{
    logger()->trace("Getting device power index...");
    try
    {
        const size_t maxComputeUnits = device.getInfo<CL_DEVICE_MAX_COMPUTE_UNITS>();
        const size_t maxClockFrequency = device.getInfo<CL_DEVICE_MAX_CLOCK_FREQUENCY>();
        return maxComputeUnits * maxClockFrequency;
    }
    catch (const cl::Error& err)
    {
        logger()->error("Failed to get the device's power index, {}", err.what());
    }
    return 0;
}

// Empty for devices older than OpenCL 3.0, which don't know these queries
std::vector<NameVersion> GetNameVersions(const cl::Device& device, cl_device_info info)
{
    size_t size = 0;
    if (clGetDeviceInfo(device(), info, 0, nullptr, &size) != CL_SUCCESS || size == 0)
    {
        return {};
    }
    std::vector<NameVersion> values(size / sizeof(NameVersion));
    if (clGetDeviceInfo(device(), info, values.size() * sizeof(NameVersion), values.data(), nullptr) != CL_SUCCESS)
    {
        return {};
    }
    return values;
}

std::string GetCLStandard(const cl::Device& device)
{
    std::vector<uint32_t> allVersions;
    for (const auto& item : GetNameVersions(device, CL_DEVICE_OPENCL_C_ALL_VERSIONS))
    {
        allVersions.push_back(item.version);
    }
    return ocls::SelectCLStandard(device.getInfo<CL_DEVICE_OPENCL_C_VERSION>(), allVersions);
}

std::optional<ocls::DeviceCapabilities> GetDeviceCapabilities(const cl::Device& device)
{
    try
    {
        ocls::DeviceCapabilities capabilities;
        std::istringstream extensions(device.getInfo<CL_DEVICE_EXTENSIONS>().c_str());
        for (std::string name; extensions >> name;)
        {
            capabilities.extensions.push_back(name);
        }
        for (const auto& item : GetNameVersions(device, CL_DEVICE_OPENCL_C_FEATURES))
        {
            capabilities.features.emplace_back(item.name);
        }
        capabilities.addressBits = device.getInfo<CL_DEVICE_ADDRESS_BITS>();
        const auto& names = capabilities.extensions;
        if (std::find(names.begin(), names.end(), "cl_ext_cxx_for_opencl") != names.end())
        {
            cl_uint version = 0;
            // the oldest version applies if the query fails
            clGetDeviceInfo(
                device(), CL_DEVICE_CXX_FOR_OPENCL_NUMERIC_VERSION_EXT, sizeof(version), &version, nullptr);
            capabilities.cxxStandard = ocls::SelectCXXStandard(version);
        }
        return capabilities;
    }
    catch (const cl::Error& err)
    {
        logger()->error("Failed to get the device's capabilities, {}", err.what());
    }
    return std::nullopt;
}

std::string GetDeviceDescription(const cl::Device& device)
{
    try
    {
        auto name = device.getInfo<CL_DEVICE_NAME>();
        auto type = device.getInfo<CL_DEVICE_TYPE>();
        auto version = device.getInfo<CL_DEVICE_VERSION>();
        auto vendor = device.getInfo<CL_DEVICE_VENDOR>();
        auto vendorID = device.getInfo<CL_DEVICE_VENDOR_ID>();
        auto driverVersion = device.getInfo<CL_DRIVER_VERSION>();
        auto description = "name: " + std::move(name) + "; " + "type: " + std::to_string(type) + "; " +
            "version: " + std::move(version) + "; " + "vendor: " + std::move(vendor) + "; " +
            "vendorID: " + std::to_string(vendorID) + "; " + "driverVersion: " + std::move(driverVersion);
        return description;
    }
    catch (cl::Error& err)
    {
        logger()->error("Failed to get the device's description, {}", err.what());
    }
    return "unknown";
}

json GetDevicesJSONInfo(const std::vector<cl::Device>& devices)
{
    logger()->trace("Getting devices info...");
    if (devices.size() == 0)
    {
        return json::array({});
    }

    json jsonDevices;
    for (auto& device : devices)
    {
        const auto description = GetDeviceDescription(device);
        logger()->debug("Device {}", description);
        auto info = GetDeviceJSONInfo(device);
        info["DEVICE_ID"] = CalculateDeviceID(device);
        jsonDevices.push_back(info);
    }
    return jsonDevices;
}

json GetPlatformJSONInfo(const cl::Platform& platform)
{
    logger()->trace("Getting platform info...");
    json info;
    info["PLATFORM_ID"] = CalculatePlatformID(platform);
    for (auto& property : platformProperties)
    {
        logger()->trace("Getting platform property '{}' ...", property.name);
        try
        {
            std::string value;
            platform.getInfo(property.field, &value);
            info[property.name] = value;
        }
        catch (const cl::Error& err)
        {
            logger()->error("Failed to get information for the platform, {}", err.what());
        }
    }
    auto extensions = platform.getInfo<CL_PLATFORM_EXTENSIONS>();
    info["CL_PLATFORM_EXTENSIONS"] = GetExtensions(extensions);
    try
    {
        std::vector<cl::Device> devices;
        platform.getDevices(CL_DEVICE_TYPE_ALL, &devices);
        logger()->debug("Found devices: {}", devices.size());
        info["DEVICES"] = GetDevicesJSONInfo(devices);
    }
    catch (const cl::Error& err)
    {
        logger()->error("Failed to get platform's devices, {}", err.what());
    }

    return info;
}

// --- CLInfo ---

class CLInfo final : public ICLInfo
{
public:
    nlohmann::json json()
    {
        std::vector<nlohmann::json> jsonPlatforms;
        const auto platforms = GetPlatforms();
        logger()->debug("Found platforms: {}", platforms.size());
        for (const auto& platform : platforms)
        {
            const auto description = GetPlatformDescription(platform);
            logger()->debug("Platform {}", description);
            jsonPlatforms.emplace_back(GetPlatformJSONInfo(platform));
        }
        return nlohmann::json {{"PLATFORMS", jsonPlatforms}};
    }


    std::vector<ocls::Device> GetDevices()
    {
        std::vector<ocls::Device> devices;
        const auto platforms = GetPlatforms();
        for (const auto& platform : platforms)
        {
            const auto description = GetPlatformDescription(platform);
            logger()->trace("Platform {}", description);
            logger()->trace("Searching for platform's devices...");

            try
            {
                std::vector<cl::Device> platformDevices;
                platform.getDevices(CL_DEVICE_TYPE_ALL, &platformDevices);

                if (logger()->level() <= spdlog::level::trace)
                {
                    std::stringstream traceLog;
                    traceLog << "Found devices: " << platformDevices.size() << "\n";
                    for (const auto& device : platformDevices)
                    {
                        traceLog << "Device " << GetDeviceDescription(device) << "\n";
                    }
                    logger()->trace(traceLog.str());
                }

                auto deviceToOclsDevice = [](const cl::Device& device) {
                    return ocls::Device(
                        device,
                        CalculateDeviceID(device),
                        GetDeviceDescription(device),
                        GetDevicePowerIndex(device),
                        GetCLStandard(device),
                        GetDeviceCapabilities(device));
                };

                std::transform(
                    platformDevices.begin(), platformDevices.end(), std::back_inserter(devices), deviceToOclsDevice);
            }
            catch (const cl::Error& err)
            {
                logger()->error("Failed to find the platform's devices, {}", err.what());
            }
        }
        return devices;
    }
};

} // namespace

namespace ocls {

std::string SelectCXXStandard(uint32_t numericVersion)
{
    // The versions are 1.0 and 2021. The specifications don't tell how 2021 is encoded, as it
    // doesn't fit the major number of a cl_version: take 202100, or anything newer than 1.0.
    constexpr uint32_t version10 = 1u << 22;
    // the patch number doesn't make a newer language
    const bool isNewer = (numericVersion >> 12) > (version10 >> 12);
    return isNewer || numericVersion == 202100 ? "CLC++2021" : "CLC++";
}

std::string SelectCLStandard(const std::string &openclCVersion, const std::vector<uint32_t> &allVersions)
{
    // As cl_version values, without the patch version
    const auto makeVersion = [](uint32_t major, uint32_t minor) { return (major << 22) | (minor << 12); };

    uint32_t version = 0;
    std::smatch match;
    if (std::regex_search(openclCVersion, match, std::regex(R"(OpenCL\s+C\s+(\d+)\.(\d+))")))
    {
        version = makeVersion(std::stoi(match[1]), std::stoi(match[2]));
    }

    // CL_DEVICE_OPENCL_C_VERSION may stay at 1.2 on a 3.x device, the list has them all
    for (const auto value : allVersions)
    {
        version = std::max(version, value);
    }

    if (version == 0)
    {
        return "CL";
    }
    // TODO: pass CL3.1 once the bundled libclang accepts it, 20.1 does not
    if (version >= makeVersion(3, 0))
    {
        return "CL3.0";
    }
    // There is no CL2.1 or CL2.2 in clang
    if (version >= makeVersion(2, 0))
    {
        return "CL2.0";
    }
    return "CL" + std::to_string(version >> 22) + "." + std::to_string((version >> 12) & 0x3ff);
}

std::shared_ptr<ICLInfo> CreateCLInfo()
{
    return std::shared_ptr<ICLInfo>(new CLInfo());
}

} // namespace ocls
