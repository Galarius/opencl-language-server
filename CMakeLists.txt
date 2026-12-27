cmake_minimum_required (VERSION 3.16)

file(READ "version" VERSION_OUTPUT)
string(STRIP ${VERSION_OUTPUT} PACKAGE_VERSION)

project(opencl-language-server
    DESCRIPTION "OpenCL Language Server"
    VERSION ${PACKAGE_VERSION}
    LANGUAGES C CXX
)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0")
    set(CMAKE_XCODE_ATTRIBUTE_ENABLE_CPLUSPLUS_BOUNDS_SAFE_BUFFERS "NO")
    set(CMAKE_XCODE_ATTRIBUTE_ENABLE_C_BOUNDS_SAFETY "NO")
    set(CMAKE_XCODE_ATTRIBUTE_ENABLE_POINTER_AUTHENTICATION "NO")
    set(CMAKE_XCODE_ATTRIBUTE_CODE_SIGN_ENTITLEMENTS "${CMAKE_SOURCE_DIR}/build-support/opencl-language-server.entitlements")
endif()

if(NOT CMAKE_CXX_STANDARD) 
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
endif()

set(LINUX FALSE)
if(UNIX AND NOT APPLE)
    set(LINUX TRUE)
endif()

set(ENABLE_TESTING_DEFAULT OFF)
option(ENABLE_TESTING "Include unittest related targtes" 
    ${ENABLE_TESTING_DEFAULT}
)
option(ENABLE_FLAT_NAMESPACE "macOS: look up functions by name, so that they can be injected, not for releases" OFF)
set(OPENCL_C_SPECIFICATION_URL "https://registry.khronos.org/OpenCL/specs/unified/html/OpenCL_C.html"
    CACHE STRING "Where hover sends the reader for a built-in, nowhere if empty"
)

if(MSVC)
    add_compile_options(/WX /W4 /EHsc)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -Wimplicit-fallthrough -Werror)
    if(LINUX)
        # Prebuilt Clang and LLVM static libraries are position-dependent 
        add_link_options(-no-pie)
    endif()
endif()

message(STATUS "Build Configuration")
message(STATUS "Enable testing:" ${ENABLE_TESTING})
message(STATUS "Enable flat namespace:" ${ENABLE_FLAT_NAMESPACE})
message(STATUS "OpenCL C specification:" ${OPENCL_C_SPECIFICATION_URL})
message(STATUS "CMake Generator:" ${CMAKE_GENERATOR})
message(STATUS "C++ Flags:" ${CMAKE_CXX_FLAGS})
message(STATUS "List of compile features:" ${CMAKE_CXX_COMPILE_FEATURES})
message(STATUS "Toolchain file:" ${CMAKE_TOOLCHAIN_FILE})

if(APPLE)
    find_package(OpenCL REQUIRED)
else()
    find_package(OpenCLICDLoader REQUIRED)
endif()
find_package(OpenCLHeadersCpp REQUIRED)
find_package(spdlog REQUIRED)
find_package(nlohmann_json REQUIRED)
find_package(CLI11 REQUIRED)
find_package(uriparser REQUIRED)

# For the server and the tests alike
add_compile_definitions(OPENCL_C_SPECIFICATION_URL="${OPENCL_C_SPECIFICATION_URL}")

add_subdirectory(libclang)
add_subdirectory(res)
add_subdirectory(spec)

if(ENABLE_TESTING)
    find_package(GTest REQUIRED)
    include(GoogleTest)
    enable_testing()
    add_subdirectory(tests)
endif()

set(headers
    clinfo.hpp
    clinfo_properties.hpp
    device.hpp
    diagnostics.hpp
    translation.hpp
    completion.hpp
    declaration.hpp
    definition.hpp
    typedef.hpp
    hover.hpp
    symbol.hpp
    formatting.hpp
    line_offsets.hpp
    files.hpp
    location.hpp
    commands.hpp
    jsonrpc.hpp
    log.hpp
    lsp.hpp
    utils.hpp
)
set(sources
    clinfo.cpp
    clinfo_properties.cpp
    diagnostics.cpp
    diagnostics_parser.cpp
    translation.cpp
    completion.cpp
    declaration.cpp
    definition.cpp
    typedef.cpp
    hover.cpp
    symbol.cpp
    formatting.cpp
    line_offsets.cpp
    files.cpp
    location.cpp
    commands.cpp
    jsonrpc.cpp
    log.cpp
    lsp.cpp
    main.cpp
    utils.cpp
)

if(APPLE)
    set(headers ${headers} oslogger.hpp)
endif()

list(TRANSFORM headers PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/include/")
list(TRANSFORM sources PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/src/")
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/include/version.hpp.in version.hpp)
source_group("include" FILES ${headers})
source_group("src" FILES ${sources})
set(conan_libs nlohmann_json::nlohmann_json spdlog::spdlog OpenCL::HeadersCpp CLI11::CLI11 uriparser::uriparser)
if(LINUX)
    set(conan_libs ${conan_libs} stdc++fs OpenCL::OpenCL)
elseif(APPLE)
    set(conan_libs ${conan_libs} ${OpenCL_LIBRARIES})
elseif(WIN32)
    set(conan_libs ${conan_libs} OpenCL::OpenCL)
endif()

add_executable (${PROJECT_NAME} ${sources} ${headers})
target_compile_definitions(${PROJECT_NAME} PRIVATE 
    OPENCL_LS_VERSION="${PACKAGE_VERSION}"
    CL_HPP_ENABLE_EXCEPTIONS
    CL_HPP_CL_1_2_DEFAULT_BUILD
)
if(APPLE)
target_compile_definitions(${PROJECT_NAME} PRIVATE 
    CL_HPP_MINIMUM_OPENCL_VERSION=120
    CL_HPP_TARGET_OPENCL_VERSION=120
)
else()
target_compile_definitions(${PROJECT_NAME} PRIVATE 
    CL_HPP_MINIMUM_OPENCL_VERSION=110
    CL_HPP_TARGET_OPENCL_VERSION=300
)
endif()


target_link_libraries(${PROJECT_NAME} ${conan_libs} libclang-imported embedded_resources spec_table)

# Keep the built-in LLVM from clashing with the one that an OpenCL driver may load
if(APPLE)
  target_link_options(${PROJECT_NAME} PRIVATE "LINKER:-exported_symbol,__mh_execute_header")
elseif(UNIX)
  target_link_options(${PROJECT_NAME} PRIVATE "LINKER:--exclude-libs,ALL")
endif()

# macOS binds calls to the library they were linked with, such as OpenCL ones to the system's framework
if(ENABLE_FLAT_NAMESPACE AND APPLE)
  target_link_options(${PROJECT_NAME} PRIVATE "LINKER:-flat_namespace")
endif()

# Release builds are stripped, what's needed to symbolicate their crash reports is saved next to them
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  if(APPLE)
    find_program(DSYMUTIL dsymutil REQUIRED)
    target_compile_options(${PROJECT_NAME} PRIVATE -g)
    target_link_options(${PROJECT_NAME} PRIVATE "LINKER:-dead_strip")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
      COMMAND ${DSYMUTIL} $<TARGET_FILE:${PROJECT_NAME}> -o $<TARGET_FILE:${PROJECT_NAME}>.dSYM
      COMMAND ${CMAKE_STRIP} -x $<TARGET_FILE:${PROJECT_NAME}>
      VERBATIM)
  elseif(UNIX)
    target_compile_options(${PROJECT_NAME} PRIVATE -g)
    target_link_options(${PROJECT_NAME} PRIVATE "LINKER:--gc-sections")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
      COMMAND ${CMAKE_OBJCOPY} --only-keep-debug $<TARGET_FILE:${PROJECT_NAME}> $<TARGET_FILE:${PROJECT_NAME}>.debug
      COMMAND ${CMAKE_OBJCOPY} --strip-all --add-gnu-debuglink=$<TARGET_FILE:${PROJECT_NAME}>.debug $<TARGET_FILE:${PROJECT_NAME}>
      VERBATIM)
  endif()
endif()
target_include_directories(${PROJECT_NAME} PRIVATE 
    "${PROJECT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_BINARY_DIR}"
)
if(APPLE)
    target_include_directories(${PROJECT_NAME} PRIVATE "${OpenCL_INCLUDE_DIRS}")
endif()
