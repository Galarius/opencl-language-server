//
//  declaration.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 7/04/26.
//

#pragma once

#include "location.hpp"
#include "translation.hpp"

#include <memory>
#include <string>
#include <vector>

namespace ocls {

/**
 Provides `textDocument/declaration` results: given a symbol position,
 resolves to its declaration (e.g. a function prototype in a header, or
 a macro's `#define`), as distinct from `textDocument/definition` which
 resolves to the body/value.
 */
struct IDeclaration
{
    virtual ~IDeclaration() = default;

    /**
     \note \c position is an LSP position: 0-based, \c character counted in UTF-16 code units
     */
    virtual std::vector<Location> GetDeclarations(const std::string &filePath, const utils::Position &position) = 0;
};

std::shared_ptr<IDeclaration> CreateDeclaration(std::shared_ptr<ITranslationUnitStore> store);

} // namespace ocls
