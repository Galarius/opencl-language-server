//
//  formatting-mock.hpp
//  opencl-language-server-tests
//
//  Created by Ilia Shoshin on 25/12/26.
//

#pragma once

#include "formatting.hpp"

#include <gmock/gmock.h>

class FormatterMock : public ocls::IFormatter
{
public:
    MOCK_METHOD(void, SetStyle, (const std::string &, const std::string &), (override));

    MOCK_METHOD(
        nlohmann::json,
        Format,
        (const std::string &, const std::optional<ocls::utils::Range> &),
        (override));

    MOCK_METHOD(
        std::optional<std::string>,
        FormatText,
        (const std::string &, const std::optional<ocls::utils::Range> &),
        (override));
};
