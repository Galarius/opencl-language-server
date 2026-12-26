//
//  clinfo.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 5.2.2023.
//

#pragma once

#include "device.hpp"

#include <cstdint>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace ocls {

struct ICLInfo
{
    virtual ~ICLInfo() = default;

    virtual nlohmann::json json() = 0;

    virtual std::vector<Device> GetDevices() = 0;
};

/**
 The \c -cl-std value for a device, limited to the versions libclang accepts.

 \param openclCVersion CL_DEVICE_OPENCL_C_VERSION, e.g. "OpenCL C 1.2 "
 \param allVersions CL_DEVICE_OPENCL_C_ALL_VERSIONS as \c cl_version values, empty before OpenCL 3.0
 */
std::string SelectCLStandard(
    const std::string &openclCVersion, 
    const std::vector<uint32_t> &allVersions);

/**
 The \c -cl-std value for C++ for OpenCL on a device with \c cl_ext_cxx_for_opencl.

 \param numericVersion CL_DEVICE_CXX_FOR_OPENCL_NUMERIC_VERSION_EXT
 */
std::string SelectCXXStandard(uint32_t numericVersion);

std::shared_ptr<ICLInfo> CreateCLInfo();

} // namespace ocls
