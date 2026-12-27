# Development Notes

## Prerequisites

### Common

* Git
* Cmake
* Python3
* Ruby 3 with Bundler
* Build Tools
  * macOS: Command Line Tools
  * Linux: gcc, g++  
  * Windows: 
    * ["Visual Studio Build Tools 2022"](https://visualstudio.microsoft.com/downloads/)
    * In "Visual Studio Installer" check also "Desktop Development with C++"

## Dependencies

### macOS/Linux

```shell
python3 -m venv .pyenv
source .pyenv/bin/activate
pip3 install -r requirements.txt
export CONAN_HOME=$(pwd)/.conan-home
conan profile detect
```

### Windows

```bat
python.exe -m venv .pyenv
.pyenv\Scripts\activate.bat
pip.exe install -r requirements.txt
set CONAN_HOME=$(pwd)/.conan-home
conan.exe profile detect
```

## OpenCL C specification

The server has a table of the built-in functions, which CMake generates from the sources of the specification in [OpenCL-Docs](https://github.com/KhronosGroup/OpenCL-Docs). The generator needs its gem once:

```shell
cd spec
bundle install
```

Build packages with `./build.py conan-create`: the package is built from a copy of the sources, and the script tells it where the gem and the cached specification are.

The newest patch release of the version that `OPENCL_SPEC_VERSION` names (`3.0` by default) is fetched into `.spec-cache`. Without network access, the cached one is used. To move to another version, change the default in `spec/CMakeLists.txt`. A test checks that every built-in of the headers has an entry, which is where a change in the layout of the specification would show.

## Building the project

| | |
|---|---|
| `./build.py conan-install` | Install dependencies and gathers licenses|
| `./build.py configure` | Configure the project |
| `./build.py` | Build the project |
| `./build.py conan-create` | Create the package and run smoke tests |
| or | |
| `./build.py all` | Perform all of the above commands |

*Run `./build.py [cmd] --help` to learn more about configurable arguments.*

## OpenCL simulator

[Oclgrind](https://github.com/jrprice/Oclgrind) is an OpenCL device simulator. It gives an OpenCL 3.0 device to try the server with. The steps below are tested on macOS.

### Build Oclgrind

It can use the libclang of the server, which is in `.libclang-cache/prebuild` once the server has been configured. Run in the folder of Oclgrind's clone, with `SERVER` set to the server's folder:

```shell
git clone https://github.com/jrprice/Oclgrind.git && cd Oclgrind
SERVER=<path to opencl-language-server>
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=$(pwd)/build/install \
  -DLLVM_DIR=$SERVER/.libclang-cache/prebuild/lib/cmake/llvm \
  -DClang_DIR=$SERVER/.libclang-cache/prebuild/lib/cmake/clang
cmake --build build --parallel
cmake --install build
```

### Build the server

On macOS the server has to be linked with `-flat_namespace`, otherwise its OpenCL calls go to Apple's framework. `--with-flat-namespace` adds it. Use a build folder of its own, such a server isn't meant for releases.

```shell
./build.py configure --with-flat-namespace -b .build-oclgrind
./build.py build -b .build-oclgrind
```

With CMake alone, the option is `-DENABLE_FLAT_NAMESPACE=ON`.

### Run

Start the server through the `oclgrind` command:

```shell
OCLGRIND=<path to Oclgrind>/build/install/bin/oclgrind

# DEVICE_ID of the simulator is what the other commands take
$OCLGRIND .build-oclgrind/opencl-language-server clinfo
$OCLGRIND .build-oclgrind/opencl-language-server diagnostics -j -k kernel.cl -d <DEVICE_ID>
```

Oclgrind ignores `#line`, so the lines of its diagnostics are one too high.

## Crash reports

Release builds are stripped. Their debug symbols are attached to each GitHub release:

* macOS: `opencl-language-server-darwin-<arch>.dSYM.tar.gz`, the universal binary needs the one of the crashed architecture.
* Linux: `opencl-language-server-linux-<arch>.debug.tar.gz`
* Windows: none.

Take the symbols of the same release as the crashed binary and unpack them.

### macOS

The load address is the first address of `opencl-language-server` in the "Binary Images" section of the report.

```shell
# the UUID must match the one in the report
dwarfdump --uuid opencl-language-server.dSYM
atos -o opencl-language-server.dSYM/Contents/Resources/DWARF/opencl-language-server -arch <x86_64|arm64> -l <load address> <address> ...
```

### Linux

The binary isn't position independent, so take the addresses from the report as they are.

```shell
addr2line -e opencl-language-server.debug -f -C <address> ...
```

## macOS

### Build a fat binary (x86_64 + armv8)

```sh
./build.py conan-install -o .conan-x86_64 -pr:h profiles/darwin.release.x86_64
./build.py configure -t .conan-x86_64/build/Release/generators/conan_toolchain.cmake -b .build-x86_64 -bt Release
./build.py build -b .build-x86_64

./build.py conan-install -o .conan-armv8 -pr:h profiles/darwin.release.armv8
./build.py configure -t .conan-armv8/build/Release/generators/conan_toolchain.cmake -b .build-armv8 -bt Release
./build.py build -b .build-armv8

mkdir -p .build-universal/
lipo -create -output .build-universal/opencl-language-server .build-x86_64/opencl-language-server .build-armv8/opencl-language-server
lipo -archs .build-universal/opencl-language-server 
 ```

### Generate Xcode project

```sh
./build.py conan-install -pr:h profiles/darwin.debug.x86_64 -pr:h profiles/darwin.debug.armv8 -w
cmake -G Xcode -DCMAKE_TOOLCHAIN_FILE=".conan-install/build/Debug/generators/conan_toolchain.cmake" -DENABLE_TESTING=ON -B .build
```

### Signing

```shell
codesign -s ${DEVELOPER_ID} --timestamp --force --options runtime --entitlements build-support/opencl-language-server.entitlements .build-universal/opencl-language-server
codesign --verify -vvvv .build-universal/opencl-language-server
```

### Notarization

```shell
xcrun altool --list-providers -p "@keychain:AC_PASSWORD"
xcrun altool --notarize-app --primary-bundle-id "com.${AUTHOR}.opencl-language-server" --password "@keychain:AC_PASSWORD" --asc-provider ${PROVIDER} --file opencl-language-server.zip
xcrun altool --notarization-history 0 --asc-provider ${PROVIDER} --password "@keychain:AC_PASSWORD"
xcrun altool --notarization-info ${REQUEST_ID} --password "@keychain:AC_PASSWORD"
```

## Linux

### Cross compilation (x86_64 -> armv8)

```shell
sudo apt install gcc-11-aarch64-linux-gnu g++-11-aarch64-linux-gnu
./build.py conan-install -o .conan-armv8 -pr:h profiles/linux.release.armv8
./build.py configure -t .conan-armv8/build/Release/generators/conan_toolchain.cmake -b .build-armv8 -bt Release
./build.py build -b .build-armv8
```

*ubuntu-22.04, gcc-11*

## Windows

### Generate Visual Studio Project

```bat
python.exe build.py conan-install -pr:h profiles/windows.release.x86_64
cmake -G "Visual Studio 17 2022" -B Builds -DCMAKE_TOOLCHAIN_FILE=".conan-install/build/generators/conan_toolchain.cmake"
```

### VS Code Debugger Configuration

<details>
<summary>launch.json (example)</summary>

```json
{
    // Use IntelliSense to learn about possible attributes.
    // Hover to view descriptions of existing attributes.
    // For more information, visit: https://go.microsoft.com/fwlink/?linkid=830387
    "version": "0.2.0",
    "configurations": [
        {
            "name": "(Windows) Launch",
            "type": "cppvsdbg",
            "request": "launch",
            "program": "${workspaceFolder}/.build/Debug/opencl-language-server.exe",
            "args": ["clinfo"],
            "stopAtEntry": false,
            "cwd": "${fileDirname}",
            "environment": [],
            "console": "externalTerminal"
        }       
    ]
}
```

</details>

### VS Code Build Task

<details>
<summary>tasks.json (example)</summary>

```json
{
    "tasks": [
        {
            "type": "process",
            "label": "Debug Build",
            "command": "python.exe",
            "args": [
                "build.py",
                "build",
                "-bt",
                "Debug"
            ],
            "options": {
                "cwd": "${workspaceFolder}"
            },
            "problemMatcher": [
                "$msCompile"
            ],
            "group": {
                "kind": "build",
                "isDefault": true
            },
        }
    ],
    "version": "2.0.0"
}
```

</details/>
