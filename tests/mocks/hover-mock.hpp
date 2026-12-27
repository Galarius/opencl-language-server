//
//  hover-mock.hpp
//  opencl-language-server-tests
//
//  Created by Ilia Shoshin on 12/27/26.
//

#pragma once

#include "hover.hpp"

#include <gmock/gmock.h>

class HoverMock : public ocls::IHover
{
public:
    MOCK_METHOD(
        std::optional<ocls::Hover>, GetHover, (const std::string &, const ocls::utils::Position &), (override));
};
