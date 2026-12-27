//
//  logs.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 20/08/23.
//

#pragma once

#include <string>
#include <spdlog/spdlog.h>

namespace ocls {

struct LogName
{
    static std::string main;
    static std::string hdiscovery;
    static std::string clinfo;
    static std::string translation;
    static std::string diagnostics;
    static std::string completion;
    static std::string definition;
    static std::string typeDefinition;
    static std::string hover;
    static std::string declaration;
    static std::string formatting;
    static std::string jrpc;
    static std::string lsp;
};

extern void ConfigureFileLogging(const std::string& filename, spdlog::level::level_enum level);
extern void ConfigureNullLogging();

} // namespace ocls
