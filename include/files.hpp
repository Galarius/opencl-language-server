//
//  files.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 25/12/26.
//

#pragma once

#include <string>
#include <string_view>

namespace ocls {

/**
 * Replaces the content of the file atomically, or creates the file.
 * A failed write leaves the file as it was.
 *
 * \throws std::runtime_error
 */
void WriteFileAtomically(const std::string &path, std::string_view content);

} // namespace ocls
