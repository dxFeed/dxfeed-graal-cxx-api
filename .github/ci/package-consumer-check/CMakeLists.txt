# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

# A project that uses the C++ API in one of the ways it is delivered (DXFCXX_CONSUMER_MODE):
#   package      - an installed (or unpacked) package: find_package(dxFeedGraalCxxApi CONFIG), CMAKE_PREFIX_PATH points
#                  to it;
#   subdirectory - the sources as a directory of the project: add_subdirectory(DXFCXX_SOURCE_DIR);
#   fetchcontent - the sources by FetchContent (SOURCE_DIR DXFCXX_SOURCE_DIR, no network).
# It builds two programs with each library target it gets (dxfcxx::static, dxfcxx::dxfcxx): the publication and receipt
# of a quote through a LOCAL_HUB endpoint (../static-mt-check/main.cpp) and the types of the API across the library
# boundary (types.cpp), and registers them as tests. With each library of the C API (dxfcxx::dxfc_static,
# dxfcxx::dxfc) it builds a C program (c_api.c). The project's own code is compiled with hidden visibility and with the
# default options only: the library must not need options from its users.
# Usage:
#   cmake -S .github/ci/package-consumer-check -B <dir> -DDXFCXX_CONSUMER_MODE=package -DCMAKE_PREFIX_PATH=<prefix>
#     (a -static-mt package: add -DDXFCXX_CONSUMER_EXPECT_SHARED=OFF
#     "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded$<$<CONFIG:Debug>:Debug>"; a package of one kind of library:
#     -DDXFCXX_CONSUMER_EXPECT_SHARED, -DDXFCXX_CONSUMER_EXPECT_STATIC and -DDXFCXX_CONSUMER_EXPECT_C_API as it was built)
#   cmake -S .github/ci/package-consumer-check -B <dir> -DDXFCXX_CONSUMER_MODE=subdirectory -DDXFCXX_SOURCE_DIR=<repo>
#   cmake -S .github/ci/package-consumer-check -B <dir> -DDXFCXX_CONSUMER_MODE=fetchcontent -DDXFCXX_SOURCE_DIR=<repo>
#   cmake --build <dir> && ctest --test-dir <dir> --output-on-failure

cmake_minimum_required(VERSION 3.21)

project(dxfcxx_package_consumer_check LANGUAGES C CXX)

set(DXFCXX_CONSUMER_MODE "package" CACHE STRING "How the API is used: package, subdirectory or fetchcontent")
set(DXFCXX_SOURCE_DIR "" CACHE PATH "The sources of the API (the subdirectory and fetchcontent modes)")
option(DXFCXX_CONSUMER_EXPECT_SHARED
        "The API has the shared library target dxfcxx::dxfcxx (OFF for the -static-mt packages: their shared library is not exported)"
        ON)
option(DXFCXX_CONSUMER_EXPECT_STATIC "The API has the static library target dxfcxx::static" ON)
set(DXFCXX_CONSUMER_EXPECT_C_API "static;shared" CACHE STRING
        "The kinds of the C API library the API has: static (dxfcxx::dxfc_static), shared (dxfcxx::dxfc), both or none")

# No C++ standard is set here: the library targets require the one their headers need.
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

# The programs find the libraries next to them (Windows) or by RUNPATH (Linux, macOS).
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_BUILD_RPATH_USE_ORIGIN ON)

if (DXFCXX_CONSUMER_MODE STREQUAL "package")
    find_package(dxFeedGraalCxxApi CONFIG REQUIRED)
    message(STATUS "dxFeedGraalCxxApi ${dxFeedGraalCxxApi_VERSION}: ${dxFeedGraalCxxApi_DIR}")

    # SameMajorVersion: the package is found for its own major version, not for an older one (a newer one is never
    # found in any compatibility mode).
    set(major ${dxFeedGraalCxxApi_VERSION_MAJOR})
    find_package(dxFeedGraalCxxApi ${major}.0 CONFIG REQUIRED)

    if (major GREATER 0)
        math(EXPR olderMajor "${major} - 1")
        find_package(dxFeedGraalCxxApi ${olderMajor} CONFIG QUIET)

        if (dxFeedGraalCxxApi_FOUND)
            message(FATAL_ERROR "find_package(dxFeedGraalCxxApi ${olderMajor}) finds ${dxFeedGraalCxxApi_VERSION}")
        endif ()
    endif ()
elseif (DXFCXX_CONSUMER_MODE STREQUAL "subdirectory" OR DXFCXX_CONSUMER_MODE STREQUAL "fetchcontent")
    if (NOT EXISTS "${DXFCXX_SOURCE_DIR}/CMakeLists.txt")
        message(FATAL_ERROR "No sources of the API in '${DXFCXX_SOURCE_DIR}': set DXFCXX_SOURCE_DIR")
    endif ()

    # What a subproject must not change in this project (checked after it is added).
    set(BOOST_RUNTIME_LINK "shared" CACHE STRING "The choice of this project")

    if (DXFCXX_CONSUMER_MODE STREQUAL "subdirectory")
        add_subdirectory("${DXFCXX_SOURCE_DIR}" dxfcxx)
    else ()
        include(FetchContent)
        FetchContent_Declare(dxFeedGraalCxxApi SOURCE_DIR "${DXFCXX_SOURCE_DIR}")
        FetchContent_MakeAvailable(dxFeedGraalCxxApi)
    endif ()

    if (NOT BOOST_RUNTIME_LINK STREQUAL "shared")
        message(FATAL_ERROR "The API changed BOOST_RUNTIME_LINK of the project to '${BOOST_RUNTIME_LINK}'")
    endif ()

    set(DXFCXX_CHECK_SUBPROJECT ON)
else ()
    message(FATAL_ERROR "DXFCXX_CONSUMER_MODE: package, subdirectory or fetchcontent, not '${DXFCXX_CONSUMER_MODE}'")
endif ()

if (NOT TARGET dxfcxx::graal)
    message(FATAL_ERROR "No target dxfcxx::graal")
endif ()

# Each expected target is there, and no other library target is. The shared library of the C API is in the -static-mt
# packages too: it passes no C++ objects across its boundary. The subproject modes always have every target.
function(check_expected_target target expected kinds)
    if (expected)
        if (NOT TARGET ${target})
            message(FATAL_ERROR "No target ${target}")
        endif ()

        list(APPEND ${kinds} ${ARGN})
        set(${kinds} ${${kinds}} PARENT_SCOPE)
    elseif (TARGET ${target} AND NOT DXFCXX_CHECK_SUBPROJECT)
        message(FATAL_ERROR "Target ${target} in a package that is not expected to have it")
    endif ()
endfunction()

set(DXFCXX_CHECK_KINDS "")
set(DXFCXX_CHECK_C_API_KINDS "")
check_expected_target(dxfcxx::static "${DXFCXX_CONSUMER_EXPECT_STATIC}" DXFCXX_CHECK_KINDS static)
check_expected_target(dxfcxx::dxfcxx "${DXFCXX_CONSUMER_EXPECT_SHARED}" DXFCXX_CHECK_KINDS shared)

if ("static" IN_LIST DXFCXX_CONSUMER_EXPECT_C_API)
    check_expected_target(dxfcxx::dxfc_static ON DXFCXX_CHECK_C_API_KINDS static)
else ()
    check_expected_target(dxfcxx::dxfc_static OFF DXFCXX_CHECK_C_API_KINDS)
endif ()

if ("shared" IN_LIST DXFCXX_CONSUMER_EXPECT_C_API)
    check_expected_target(dxfcxx::dxfc ON DXFCXX_CHECK_C_API_KINDS shared)
else ()
    check_expected_target(dxfcxx::dxfc OFF DXFCXX_CHECK_C_API_KINDS)
endif ()

enable_testing()

# A program linked with a library of the API, run as a test.
function(add_check_program program source library)
    add_executable(${program} ${source})
    target_link_libraries(${program} PRIVATE ${library})
    add_test(NAME ${program} COMMAND ${program})
    set_tests_properties(${program} PROPERTIES TIMEOUT 120)

    # Windows has no RUNPATH: the DLLs the program loads (the SDK library, the shared library of the API) go next to
    # it. Linux and macOS find the libraries by RUNPATH.
    if (WIN32)
        add_custom_command(TARGET ${program} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:${program}>
                "$<TARGET_FILE_DIR:${program}>"
                COMMAND_EXPAND_LISTS VERBATIM)
    endif ()
endfunction()

foreach (kind IN LISTS DXFCXX_CHECK_KINDS)
    if (kind STREQUAL "static")
        set(library dxfcxx::static)
    else ()
        set(library dxfcxx::dxfcxx)
    endif ()

    add_check_program(local_hub_${kind} "${CMAKE_CURRENT_SOURCE_DIR}/../static-mt-check/main.cpp" ${library})
    add_check_program(types_${kind} types.cpp ${library})
endforeach ()

foreach (kind IN LISTS DXFCXX_CHECK_C_API_KINDS)
    if (kind STREQUAL "static")
        add_check_program(c_api_static c_api.c dxfcxx::dxfc_static)
    else ()
        add_check_program(c_api_shared c_api.c dxfcxx::dxfc)
    endif ()
endforeach ()

# The build options of the library do not reach this project (the generators that write compile_commands.json).
if (CMAKE_GENERATOR MATCHES "Ninja|Makefiles")
    add_test(NAME no_options_of_the_library
            COMMAND ${CMAKE_COMMAND} -DDXFCXX_CONSUMER_BINARY_DIR=${CMAKE_BINARY_DIR}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/check-options.cmake")
endif ()

if (DXFCXX_CHECK_SUBPROJECT)
    # The installation and the packages of this project stay its own: the API adds no install rules and no CPack
    # configuration.
    add_test(NAME subproject_leaves_install_and_cpack
            COMMAND ${CMAKE_COMMAND} -DBINARY_DIR=${CMAKE_BINARY_DIR} -DCONFIG=$<CONFIG>
            -P "${CMAKE_CURRENT_SOURCE_DIR}/check-subproject.cmake")
endif ()
