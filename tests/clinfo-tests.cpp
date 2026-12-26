//
//  clinfo-tests.cpp
//  opencl-language-server-tests
//

#include "clinfo.hpp"

#include <gtest/gtest.h>

using namespace ocls;

TEST(CLInfoTest, SelectCLStandard)
{
    const uint32_t cl12 = (1u << 22) | (2u << 12);
    const uint32_t cl30 = 3u << 22;
    const uint32_t cl31 = (3u << 22) | (1u << 12);

    EXPECT_EQ(SelectCLStandard("OpenCL C 1.2 ", {}), "CL1.2");
    EXPECT_EQ(SelectCLStandard("OpenCL C 2.2 vendor", {}), "CL2.0");
    EXPECT_EQ(SelectCLStandard("OpenCL C 1.2 ", {cl12, cl30}), "CL3.0");
    EXPECT_EQ(SelectCLStandard("OpenCL C 3.1 ", {cl31}), "CL3.0");
    EXPECT_EQ(SelectCLStandard("", {}), "CL");
}

TEST(SelectCXXStandardTest, TakesAnythingNewerThan10For2021)
{
    EXPECT_EQ(SelectCXXStandard(0), "CLC++");
    EXPECT_EQ(SelectCXXStandard(1u << 22), "CLC++");
    EXPECT_EQ(SelectCXXStandard((1u << 22) + 1), "CLC++");                // 1.0.1
    EXPECT_EQ(SelectCXXStandard((1u << 22) | (1u << 12)), "CLC++2021");   // 1.1
    EXPECT_EQ(SelectCXXStandard(2u << 22), "CLC++2021");                  // 2.0
    EXPECT_EQ(SelectCXXStandard(202100), "CLC++2021");
}

TEST(DeviceTest, GetLanguageTarget)
{
    const Device device(1, "Some Device", 1, "CL1.2");
    const Device deviceCXX(1, "Some Device", 1, "CL3.0", DeviceCapabilities {{}, {}, 64, "CLC++2021"});

    EXPECT_EQ(device.GetLanguageTarget().cStandard, "CL1.2");
    // parsed as C++ even if the device can't build it
    EXPECT_EQ(device.GetLanguageTarget().cxxStandard, "CLC++");
    EXPECT_EQ(deviceCXX.GetLanguageTarget().cxxStandard, "CLC++2021");
    EXPECT_EQ(GetLanguageTarget(std::nullopt).cStandard, "CL3.0");
    EXPECT_EQ(GetLanguageTarget(std::nullopt).cxxStandard, "CLC++2021");
}
