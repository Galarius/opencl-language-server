//
//  translation.hpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 7/04/26.
//

#pragma once

#include "capabilities.hpp"
#include <clang-c/Index.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ocls {

/**
 The command-line arguments that would be passed to the \c clang executable if it were
 being invoked out-of-process, for each language. The following options are ignored:
 '-c', '-emit-ast', '-fsyntax-only' (which is the default), and '-o \<output file>'.
 */
struct TranslationOptions
{
    std::vector<std::string> c;   // OpenCL C files
    std::vector<std::string> cxx; // C++ for OpenCL files
};

/**
 Owns the lifecycle of libclang translation units and their backing file
 content, plus the shared header cache and translation options.
 */
struct ITranslationUnitStore
{
    virtual ~ITranslationUnitStore() = default;

    virtual void OnFileOpen(const std::string &filePath, const std::string &content) = 0;
    virtual void OnFileChange(const std::string &filePath, const std::string &content) = 0;
    virtual void OnFileClose(const std::string &filePath) = 0;

    /**
     * Sets the options that files are parsed with, by their language.
     * Open files are parsed anew if the options change.
     *
     * \see BuildTranslationOptions
     */
    virtual void SetTranslationOptions(const TranslationOptions &options) = 0;

    /**
     * Saves embedded OpenCL headers to disk
     */
    virtual void SaveHeaders() = 0;

    /**
     * Returns the cached translation unit for \c filePath, or \c nullptr
     * if the file hasn't been opened / parsing failed.
     */
    virtual CXTranslationUnit GetTranslationUnit(const std::string &filePath) const = 0;

    /**
     * Returns a pointer to the cached in-memory content for \c filePath,
     * or \c nullptr if not tracked. The pointer is valid until the next
     * \c OnFileChange / \c OnFileClose call for the same file.
     */
    virtual const std::string *GetContent(const std::string &filePath) const = 0;
};

std::shared_ptr<ITranslationUnitStore> CreateTranslationUnitStore();

// The \c -cl-std values that libclang accepts
const std::vector<std::string> &GetSupportedCLStandards();

/**
 Options to parse files the way diagnostics build them for \c target.

 \c requestedStandard is \c -cl-std from the build options. A standard that libclang
 doesn't accept is ignored, as nothing could be parsed with it.

 \see SelectFileCLStandard
 */
TranslationOptions BuildTranslationOptions(const LanguageTarget &target, const std::string &requestedStandard);

/**
 Options for parsing a kernel. With \c capabilities, only the device's extensions
 and features are enabled. Without them, everything is.
 */
std::vector<std::string> BuildDefaultTranslationOptions(
    const std::string &clStandard, 
    const std::optional<DeviceCapabilities> &capabilities = std::nullopt);

std::string GetClangVersion();

} // namespace ocls
