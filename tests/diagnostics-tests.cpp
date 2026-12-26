//
//  diagnostics-tests.cpp
//  opencl-language-server-tests
//
//  Created by Ilia Shoshin on 14/8/23.
//

#include "diagnostics.hpp"
#include "clinfo-mock.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <vector>


using namespace ocls;
using namespace testing;

namespace {

const uint32_t deviceID1 = 12345678;
const uint32_t deviceID2 = 23456789;

std::vector<Device> GetTestDevices()
{
    return {Device(deviceID1, "Test Device 1", 10, "CL2.0"), Device(deviceID2, "Test Device 2", 20, "CL3.0")};
}

class DiagnosticsTest : public ::testing::Test
{
protected:
    std::shared_ptr<CLInfoMock> mockCLInfo;

    void SetUp() override
    {
        mockCLInfo = std::make_shared<CLInfoMock>();
    }
};

} // namespace

TEST_F(DiagnosticsTest, SelectDeviceBasedOnPowerIndexDuringTheCreation)
{
    EXPECT_CALL(*mockCLInfo, GetDevices()).WillOnce(Return(GetTestDevices()));

    auto diagnostics = CreateDiagnostics(mockCLInfo);

    ASSERT_TRUE(diagnostics->GetDevice().has_value());
    EXPECT_EQ(diagnostics->GetDevice().value().GetID(), deviceID2);
}

TEST_F(DiagnosticsTest, SelectDeviceBasedOnPowerIndex)
{
    EXPECT_CALL(*mockCLInfo, GetDevices()).Times(2).WillRepeatedly(Return(GetTestDevices()));

    auto diagnostics = CreateDiagnostics(mockCLInfo);
    diagnostics->SetOpenCLDevice(0);

    ASSERT_TRUE(diagnostics->GetDevice().has_value());
    EXPECT_EQ(diagnostics->GetDevice().value().GetID(), deviceID2);
}

TEST_F(DiagnosticsTest, SelectDeviceBasedOnExistingIndex)
{
    EXPECT_CALL(*mockCLInfo, GetDevices()).Times(2).WillRepeatedly(Return(GetTestDevices()));

    auto diagnostics = CreateDiagnostics(mockCLInfo);
    diagnostics->SetOpenCLDevice(12345678);

    ASSERT_TRUE(diagnostics->GetDevice().has_value());
    EXPECT_EQ(diagnostics->GetDevice().value().GetID(), deviceID1);
}

TEST_F(DiagnosticsTest, SelectDeviceBasedOnNonExistingIndex)
{
    EXPECT_CALL(*mockCLInfo, GetDevices()).Times(2).WillRepeatedly(Return(GetTestDevices()));

    auto diagnostics = CreateDiagnostics(mockCLInfo);
    diagnostics->SetOpenCLDevice(10000000);

    ASSERT_TRUE(diagnostics->GetDevice().has_value());
    EXPECT_EQ(diagnostics->GetDevice().value().GetID(), deviceID2);
}

TEST(BuildOptionsTest, FindCLStandard)
{
    EXPECT_EQ(FindCLStandard(""), "");
    EXPECT_EQ(FindCLStandard("-I /tmp -cl-std=CL2.0 -w"), "CL2.0");
    EXPECT_EQ(FindCLStandard("-cl-std=CL1.2 -cl-std=CL3.0"), "CL3.0");
}

TEST(BuildOptionsTest, ComposeBuildOptions_addsTheDeviceStandard_unlessOneIsSet)
{
    const ocls::Device device(1, "Some Device", 1, "CL3.0");

    EXPECT_EQ(ComposeBuildOptions("", device), "-cl-std=CL3.0");
    EXPECT_EQ(ComposeBuildOptions("-w", device), "-w -cl-std=CL3.0");
    EXPECT_EQ(ComposeBuildOptions("-w -cl-std=CLC++", device), "-w -cl-std=CLC++");
}

TEST(DescribeFailedBuildTest, GivesALogWithoutALocationAsAnError)
{
    const std::string log = "error: definition of macro 'fma' conflicts\r\n\n";
    const Source source {"kernel.cl", ""};
    auto parser = CreateDiagnosticsParser();

    const auto described = DescribeFailedBuild(log, "-Dfma=1", parser->ParseDiagnostics(log, source, 10));

    const auto diagnostics = parser->ParseDiagnostics(described, source, 10);
    ASSERT_EQ(diagnostics.size(), 1);
    EXPECT_EQ(diagnostics[0]["severity"], 1);
    EXPECT_EQ(
        diagnostics[0]["message"],
        "the device failed to build the program: error: definition of macro 'fma' conflicts");
}

TEST(DescribeFailedBuildTest, AddsAnErrorToALogOfWarningsOnly)
{
    const std::string log = "kernel.cl:3:4: warning: unused variable\n";
    const Source source {"kernel.cl", ""};
    auto parser = CreateDiagnosticsParser();

    const auto described = DescribeFailedBuild(log, "-bad", parser->ParseDiagnostics(log, source, 10));

    const auto diagnostics = parser->ParseDiagnostics(described, source, 10);
    ASSERT_EQ(diagnostics.size(), 2);
    EXPECT_EQ(diagnostics[0]["message"], "the device failed to build the program with the options: -bad");
    EXPECT_EQ(diagnostics[1]["message"], "unused variable");
}

TEST(DescribeFailedBuildTest, KeepsALogThatHasAnError)
{
    const std::string log = "kernel.cl:1:1: error: expected identifier\n";
    const auto parsed = CreateDiagnosticsParser()->ParseDiagnostics(log, {"kernel.cl", ""}, 10);

    EXPECT_EQ(DescribeFailedBuild(log, "", parsed), log);
}

TEST(BuildOptionsTest, ComposeBuildOptions_setsTheStandardOfACXXFile)
{
    const ocls::Device device(
        1, "Some Device", 1, "CL3.0", ocls::DeviceCapabilities {{}, {}, 64, "CLC++2021"});

    EXPECT_EQ(ComposeBuildOptions("", device, true), "-cl-std=CLC++2021");
    EXPECT_EQ(ComposeBuildOptions("-cl-std=CL2.0 -w", device, true), "-w -cl-std=CLC++2021");
    EXPECT_EQ(ComposeBuildOptions("-w -cl-std=CLC++", device, true), "-w -cl-std=CLC++");
}

TEST_F(DiagnosticsTest, GetDiagnostics_tellsThatTheDeviceCannotBuildCXX)
{
    const ocls::Device device(1, "Some Device", 1, "CL1.2", ocls::DeviceCapabilities {});
    EXPECT_CALL(*mockCLInfo, GetDevices()).WillOnce(Return(std::vector<ocls::Device> {device}));
    auto diagnostics = CreateDiagnostics(mockCLInfo);

    const auto result = diagnostics->GetDiagnostics({"kernel.clcpp", "template <class T> T f();"});

    ASSERT_EQ(result.size(), 1);
    EXPECT_EQ(result[0]["range"]["start"]["line"], 0);
    EXPECT_THAT(result[0]["message"].get<std::string>(), ::testing::HasSubstr("cl_ext_cxx_for_opencl"));
}
