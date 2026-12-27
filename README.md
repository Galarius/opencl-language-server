# OpenCL Language Server

![Build status](https://github.com/galarius/opencl-language-server/actions/workflows/build.yml/badge.svg)

A language server for OpenCL C/C++ that works with any LSP
client, such as VS Code and Neovim. It reports the OpenCL compiler's own
diagnostics, offers code completion, hover and go to definition, declaration and type definition, and formats code with `.clang-format` styles. These
features are also available from the command line.

## Supported Capabilities:

- [x] [`textDocument/publishDiagnostics`](https://microsoft.github.io/language-server-protocol/specifications/lsp/3.17/specification/#textDocument_publishDiagnostics)
- [x] [`textDocument/completion`](https://microsoft.github.io/language-server-protocol/specifications/lsp/3.17/specification/#textDocument_completion)
- [x] [`textDocument/hover`](https://microsoft.github.io/language-server-protocol/specifications/lsp/3.17/specification/#textDocument_hover)
- [x] [`textDocument/definition`](https://microsoft.github.io/language-server-protocol/specifications/lsp/3.18/specification/#textDocument_definition)
- [x] [`textDocument/typeDefinition`](https://microsoft.github.io/language-server-protocol/specifications/lsp/3.18/specification/#textDocument_typeDefinition)
- [x] [`textDocument/declaration`](https://microsoft.github.io/language-server-protocol/specifications/lsp/3.18/specification/#textDocument_declaration)
- [x] [`textDocument/formatting`](https://microsoft.github.io/language-server-protocol/specifications/lsp/3.17/specification/#textDocument_formatting)
- [x] [`textDocument/rangeFormatting`](https://microsoft.github.io/language-server-protocol/specifications/lsp/3.17/specification/#textDocument_rangeFormatting)

## Prerequisites

OpenCL Language Server requires OpenCL Runtime [[Intel](https://software.intel.com/en-us/articles/opencl-drivers), [NVidia](http://www.nvidia.com/Download/index.aspx), [AMD](http://support.amd.com/en-us/download)]

* [Latest Microsoft Visual C++ Redistributable Version](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist?view=msvc-170) (Windows)

## Parameters

You can configure diagnostics and formatting with `json-rpc` request during the intitialization, for example:

```json
{
    "jsonrpc": "2.0",
    "id": 0,
    "method": "initialize",
    "params": {
        "initializationOptions": {
            "configuration": {
                "buildOptions": [],
                "deviceID": 0,
                "maxNumberOfProblems": 127,
                "formattingStyle": "file",
                "formattingFallbackStyle": "LLVM"
            }
        }
    }
}
```

A client that supports `workspace/configuration` may also provide them as the
`OpenCL.server.buildOptions`, `OpenCL.server.maxNumberOfProblems`, `OpenCL.server.deviceID`,
`OpenCL.server.formattingStyle` and `OpenCL.server.formattingFallbackStyle` settings.

### Options

|||
| --- | --- |
| `buildOptions` | Options to be utilized when building the program. The list of [supported](https://registry.khronos.org/OpenCL/sdk/2.1/docs/man/xhtml/clBuildProgram.html) build options. |
| `deviceID` | Device ID or 0 (automatic selection) of the OpenCL device to be used for diagnostics. |
| |  *Run `./opencl-language-server clinfo` to get information about available OpenCL devices including identifiers.* |
| `maxNumberOfProblems` | Controls the maximum number of errors parsed by the language server. |
| `formattingStyle` | Same values as the `-style` option of `clang-format`, or `Visual Studio`. Defaults to `file`. |
| `formattingFallbackStyle` | Style used when `formattingStyle` is `file` and there is no `.clang-format` file. Defaults to `LLVM`. |

### Language version

The language follows the file extension:

- `.clcpp` files are C++ for OpenCL: `CLC++2021` if the selected device reports it, otherwise
  `CLC++`. Only devices with `cl_ext_cxx_for_opencl` can build them; with other devices,
  completion and navigation still work, and diagnostics say that the device can't build the file.
- Other files are OpenCL C, in the version of the selected device, up to 3.0.

`-cl-std` in `buildOptions` overrides this, except that a version of OpenCL C (such as `CL2.0`)
doesn't apply to `.clcpp` files. With no device selected, completion and navigation use the newest
versions, `CL3.0` and `CLC++2021`.

## CLI

The language server communicates with a client using JSON-RPC protocol.  
Optionally, you can use subcommands to access functionality without starting the
server.

```
.build/Debug/opencl-language-server [OPTIONS] [SUBCOMMANDS]


OPTIONS:
  -h,     --help              Print this help message and exit
  -e,     --enable-file-logging 
                              Enable file logging
  -f,     --log-file TEXT [opencl-language-server.log]  
                              Path to log file
  -l,     --log-level ENUM:{0,1,2,3,4,5} [0]  
                              Log level
          --stdio             Use stdio transport channel for the language server
  -v,     --version           Show version

SUBCOMMANDS:
  clinfo                      Show information about available OpenCL devices
  diagnostics                 Provides an OpenCL kernel diagnostics
  completion                  Provides an OpenCL kernel completions
  formatting                  Formats an OpenCL kernel
  definition                  Resolves the definition location of a symbol at a given text
                              document position
  typedef                     Resolves the type definition location of a symbol at a given text 
                              document position
  declaration                 Resolves the declaration location of a symbol at a given text 
                              document position
  hover                       Describes the symbol at a given text document position
```

## Clients

[vscode-opencl](https://github.com/Galarius/vscode-opencl) - OpenCL for Visual Studio Code

## Development

See [development notes](DEV.md).

## License

[MIT License](https://raw.githubusercontent.com/Galarius/opencl-language-server/main/LICENSE)

## Disclaimer

OpenCL is the trademark of Apple Inc.
