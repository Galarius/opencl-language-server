//
//  translation.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 7/04/26.
//

#include "translation.hpp"
#include "files.hpp"
#include "log.hpp"
#include "utils.hpp"
#include "version.hpp"

#include <clang-c/Index.h>
#include <llvm/ADT/SmallString.h>
#include <llvm/Support/Path.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>
#include <unordered_map>
#include <vector>

// Generated
#include "embedded_headers.h"

namespace fs = std::filesystem;

namespace {

constexpr int excludeDeclsFromPCH = 0;
constexpr int displayDiagnostics = 0;

auto logger()
{
    return spdlog::get(ocls::LogName::translation);
}

std::unordered_map<CXErrorCode, std::string> translationErrorSpellingMap = {
    {CXError_Failure, "Failure"},
    {CXError_Crashed, "Crashed"},
    {CXError_InvalidArguments, "InvalidArguments"},
    {CXError_ASTReadError, "ASTReadError"},
    {CXError_Success, "Success"}};

struct TranslationUnitEntry
{
    CXTranslationUnit tu;
    CXIndex index;
};

// A directory that other users can't write to
std::optional<fs::path> GetUserCacheDir()
{
    llvm::SmallString<256> path;
    if (!llvm::sys::path::cache_directory(path))
    {
        return std::nullopt;
    }
    // LLVM returns UTF-8, which is not what a narrow string means to \\c fs::path on Windows
    auto cacheDir = fs::u8path(path.str().str());
    // An empty or relative XDG_CACHE_HOME would put the files under the working directory
    if (!cacheDir.is_absolute())
    {
        return std::nullopt;
    }
    return cacheDir;
}

} // namespace

namespace ocls {

class TranslationUnitStore final : public ITranslationUnitStore
{
public:
    ~TranslationUnitStore() override
    {
        DestroyTranslationUnits();
    }

    void OnFileOpen(const std::string &filePath, const std::string &content) override;
    void OnFileChange(const std::string &filePath, const std::string &content) override;
    void OnFileClose(const std::string &filePath) override;
    void SetTranslationOptions(const TranslationOptions &options) override;

    void SaveHeaders() override;

    CXTranslationUnit GetTranslationUnit(const std::string &filePath) const override;
    const std::string *GetContent(const std::string &filePath) const override;

private:
    void DestroyTranslationUnits() noexcept;

    // Creates the translation unit of an open file
    void Parse(const std::string &filePath, const std::string &content);


    // The options completed with the includes of the saved headers
    std::vector<std::string> AddHeaderOptions(std::vector<std::string> options) const;

    std::vector<CXUnsavedFile> BuildUnsavedPool(const std::string &filePath, const std::string &content);

private:
    std::optional<fs::path> m_headersDir;
    // Headers that are available in \c m_headersDir
    std::vector<std::string> m_headers;
    // For OpenCL C and C++ for OpenCL files
    std::vector<std::string> m_args;
    std::vector<std::string> m_cxxArgs;
    std::unordered_map<std::string, std::string> m_fileContents;
    std::unordered_map<std::string, TranslationUnitEntry> m_translationUnits;
};

void TranslationUnitStore::DestroyTranslationUnits() noexcept
{
    try
    {
        logger()->trace("TranslationUnitStore::DestroyTranslationUnits");
        for (auto &[_, entry] : m_translationUnits)
        {
            clang_disposeTranslationUnit(entry.tu);
            clang_disposeIndex(entry.index);
        }
        m_translationUnits.clear();
    }
    catch (...)
    {}
}

// The headers are shared by every process of the same version and are kept after exit,
// as other processes and editors may be using them
void TranslationUnitStore::SaveHeaders()
{
    const auto cacheDir = GetUserCacheDir();
    if (!cacheDir)
    {
        logger()->error("Unable to find the cache directory of the user");
        return;
    }

    const auto root = *cacheDir / "opencl-language-server";
    const auto headersDir = root / version / "headers";
    std::error_code error;
    fs::create_directories(headersDir, error);
    if (error)
    {
        logger()->error("Unable to create the headers directory '{}': {}", headersDir.u8string(), error.message());
        return;
    }

    logger()->debug("Using cache dir: {}", root.u8string());
    m_headers.clear();
    for (const auto &[filename, contents] : resources::get_headers())
    {
        const auto path = headersDir / filename;
        const std::string_view expected(contents.data(), contents.size());
        // A missing, truncated or modified header is written anew. Only a regular file
        // of the expected size is worth reading.
        const bool isUpToDate = fs::is_regular_file(fs::symlink_status(path, error)) &&
                                fs::file_size(path, error) == expected.size() &&
                                utils::ReadFileContent(path) == expected;
        if (!isUpToDate)
        {
            try
            {
                WriteFileAtomically(path.u8string(), expected);
            }
            catch (const std::exception &err)
            {
                logger()->error(err.what());
                continue;
            }
        }
        m_headers.push_back(filename);
    }

    m_headersDir = headersDir;
}

std::vector<CXUnsavedFile> TranslationUnitStore::BuildUnsavedPool(
    const std::string &filePath, const std::string &content)
{
    std::vector<CXUnsavedFile> unsavedPool;
    unsavedPool.resize(1);
    unsavedPool[0].Filename = filePath.c_str();
    unsavedPool[0].Contents = content.data();
    unsavedPool[0].Length = static_cast<unsigned long>(content.size());
    return unsavedPool;
}

void TranslationUnitStore::OnFileOpen(const std::string &filePath, const std::string &content)
{
    logger()->trace("TranslationUnitStore::OnFileOpen - {}", filePath);
    // Stored even if the file isn't on disk, formatting works on the content alone
    m_fileContents[filePath] = content;
    Parse(filePath, content);
}

void TranslationUnitStore::Parse(const std::string &filePath, const std::string &content)
{
    if (!fs::exists(filePath))
    {
        logger()->error("File does not exist: {}", filePath);
        return;
    }

    CXIndex index = clang_createIndex(excludeDeclsFromPCH, displayDiagnostics);

    auto unsavedFiles = BuildUnsavedPool(filePath, content);
    unsigned options = clang_defaultEditingTranslationUnitOptions();
    options |= CXTranslationUnit_IncludeBriefCommentsInCodeCompletion;
    options |= CXTranslationUnit_SkipFunctionBodies;
    options |= CXTranslationUnit_LimitSkipFunctionBodiesToPreamble;
    options |= CXTranslationUnit_DetailedPreprocessingRecord;
    options |= CXTranslationUnit_PrecompiledPreamble;
    options |= CXTranslationUnit_KeepGoing;
    options |= CXTranslationUnit_IgnoreNonErrorsFromIncludedFiles;

    const auto &args = utils::IsCXXKernel(filePath) ? m_cxxArgs : m_args;
    std::vector<const char *> cargs;
    cargs.reserve(args.size());
    for (const auto &arg : args)
    {
        cargs.push_back(arg.c_str());
    }

    CXTranslationUnit tu;
    CXErrorCode code = clang_parseTranslationUnit2(
        index,
        filePath.c_str(),
        cargs.data(),
        static_cast<int>(cargs.size()),
        unsavedFiles.data(),
        static_cast<unsigned int>(unsavedFiles.size()),
        options,
        &tu);

    if (code != CXError_Success)
    {
        std::string error = translationErrorSpellingMap[code];
        logger()->error("Parsing failed with error code: {}", error);
        clang_disposeIndex(index);
        return;
    }

    m_translationUnits[filePath] = {tu, index};
}

void TranslationUnitStore::OnFileChange(const std::string &filePath, const std::string &content)
{
    logger()->trace("TranslationUnitStore::OnFileChange - {}", filePath);
    m_fileContents[filePath] = content;

    auto it = m_translationUnits.find(filePath);
    if (it == m_translationUnits.end())
    {
        logger()->debug("TU does not exist, performing full parse...");
        // No TU yet, do a full parse
        OnFileOpen(filePath, content);
        return;
    }

    auto unsavedFiles = BuildUnsavedPool(filePath, content);
    const unsigned options = clang_defaultReparseOptions(it->second.tu);

    // Reparse is much cheaper than a full parse —
    // reuses the precompiled preamble if it hasn't changed
    int result = clang_reparseTranslationUnit(
        it->second.tu, static_cast<unsigned int>(unsavedFiles.size()), unsavedFiles.data(), options);

    if (result != 0)
    {
        CXErrorCode code = static_cast<CXErrorCode>(result);
        std::string error = translationErrorSpellingMap[code];
        logger()->error("Failed to reparse TU: {}", error);
        clang_disposeTranslationUnit(it->second.tu);
        clang_disposeIndex(it->second.index);
        m_translationUnits.erase(it);
        OnFileOpen(filePath, content);
    }
}

void TranslationUnitStore::OnFileClose(const std::string &filePath)
{
    logger()->trace("TranslationUnitStore::OnFileClose - {}", filePath);
    m_fileContents.erase(filePath);

    auto it = m_translationUnits.find(filePath);
    if (it != m_translationUnits.end())
    {
        clang_disposeTranslationUnit(it->second.tu);
        clang_disposeIndex(it->second.index);
        m_translationUnits.erase(it);
    }
}

std::vector<std::string> TranslationUnitStore::AddHeaderOptions(std::vector<std::string> options) const
{
    if (m_headersDir)
    {
        // libclang expects UTF-8
        options.push_back("-I" + m_headersDir.value().u8string());
        for (const auto &filename : m_headers)
        {
            options.push_back("-include");
            options.push_back(filename);
        }
    }
    return options;
}

void TranslationUnitStore::SetTranslationOptions(const TranslationOptions &options)
{
    auto args = AddHeaderOptions(options.c);
    auto cxxArgs = AddHeaderOptions(options.cxx);
    if (args == m_args && cxxArgs == m_cxxArgs)
    {
        return;
    }
    m_args = std::move(args);
    m_cxxArgs = std::move(cxxArgs);

    logger()->debug("TranslationUnitStore::SetTranslationOptions - {}", utils::FormatVector(m_args));
    logger()->debug("TranslationUnitStore::SetTranslationOptions, C++ - {}", utils::FormatVector(m_cxxArgs));

    // We need to re-parse sources with new options
    DestroyTranslationUnits();
    for (const auto &[filePath, content] : m_fileContents)
    {
        Parse(filePath, content);
    }
}

CXTranslationUnit TranslationUnitStore::GetTranslationUnit(const std::string &filePath) const
{
    auto it = m_translationUnits.find(filePath);
    if (it == m_translationUnits.end())
    {
        return nullptr;
    }
    return it->second.tu;
}

const std::string *TranslationUnitStore::GetContent(const std::string &filePath) const
{
    auto it = m_fileContents.find(filePath);
    if (it == m_fileContents.end())
    {
        return nullptr;
    }
    return &it->second;
}

std::shared_ptr<ITranslationUnitStore> CreateTranslationUnitStore()
{
    return std::make_shared<TranslationUnitStore>();
}

namespace {

// Extension and feature names end up in command-line options
bool IsMacroName(const std::string &name)
{
    return !name.empty() && std::all_of(name.begin(), name.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '_';
    });
}

void AppendDeviceOptions(
    const std::string &clStandard, const DeviceCapabilities &capabilities, std::vector<std::string> &options)
{
    // Features belong to the newest languages. With their macros defined, opencl-c.h declares
    // what older ones reject.
    const auto standard = utils::ToLower(clStandard);
    const bool hasFeatures = standard == "cl3.0" || standard == "clc++2021";

    std::set<std::string> names;
    std::copy_if(
        capabilities.extensions.begin(), capabilities.extensions.end(), std::inserter(names, names.end()), IsMacroName);
    if (hasFeatures)
    {
        std::copy_if(
            capabilities.features.begin(), capabilities.features.end(), std::inserter(names, names.end()), IsMacroName);
    }

    // clang rejects these pairs in OpenCL C 3.0 unless both are set alike
    // Note: the list mirrors FeatureExtensionMap in clang/lib/Basic/OpenCLOptions.cpp (20.1),
    // check it when upgrading libclang
    const std::pair<const char *, const char *> pairs[] = {
        {"cl_khr_fp64", "__opencl_c_fp64"}, {"cl_khr_3d_image_writes", "__opencl_c_3d_image_writes"}};
    if (hasFeatures)
    {
        for (const auto &[extension, feature] : pairs)
        {
            if (names.count(extension) || names.count(feature))
            {
                names.insert(extension);
                names.insert(feature);
            }
        }
        // 3D image writes imply images, which a device that reports the extension has, though
        // it lists no features if asked to use a newer standard than its own
        if (names.count("__opencl_c_3d_image_writes"))
        {
            names.insert("__opencl_c_images");
        }
    }

    // A SPIR target would make opencl-c.h enable everything on its own
    options.push_back(
        capabilities.addressBits == 32 ? "--target=i686-unknown-unknown" : "--target=x86_64-unknown-unknown");

    // The compiler learns some names from -cl-ext, while others exist in the header only
    std::string clExt = "-cl-ext=-all";
    for (const auto &name : names)
    {
        clExt += ",+" + name;
        options.push_back("-D" + name + "=1");
    }
    options.push_back("-Xclang");
    options.push_back(clExt);
}

} // namespace

const std::vector<std::string> &GetSupportedCLStandards()
{
    static const std::vector<std::string> standards {
        "cl", "CL", "cl1.0", "CL1.0", "cl1.1", "CL1.1", "cl1.2", "CL1.2", "cl2.0", "CL2.0",
        "cl3.0", "CL3.0", "clc++", "CLC++", "clc++1.0", "CLC++1.0", "clc++2021", "CLC++2021"};
    return standards;
}

namespace {

// The -cl-std to give libclang for a requested one, empty if it can't take it
std::string ToLibclangStandard(const std::string &requested)
{
    // TODO: pass CL3.1 once the bundled libclang accepts it, 20.1 does not
    if (utils::ToLower(requested) == "cl3.1")
    {
        return "CL3.0";
    }
    const auto &supported = GetSupportedCLStandards();
    if (std::find(supported.begin(), supported.end(), requested) != supported.end())
    {
        return requested;
    }
    if (!requested.empty())
    {
        logger()->warn("Ignoring -cl-std={} for the editor, libclang doesn't accept it", requested);
    }
    return {};
}

} // namespace

TranslationOptions BuildTranslationOptions(const LanguageTarget &target, const std::string &requestedStandard)
{
    const auto requested = ToLibclangStandard(requestedStandard);
    const auto options = [&](bool isCXX) {
        return BuildDefaultTranslationOptions(
            SelectFileCLStandard(isCXX, requested, target), target.capabilities);
    };
    return {options(false), options(true)};
}

std::vector<std::string> BuildDefaultTranslationOptions(
    const std::string &clStandard, const std::optional<DeviceCapabilities> &capabilities)
{
    std::vector<std::string> options;
    options.push_back("-x");
    options.push_back("cl");
    // opencl-c.h declares the image functions even without __opencl_c_images, and the errors
    // that follow must not make libclang give up. The editor doesn't report them.
    options.push_back("-ferror-limit=0");

    if (!clStandard.empty())
    {
        options.push_back("-cl-std=" + clStandard);
    }

    if (capabilities)
    {
        AppendDeviceOptions(clStandard, *capabilities, options);
    }
    else
    {
        // With no device to match, offer everything: opencl-c.h enables the optional
        // features and extensions for SPIR and SPIR-V targets.
        options.push_back("--target=spir64-unknown-unknown");
    }
    return options;
}

std::string GetClangVersion()
{
    auto clangVersion = clang_getClangVersion();
    std::string result(clang_getCString(clangVersion));
    clang_disposeString(clangVersion);
    return result;
}

} // namespace ocls
