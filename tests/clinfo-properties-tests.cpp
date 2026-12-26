//
//  clinfo-properties-tests.cpp
//  opencl-language-server-tests
//

#define CL_TARGET_OPENCL_VERSION 300

#include "clinfo_properties.hpp"

#include <CL/cl.h>
#include <cstring>
#include <gtest/gtest.h>
#include <string>

using namespace ocls;
using nlohmann::json;

namespace {

// The bytes that a query for these values returns
template <typename T>
std::vector<unsigned char> Bytes(const std::vector<T>& values)
{
    std::vector<unsigned char> bytes(values.size() * sizeof(T));
    if (!bytes.empty())
    {
        std::memcpy(bytes.data(), values.data(), bytes.size());
    }
    return bytes;
}

std::vector<unsigned char> Bytes(const std::string& value)
{
    return std::vector<unsigned char>(value.c_str(), value.c_str() + value.size() + 1);
}

template <typename T>
json Decode(PropertyType type, const std::vector<T>& values)
{
    return DecodeProperty(type, Bytes(values)).value_or("not decoded");
}

json Decode(PropertyType type, const std::string& value)
{
    return DecodeProperty(type, Bytes(value)).value_or("not decoded");
}

using Partition = std::vector<cl_device_partition_property>;

} // namespace

TEST(DecodePropertyTest, NamesTheExecutionCapabilities)
{
    const std::vector<cl_bitfield> value {CL_EXEC_KERNEL | CL_EXEC_NATIVE_KERNEL};

    EXPECT_EQ(
        Decode(PropertyType::DeviceExecCapabilities, value),
        json({"CL_EXEC_KERNEL", "CL_EXEC_NATIVE_KERNEL"}));
}

TEST(DecodePropertyTest, NamesTheQueueProperties)
{
    const std::vector<cl_bitfield> value {CL_QUEUE_PROFILING_ENABLE};

    EXPECT_EQ(Decode(PropertyType::CommandQueueProperties, value), json({"CL_QUEUE_PROFILING_ENABLE"}));
}

TEST(DecodePropertyTest, NamesTheLocalMemoryType)
{
    const auto type = PropertyType::DeviceLocalMemType;

    EXPECT_EQ(Decode(type, std::vector<cl_uint> {CL_LOCAL}), "CL_LOCAL");
    EXPECT_EQ(Decode(type, std::vector<cl_uint> {CL_GLOBAL}), "CL_GLOBAL");
    EXPECT_EQ(Decode(type, std::vector<cl_uint> {CL_NONE}), "CL_NONE");
}

TEST(DecodePropertyTest, NamesAllFloatingPointFlagsAndDeviceTypes)
{
    const std::vector<cl_bitfield> config {CL_FP_SOFT_FLOAT | CL_FP_CORRECTLY_ROUNDED_DIVIDE_SQRT};

    EXPECT_EQ(
        Decode(PropertyType::DeviceFPConfig, config),
        json({"CL_FP_SOFT_FLOAT", "CL_FP_CORRECTLY_ROUNDED_DIVIDE_SQRT"}));
    EXPECT_EQ(
        Decode(PropertyType::DeviceType, std::vector<cl_bitfield> {CL_DEVICE_TYPE_CUSTOM}),
        json({"CL_DEVICE_TYPE_CUSTOM"}));
}

TEST(DecodePropertyTest, ListsTheSupportedPartitionTypes)
{
    const Partition value {
        CL_DEVICE_PARTITION_EQUALLY, CL_DEVICE_PARTITION_BY_COUNTS, CL_DEVICE_PARTITION_BY_AFFINITY_DOMAIN};

    EXPECT_EQ(
        Decode(PropertyType::DevicePartitionProperties, value),
        json({"CL_DEVICE_PARTITION_EQUALLY", "CL_DEVICE_PARTITION_BY_COUNTS",
              "CL_DEVICE_PARTITION_BY_AFFINITY_DOMAIN"}));
    EXPECT_EQ(Decode(PropertyType::DevicePartitionProperties, Partition {0}), json::array());
}

TEST(DecodePropertyTest, GivesThePartitionTypeWithItsArguments)
{
    const auto type = PropertyType::DevicePartitionType;

    EXPECT_EQ(
        Decode(type, Partition {CL_DEVICE_PARTITION_EQUALLY, 4, 0}),
        json({"CL_DEVICE_PARTITION_EQUALLY", "4"}));
    EXPECT_EQ(
        Decode(type, Partition {CL_DEVICE_PARTITION_BY_COUNTS, 3, 1, CL_DEVICE_PARTITION_BY_COUNTS_LIST_END, 0}),
        json({"CL_DEVICE_PARTITION_BY_COUNTS", "3", "1"}));
    EXPECT_EQ(
        Decode(type, Partition {CL_DEVICE_PARTITION_BY_AFFINITY_DOMAIN, CL_DEVICE_AFFINITY_DOMAIN_NUMA, 0}),
        json({"CL_DEVICE_PARTITION_BY_AFFINITY_DOMAIN", "CL_DEVICE_AFFINITY_DOMAIN_NUMA"}));
    EXPECT_EQ(Decode(type, Partition {}), json::array());
}

TEST(DecodePropertyTest, GivesEmptyListsAsSuch)
{
    EXPECT_EQ(Decode(PropertyType::DeviceAffinityDomain, std::vector<cl_bitfield> {0}), json::array());
    EXPECT_EQ(Decode(PropertyType::BuiltInKernels, ""), json::array());
    EXPECT_EQ(Decode(PropertyType::Extensions, ""), json::array());
}

TEST(DecodePropertyTest, SkipsTheBlanksBetweenExtensions)
{
    EXPECT_EQ(Decode(PropertyType::Extensions, " cl_a  cl_b "), json({"cl_a", "cl_b"}));
}

TEST(DecodePropertyTest, RejectsAValueOfTheWrongSize)
{
    EXPECT_FALSE(DecodeProperty(PropertyType::UnsignedLong, Bytes(std::vector<cl_uint> {1})));
    EXPECT_FALSE(DecodeProperty(PropertyType::VectorOfSizes, Bytes(std::vector<char> {1})));
}

TEST(DecodePropertyTest, FormatsVersions)
{
    const std::vector<cl_version> version {CL_MAKE_VERSION(3, 0, 12)};
    const std::vector<cl_name_version> names {
        {CL_MAKE_VERSION(1, 2, 0), "OpenCL C"}, {CL_MAKE_VERSION(3, 0, 0), "__opencl_c_images"}};

    EXPECT_EQ(Decode(PropertyType::Version, version), "3.0.12");
    EXPECT_EQ(Decode(PropertyType::NameVersions, names), json({"OpenCL C 1.2.0", "__opencl_c_images 3.0.0"}));
    EXPECT_EQ(Decode(PropertyType::NameVersions, std::vector<cl_name_version> {}), json::array());
}

TEST(DecodePropertyTest, NamesTheCapabilities)
{
    const std::vector<cl_bitfield> svm {CL_DEVICE_SVM_COARSE_GRAIN_BUFFER | CL_DEVICE_SVM_ATOMICS};
    const std::vector<cl_bitfield> atomics {CL_DEVICE_ATOMIC_ORDER_RELAXED | CL_DEVICE_ATOMIC_SCOPE_DEVICE};
    const std::vector<cl_bitfield> enqueue {CL_DEVICE_QUEUE_SUPPORTED};

    EXPECT_EQ(
        Decode(PropertyType::DeviceSVMCapabilities, svm),
        json({"CL_DEVICE_SVM_COARSE_GRAIN_BUFFER", "CL_DEVICE_SVM_ATOMICS"}));
    EXPECT_EQ(
        Decode(PropertyType::DeviceAtomicCapabilities, atomics),
        json({"CL_DEVICE_ATOMIC_ORDER_RELAXED", "CL_DEVICE_ATOMIC_SCOPE_DEVICE"}));
    EXPECT_EQ(Decode(PropertyType::DeviceEnqueueCapabilities, enqueue), json({"CL_DEVICE_QUEUE_SUPPORTED"}));
}

TEST(ParseOpenCLVersionTest, ReadsDeviceAndPlatformVersions)
{
    EXPECT_EQ(ParseOpenCLVersion("OpenCL 1.2 "), CL_MAKE_VERSION(1, 2, 0));
    EXPECT_EQ(ParseOpenCLVersion("OpenCL 3.0 vendor 21.10"), CL_MAKE_VERSION(3, 0, 0));
    EXPECT_EQ(ParseOpenCLVersion(""), CL_MAKE_VERSION(1, 0, 0));
}

