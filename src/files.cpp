//
//  files.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 25/12/26.
//

#include "files.hpp"

#include <llvm/Support/Error.h>
#include <llvm/Support/raw_ostream.h>

#include <stdexcept>

namespace ocls {

void WriteFileAtomically(const std::string &path, std::string_view content)
{
    auto error = llvm::writeToOutput(path, [content](llvm::raw_ostream &stream) -> llvm::Error {
        stream << llvm::StringRef(content.data(), content.size());
        stream.flush();
        // Report a failed write here, otherwise the stream aborts the process when it is closed
        auto &file = static_cast<llvm::raw_fd_ostream &>(stream);
        if (const auto code = file.error())
        {
            file.clear_error();
            return llvm::errorCodeToError(code);
        }
        return llvm::Error::success();
    });

    if (error)
    {
        throw std::runtime_error("Failed to write '" + path + "': " + llvm::toString(std::move(error)));
    }
}

} // namespace ocls
