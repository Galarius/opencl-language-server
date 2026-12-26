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
