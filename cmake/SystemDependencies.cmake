# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

# The dependencies of the library from find_package (DXFCXX_USE_SYSTEM_DEPENDENCIES): the packages of a package manager
# (vcpkg, Conan) or of the system. None of them is downloaded or taken from third_party.
#
# Sets for CMakeLists.txt:
#   DXFCXX_FMT_TARGET, DXFCXX_UTF8CPP_TARGET, DXFCXX_RANGE_V3_TARGET  the targets of the dependencies that are known by
#                                                                      several names
#   DXFCXX_FMT_DEFINITIONS                                             empty with the compiled fmt
#   DXFCXX_FMT_INSTALL_TARGET, DXFCXX_PACKAGE_FIND_DEPENDENCIES        the compiled fmt is a dependency of the installed
#                                                                      static library

# Sets <variable> to the first of the targets that exists; the package is found, so a missing target is an error.
function(dxfcxx_pick_target variable package)
    foreach (candidate IN LISTS ARGN)
        if (TARGET ${candidate})
            set(${variable} ${candidate} PARENT_SCOPE)
            return()
        endif ()
    endforeach ()

    list(JOIN ARGN ", " candidates)
    message(FATAL_ERROR "DXFCXX_USE_SYSTEM_DEPENDENCIES=ON: the package ${package} has none of the targets ${candidates}")
endfunction()

find_package(fmt CONFIG REQUIRED)
find_package(utf8cpp CONFIG REQUIRED)
find_package(date CONFIG REQUIRED)
find_package(range-v3 CONFIG REQUIRED)
find_package(config CONFIG REQUIRED)
find_package(bits CONFIG REQUIRED)

# The header-only fmt when the package has it, the compiled one otherwise.
dxfcxx_pick_target(DXFCXX_FMT_TARGET fmt fmt::fmt-header-only fmt::fmt)
# utfcpp 3.x: utf8cpp, 4 and newer: utf8cpp::utf8cpp (utf8::cpp is an old alias).
dxfcxx_pick_target(DXFCXX_UTF8CPP_TARGET utf8cpp utf8cpp::utf8cpp utf8cpp utf8::cpp)
dxfcxx_pick_target(DXFCXX_RANGE_V3_TARGET range-v3 range-v3::range-v3 range-v3)
dxfcxx_pick_target(dxfcxx_date_target date date::date)
dxfcxx_pick_target(dxfcxx_config_target config config::config)
dxfcxx_pick_target(dxfcxx_bits_target bits bits::bits)

message(STATUS "System dependencies: fmt ${fmt_VERSION} (${DXFCXX_FMT_TARGET}), utfcpp (${DXFCXX_UTF8CPP_TARGET}), "
        "date ${date_VERSION}, range-v3 ${range-v3_VERSION} (${DXFCXX_RANGE_V3_TARGET}), config, bits")

if (NOT DXFCXX_FMT_TARGET STREQUAL "fmt::fmt-header-only")
    # The compiled fmt does not need the header-only definition, and the users of the static library link it.
    set(DXFCXX_FMT_DEFINITIONS "")
    set(DXFCXX_FMT_INSTALL_TARGET ${DXFCXX_FMT_TARGET})
    string(APPEND DXFCXX_PACKAGE_FIND_DEPENDENCIES "\n# The static library links the compiled fmt of its build.\nfind_dependency(fmt CONFIG)\n")
endif ()
