# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

# Points the vcpkg port of the API at a source directory instead of its GitHub archive: replaces the one
# vcpkg_from_github() call of the portfile with set(SOURCE_PATH ...).
#
#   cmake -DPORT_DIR=<ports>/dxfeed-graal-cxx-api -DSOURCE_DIR=<checkout> -P use-checkout.cmake

cmake_minimum_required(VERSION 3.21)

foreach (variable PORT_DIR SOURCE_DIR)
    if (NOT DEFINED ${variable})
        message(FATAL_ERROR "${variable} is not set")
    endif ()
endforeach ()

if (NOT EXISTS "${SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "${SOURCE_DIR} is not the source directory of the API")
endif ()

set(portfile "${PORT_DIR}/portfile.cmake")
file(READ "${portfile}" content)
string(REGEX MATCHALL "vcpkg_from_github\\([^)]*\\)" calls "${content}")
list(LENGTH calls count)

if (NOT count EQUAL 1)
    message(FATAL_ERROR "${portfile} has ${count} vcpkg_from_github() calls, expected one")
endif ()

file(TO_CMAKE_PATH "${SOURCE_DIR}" source_dir)
string(REPLACE "${calls}" "set(SOURCE_PATH \"${source_dir}\")" content "${content}")
file(WRITE "${portfile}" "${content}")
message(STATUS "${portfile}: the sources are ${source_dir}")
