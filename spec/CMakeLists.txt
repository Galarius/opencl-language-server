# The table of built-in functions, generated from the OpenCL C specification

set(OPENCL_SPEC_VERSION "3.0" CACHE STRING "Version of the OpenCL C specification, its newest patch release is used")
if(NOT DEFINED SPEC_CACHE_DIR)
    set(SPEC_CACHE_DIR "${CMAKE_SOURCE_DIR}/.spec-cache")
endif()

include("${CMAKE_CURRENT_SOURCE_DIR}/fetch.cmake")
fetch_opencl_spec(${OPENCL_SPEC_VERSION} "${SPEC_CACHE_DIR}" spec_sources)

# The working directory selects the gems, see Gemfile
# On Windows, the script of the same name cannot be executed
find_program(BUNDLE_EXECUTABLE NAMES bundle.bat bundle)
if(NOT BUNDLE_EXECUTABLE)
    message(FATAL_ERROR "Ruby with Bundler is required to generate the table of the OpenCL C specification")
endif()
execute_process(
    COMMAND ${BUNDLE_EXECUTABLE} check
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    RESULT_VARIABLE bundle_status
    OUTPUT_QUIET
    ERROR_QUIET
)
if(NOT bundle_status EQUAL 0)
    message(FATAL_ERROR "Gems are missing, run 'bundle install' in ${CMAKE_CURRENT_SOURCE_DIR}")
endif()

set(spec_table "${CMAKE_CURRENT_BINARY_DIR}/spec_table.inc")
add_custom_command(
    OUTPUT ${spec_table}
    COMMAND ${BUNDLE_EXECUTABLE} exec ruby generate.rb ${spec_sources} ${spec_table}
    DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/generate.rb
        ${CMAKE_CURRENT_SOURCE_DIR}/Gemfile
        ${spec_sources}/OpenCL_C.txt
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    COMMENT "Generating the table of the OpenCL C specification"
    VERBATIM
)

add_library(spec_table STATIC ${PROJECT_SOURCE_DIR}/src/spec.cpp ${spec_table})
target_include_directories(spec_table
    PUBLIC "${PROJECT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
)
