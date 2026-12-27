//
//  commands.cpp
//  opencl-language-server
//
//  Created by Ilia Shoshin on 7/05/26.
//

#include "clinfo.hpp"
#include "diagnostics.hpp"
#include "commands.hpp"
#include "completion.hpp"
#include "log.hpp"
#include "utils.hpp"
#include "definition.hpp"
#include "hover.hpp"
#include "typedef.hpp"
#include "declaration.hpp"
#include "formatting.hpp"
#include "files.hpp"

#include <filesystem>
#include <fstream>
#include <list>

#if defined(WIN32)
    #include <fcntl.h>
    #include <io.h>
    #include <stdio.h>
#endif

namespace fs = std::filesystem;

namespace {
auto logger()
{
    return spdlog::get(ocls::LogName::main);
}

// Replaces the content atomically, like `clang-format -i` does
void OverwriteFile(const std::string& fileName, const std::string& content)
{
    // Write to the target of a symlink, so that the link itself is kept
    const auto path = fs::canonical(fileName);
    const auto permissions = fs::status(path).permissions();
    ocls::WriteFileAtomically(path.string(), content);
    fs::permissions(path, permissions);
}

} // namespace

namespace ocls {

// SubCommand

SubCommand::SubCommand(CLI::App& app, std::string name, std::string description)
    : cmd {app.add_subcommand(std::move(name), std::move(description))}
{}

bool SubCommand::IsParsed() const
{
    return cmd->parsed();
}

// CLInfoSubCommand

CLInfoSubCommand::CLInfoSubCommand(CLI::App& app)
    : SubCommand(app, "clinfo", "Show information about available OpenCL devices")
{
    cmd->add_flag("-p,--pretty-print", prettyPrint, "Enable pretty-printing");
}

int CLInfoSubCommand::Execute()
{
    auto clinfo = CreateCLInfo();
    auto jsonBody = clinfo->json();
    auto indentation = prettyPrint ? 4 : -1;
    auto info = jsonBody.dump(indentation);
    logger()->trace("Result: {}", info);
    std::cout << info << std::endl;
    return EXIT_SUCCESS;
}

// DiagnosticsSubCommand

DiagnosticsSubCommand::DiagnosticsSubCommand(CLI::App& app)
    : SubCommand(app, "diagnostics", "Provides an OpenCL kernel diagnostics")
{
    cmd->add_flag("-j,--json", json, "Print diagnostics in JSON format");
    cmd->add_option("-k,--kernel", kernel, "Path to a kernel file")->required(true);
    cmd->add_option("-b,--build-options", buildOptions, "Options to be utilized when building the program.")
        ->capture_default_str();
    cmd->add_option(
           "-d,--device-id",
           deviceID,
           "Device ID or 0 (automatic selection) of the OpenCL device to be used for diagnostics.")
        ->capture_default_str();
    cmd->add_option("--error-limit", maxNumberOfProblems, "The maximum number of errors parsed by the compiler.")
        ->capture_default_str();
}

int DiagnosticsSubCommand::Execute()
{
    if (!fs::exists(kernel))
    {
        std::cerr << "Kernel file '" << kernel << "' does not exist" << std::endl;
        return EXIT_FAILURE;
    }

    auto content = utils::ReadFileContent(kernel);
    if (!content.has_value())
    {
        return EXIT_FAILURE;
    }

    try
    {
        auto clinfo = CreateCLInfo();
        auto diagnostics = CreateDiagnostics(std::move(clinfo));

        if (deviceID > 0)
        {
            diagnostics->SetOpenCLDevice(deviceID);
        }

        if (!buildOptions.empty())
        {
            diagnostics->SetBuildOptions(buildOptions);
        }

        if (maxNumberOfProblems != INT8_MAX)
        {
            diagnostics->SetMaxProblemsCount(maxNumberOfProblems);
        }

        Source source {kernel, *content};
        if (json)
        {
            auto output = diagnostics->GetDiagnostics(source);
            std::cout << output.dump(4) << std::endl;
        }
        else
        {
            auto output = diagnostics->GetBuildLog(source);
            std::cout << output << std::endl;
        }
    }
    catch (std::exception& err)
    {
        std::cerr << "Failed to get diagnostics: " << err.what() << std::endl;
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}

// CompletionSubCommand

CompletionSubCommand::CompletionSubCommand(CLI::App& app)
    : SubCommand(app, "completion", "Provides an OpenCL kernel completions")
{
    cmd->add_flag("-j,--json", json, "Print diagnostics in JSON format");
    cmd->add_option("-k,--kernel", kernel, "Path to a kernel file")->required(true);

    // https://clang.llvm.org/docs/ClangCommandLineReference.html
    cmd->add_option("--cl-std", clVersion, "OpenCL version")
       ->check(CLI::IsMember(GetSupportedCLStandards()))
       ->required(true)
       ->capture_default_str();
    cmd->add_option("-l,--line", line, "line number (1-based)")
       ->required(true)
       ->check(CLI::PositiveNumber)
       ->capture_default_str();
    cmd->add_option("-c,--column", column, "column number (1-based, in UTF-16 code units)")
       ->required(true)
       ->check(CLI::PositiveNumber)
       ->capture_default_str();
}

int CompletionSubCommand::Execute()
{
    try
    {
        auto options = BuildDefaultTranslationOptions(clVersion);
        auto store = CreateTranslationUnitStore();
        store->SaveHeaders();
        store->SetTranslationOptions({options, options});
        auto completion = CreateCompletion(store);

        if (!fs::exists(kernel))
        {
            std::cerr << "Kernel file '" << kernel << "' does not exist" << std::endl;
            return EXIT_FAILURE;
        }

        auto content = utils::ReadFileContent(kernel);
        if (!content.has_value())
        {
            return EXIT_FAILURE;
        }
        store->OnFileOpen(kernel, *content);
        auto completions = completion->GetCompletions(kernel, {line - 1, column - 1});
        store->OnFileClose(kernel);

        if (json)
        {
            nlohmann::json completionItems = nlohmann::json::array();
            for (const auto& item : completions)
            {
                completionItems.emplace_back(item.toJson(false));
            }
            std::cout << completionItems.dump(4) << std::endl;
        }
        else
        {
            std::cout << "#" << ", "
                      << "label" << ", "
                      << "detail" << ", "
                      << "insertText" << ", "
                      << "isSnippet" << ", "
                      << "documentation" << ", "
                      << "itemKind" << ", "
                      << "sortText" << ", "
                      << "deprecated" << ", "
                      << "commitCharacters" << ", "
                      << "tags" << ", "
                      << "preselect" << std::endl;

            int index = 1;

            for (auto& item : completions)
            {
                std::string commitCharsStr = "[";
                for (const auto& ch : item.commitCharacters)
                {
                    commitCharsStr += "'" + ch + "', ";
                }
                if (!item.commitCharacters.empty())
                {
                    commitCharsStr.pop_back();
                    commitCharsStr.pop_back();
                }
                commitCharsStr += "]";

                // convert tags to string for printing
                std::string tagsStr = "[";
                for (const auto& tag : item.tags)
                {
                    tagsStr += std::to_string(tag) + ", ";
                }
                if (!item.tags.empty())
                {
                    tagsStr.pop_back();
                    tagsStr.pop_back();
                }
                tagsStr += "]";

                std::cout << index++ << ", " << item.label << ", " << item.detail << ", " << item.insertText << ", "
                          << utils::FormatBool(item.isSnippet) << ", " << item.toJsonDocumentation(false).get<std::string>() << ", "
                          << static_cast<unsigned>(item.itemKind) << ", " << item.sortText << ", "
                          << utils::FormatBool(item.deprecated) << ", " << commitCharsStr << ", " << tagsStr << ", "
                          << utils::FormatBool(item.preselect) << std::endl;
            }
            std::cout << std::endl;
        }
    }
    catch (std::exception& err)
    {
        std::cerr << "Failed to get completion: " << err.what() << std::endl;
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}

// FormattingSubCommand

FormattingSubCommand::FormattingSubCommand(CLI::App& app)
    : SubCommand(app, "formatting", "Formats an OpenCL kernel")
{
    auto jsonFlag = cmd->add_flag("-j,--json", json, "Print text edits in JSON format instead of the formatted kernel");
    cmd->add_flag("-i,--in-place", inPlace, "Overwrite the kernel file instead of printing the result")
       ->excludes(jsonFlag);
    cmd->add_option("-k,--kernel", kernel, "Path to a kernel file")
       ->required(true);
    cmd->add_option("--style", style, "Same values as 'clang-format --style', or 'Visual Studio'. Default: file");
    cmd->add_option("--fallback-style", fallbackStyle, "Style used when there is no .clang-format file. Default: LLVM");

    auto start = cmd->add_option("--start-line", startLine, "First line to format (1-based)")
                    ->check(CLI::PositiveNumber);
    auto end = cmd->add_option("--end-line", endLine, "Last line to format (1-based)")
                    ->check(CLI::PositiveNumber);
    start->needs(end);
    end->needs(start);
}

int FormattingSubCommand::Execute()
{
    if (!fs::exists(kernel))
    {
        std::cerr << "Kernel file '" << kernel << "' does not exist" << std::endl;
        return EXIT_FAILURE;
    }

    // Folders, pipes and devices are not something to format
    if (!fs::is_regular_file(kernel))
    {
        std::cerr << "'" << kernel << "' is not a regular file" << std::endl;
        return EXIT_FAILURE;
    }

    // Replacing the file only needs access to its folder, so check the file itself.
    // Opening for appending leaves the content as it is.
    if (inPlace && !std::ofstream(kernel, std::ios::app).is_open())
    {
        std::cerr << "Kernel file '" << kernel << "' is not writable" << std::endl;
        return EXIT_FAILURE;
    }

    if (endLine < startLine)
    {
        std::cerr << "--end-line must not be less than --start-line" << std::endl;
        return EXIT_FAILURE;
    }

    auto content = utils::ReadFileContent(kernel);
    if (!content.has_value())
    {
        return EXIT_FAILURE;
    }

    try
    {
        auto store = CreateTranslationUnitStore();
        auto formatter = CreateFormatter(store);
        formatter->SetStyle(style, fallbackStyle);

        std::optional<utils::Range> range;
        if (startLine > 0)
        {
            // 0-based, ends at the beginning of the line after the last one
            range = utils::Range {{startLine - 1, 0}, {endLine, 0}};
        }

        store->OnFileOpen(kernel, *content);
        if (json)
        {
            std::cout << formatter->Format(kernel, range).dump(4) << std::endl;
        }
        else if (const auto text = formatter->FormatText(kernel, range))
        {
            if (inPlace)
            {
                // Don't touch the file if there is nothing to change
                if (*text != *content)
                {
                    OverwriteFile(kernel, *text);
                }
            }
            else
            {
#if defined(WIN32)
                // Keep the line endings of the kernel as they are
                _setmode(_fileno(stdout), _O_BINARY);
#endif
                std::cout << *text << std::flush;
            }
        }
        store->OnFileClose(kernel);
    }
    catch (std::exception& err)
    {
        std::cerr << "Failed to format: " << err.what() << std::endl;
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}

// PositionSubCommand

PositionSubCommand::PositionSubCommand(CLI::App& app, std::string name, std::string description)
    : SubCommand(app, std::move(name), std::move(description))
{
    cmd->add_flag("-j,--json", json, "Print diagnostics in JSON format");
    cmd->add_option("-k,--kernel", kernel, "Path to a kernel file")->required(true);

    // https://clang.llvm.org/docs/ClangCommandLineReference.html
    cmd->add_option("--cl-std", clVersion, "OpenCL version")
       ->check(CLI::IsMember(GetSupportedCLStandards()))
       ->required(true)
       ->capture_default_str();
    cmd->add_option("-l,--line", line, "line number (1-based)")
       ->required(true)
       ->check(CLI::PositiveNumber)
       ->capture_default_str();
    cmd->add_option("-c,--column", column, "column number (1-based, in UTF-16 code units)")
       ->required(true)
       ->check(CLI::PositiveNumber)
       ->capture_default_str();
}

int PositionSubCommand::Execute()
{
    try
    {
        auto options = BuildDefaultTranslationOptions(clVersion);
        auto store = CreateTranslationUnitStore();
        store->SaveHeaders();
        store->SetTranslationOptions({options, options});

        if (!fs::exists(kernel))
        {
            std::cerr << "Kernel file '" << kernel << "' does not exist" << std::endl;
            return EXIT_FAILURE;
        }

        auto content = utils::ReadFileContent(kernel);
        if (!content.has_value())
        {
            return EXIT_FAILURE;
        }
        store->OnFileOpen(kernel, *content);
        Resolve(store, kernel, {line - 1, column - 1});
        store->OnFileClose(kernel);
    }
    catch (std::exception& err)
    {
        std::cerr << "Failed to get " << cmd->get_name() << ": " << err.what() << std::endl;
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}

// LocationSubCommand

LocationSubCommand::LocationSubCommand(
    CLI::App& app, std::string name, std::string description, LocationResolverFactory resolverFactory)
    : PositionSubCommand(app, std::move(name), std::move(description))
    , m_resolverFactory {std::move(resolverFactory)}
{}

void LocationSubCommand::Resolve(
    std::shared_ptr<ITranslationUnitStore> store, const std::string& filePath, const utils::Position& position)
{
    const auto locations = m_resolverFactory(store)(filePath, position);
    if (json)
    {
        nlohmann::json locationItems = nlohmann::json::array();
        for (const auto& item : locations)
        {
            locationItems.emplace_back(item.toJson(true));
        }
        std::cout << locationItems.dump(4) << std::endl;
    }
    else
    {
        PrintTable(locations);
    }
}

// HoverSubCommand

HoverSubCommand::HoverSubCommand(CLI::App& app)
    : PositionSubCommand(app, "hover", "Describes the symbol at a given text document position")
{}

void HoverSubCommand::Resolve(
    std::shared_ptr<ITranslationUnitStore> store, const std::string& filePath, const utils::Position& position)
{
    const auto hover = CreateHover(store)->GetHover(filePath, position);
    if (json)
    {
        const auto value = hover ? hover->toJson(true) : nlohmann::json();
        std::cout << value.dump(4, ' ', false, nlohmann::json::error_handler_t::replace) << std::endl;
    }
    else if (hover)
    {
        std::cout << hover->toJson(false)["contents"]["value"].get<std::string>() << std::endl;
    }
}

void LocationSubCommand::PrintTable(const std::vector<Location>& locations)
{
    std::cout << "#" << ", "
              << "uri" << ", "
              << "startLine" << ", "
              << "startColumn" << ", "
              << "endLine" << ", "
              << "endColumn" << ", "
              << "selStartLine" << ", "
              << "selStartColumn" << ", "
              << "selEndLine" << ", "
              << "selEndColumn" << std::endl;

    int index = 1;
    for (const auto& item : locations)
    {
        const auto& range = item.range;
        const auto& selection = item.selectionRange;
        std::cout << index++ << ", " << item.uri << ", " << range.start.line << ", " << range.start.character << ", "
                  << range.end.line << ", " << range.end.character << ", " << selection.start.line << ", "
                  << selection.start.character << ", " << selection.end.line << ", " << selection.end.character
                  << std::endl;
    }
    std::cout << std::endl;
}

std::shared_ptr<LocationSubCommand> MakeDefinitionSubCommand(CLI::App& app)
{
    return std::make_shared<LocationSubCommand>(
        app,
        "definition",
        "Resolves the definition location of a symbol at a given text document position",
        [](std::shared_ptr<ITranslationUnitStore> store) -> LocationResolver {
            auto definition = CreateDefinition(store);
            return [definition](const std::string& filePath, const utils::Position& position) {
                return definition->GetDefinitions(filePath, position);
            };
        });
}

std::shared_ptr<LocationSubCommand> MakeDeclarationSubCommand(CLI::App& app)
{
    return std::make_shared<LocationSubCommand>(
        app,
        "declaration",
        "Resolves the declaration location of a symbol at a given text document position",
        [](std::shared_ptr<ITranslationUnitStore> store) -> LocationResolver {
            auto declaration = CreateDeclaration(store);
            return [declaration](const std::string& filePath, const utils::Position& position) {
                return declaration->GetDeclarations(filePath, position);
            };
        });
}

std::shared_ptr<LocationSubCommand> MakeTypeDefinitionSubCommand(CLI::App& app)
{
    return std::make_shared<LocationSubCommand>(
        app,
        "typedef",
        "Resolves the type definition location of a symbol at a given text document position",
        [](std::shared_ptr<ITranslationUnitStore> store) -> LocationResolver {
            auto typeDefinition = CreateTypeDefinition(store);
            return [typeDefinition](const std::string& filePath, const utils::Position& position) {
                return typeDefinition->GetTypeDefinitions(filePath, position);
            };
        });
}

} // namespace ocls
