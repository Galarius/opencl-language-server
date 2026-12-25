//
//  line_offsets.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 25/12/26.
//

#include "line_offsets.hpp"

#include <clang/Basic/SourceManager.h>

namespace ocls {

std::vector<size_t> GetLineOffsets(const std::string &content)
{
    llvm::BumpPtrAllocator allocator;
    const auto lines = clang::SrcMgr::LineOffsetMapping::get(llvm::MemoryBufferRef(content, ""), allocator);
    return {lines.begin(), lines.end()};
}

} // namespace ocls
