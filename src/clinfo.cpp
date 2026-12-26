//
//  clinfo.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 5.2.2023.
//

#include "clinfo.hpp"
#include "clinfo_properties.hpp"
#include "log.hpp"
#include "utils.hpp"

#include <sstream>
#include <regex>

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
        json info = ocls::GetDeviceProperties(device());
        info["DEVICE_ID"] = CalculateDeviceID(device);
        jsonDevices.push_back(info);
    }
    return jsonDevices;
}

json GetPlatformJSONInfo(const cl::Platform& platform)
{
    logger()->trace("Getting platform info...");
    json info = ocls::GetPlatformProperties(platform());
    info["PLATFORM_ID"] = CalculatePlatformID(platform);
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
