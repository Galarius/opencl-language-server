# Sources of the OpenCL specification: the newest patch release of the wanted version

set(OPENCL_SPEC_REPOSITORY "https://github.com/KhronosGroup/OpenCL-Docs.git")

# The newest tag of the version that is in the repository, empty if it cannot be asked
function(latest_published_tag version result)
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E env GIT_TERMINAL_PROMPT=0
            ${GIT_EXECUTABLE} ls-remote --tags --refs ${OPENCL_SPEC_REPOSITORY} "refs/tags/v${version}.*"
        OUTPUT_VARIABLE output
        RESULT_VARIABLE status
        ERROR_QUIET
        # A stalled network must not keep the cached sources from being used
        TIMEOUT 30
    )
    set(tags "")
    if(status EQUAL 0)
        string(REGEX MATCHALL "refs/tags/v[0-9.]+" tags "${output}")
        string(REPLACE "refs/tags/" "" tags "${tags}")
    endif()
    newest_tag("${tags}" newest)
    set(${result} "${newest}" PARENT_SCOPE)
endfunction()

# "v3.0.19" is newer than "v3.0.9"
function(newest_tag tags result)
    set(newest "")
    set(newest_number "0")
    foreach(tag IN LISTS tags)
        string(SUBSTRING "${tag}" 1 -1 number)
        if(number VERSION_GREATER newest_number)
            set(newest "${tag}")
            set(newest_number "${number}")
        endif()
    endforeach()
    set(${result} "${newest}" PARENT_SCOPE)
endfunction()

# Sets \c result to the folder with the sources. They are kept in \c cache_dir, so that
# a build without network access uses what an earlier one has fetched.
function(fetch_opencl_spec version cache_dir result)
    find_package(Git REQUIRED)

    latest_published_tag(${version} tag)
    if(NOT tag)
        file(GLOB cached RELATIVE "${cache_dir}" "${cache_dir}/v${version}.*")
        list(FILTER cached EXCLUDE REGEX "\\.partial$")
        newest_tag("${cached}" tag)
        if(NOT tag)
            message(FATAL_ERROR "No release of the OpenCL ${version} specification is published or cached")
        endif()
        message(WARNING "Cannot ask for releases of the OpenCL specification, using the cached ${tag}")
    endif()

    set(sources "${cache_dir}/${tag}")
    if(NOT EXISTS "${sources}")
        message(STATUS "Fetching the OpenCL specification ${tag}")
        # Only a complete copy gets the name that is reused
        set(partial "${sources}.partial")
        file(REMOVE_RECURSE "${partial}")
        execute_process(
            COMMAND ${CMAKE_COMMAND} -E env GIT_TERMINAL_PROMPT=0
                ${GIT_EXECUTABLE} -c advice.detachedHead=false
                clone --quiet --depth 1 --branch ${tag} ${OPENCL_SPEC_REPOSITORY} "${partial}"
            RESULT_VARIABLE status
        )
        if(NOT status EQUAL 0)
            message(FATAL_ERROR "Cannot fetch the OpenCL specification ${tag}")
        endif()
        file(RENAME "${partial}" "${sources}")
    endif()

    message(STATUS "OpenCL specification: ${tag}")
    set(${result} "${sources}" PARENT_SCOPE)
endfunction()
