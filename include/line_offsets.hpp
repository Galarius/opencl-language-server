//
//  line_offsets.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 25/12/26.
//

#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace ocls {

// Offsets of the first byte of every line. LSP treats "\n", "\r\n" and "\r" as line breaks,
// and so does the line table of Clang.
std::vector<size_t> GetLineOffsets(const std::string &content);

} // namespace ocls
