# Copyright (c) 2025 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

cmake_minimum_required(VERSION 3.21)

if (POLICY CMP0092)
    cmake_policy(SET CMP0092 NEW)
endif ()

if (POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif ()

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)

include(cmake/ParseVersion.cmake)

set(DXFCXX_VERSION "v9.2.0" CACHE STRING "The dxFeed Graal CXX API package version")

dxfcxx_ParseVersion(${DXFCXX_VERSION} DXFCXX_MAJOR_VERSION DXFCXX_MINOR_VERSION DXFCXX_PATCH_VERSION DXFCXX_SUFFIX_VERSION)

# The minimum macOS of the library: the one of the arm64 Graal Native SDK. Without it, the compiler takes the version of
# the build machine. Another value comes from -DCMAKE_OSX_DEPLOYMENT_TARGET or MACOSX_DEPLOYMENT_TARGET; a parent
# project and a toolchain (vcpkg and Conan have one) choose their own. scripts/macos_version.py checks the packages.
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR
        AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET
        AND NOT DEFINED ENV{MACOSX_DEPLOYMENT_TARGET}
        AND NOT CMAKE_TOOLCHAIN_FILE
        AND NOT CMAKE_SYSTEM_NAME)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "The minimum macOS version (ignored on the other systems)")
endif ()

# The numbers of DXFCXX_VERSION without the suffix (-rcN, -draftN): the version of the package and of the shared library.
project(dxFeedGraalCxxApi VERSION ${DXFCXX_MAJOR_VERSION}.${DXFCXX_MINOR_VERSION}.${DXFCXX_PATCH_VERSION})

set(DXFEED_GRAAL_NATIVE_SDK_VERSION "4.0.0" CACHE STRING "")

# The library calls the dxfg_v4_ functions of the SDK; every way of getting the SDK (third_party, DXFG_LOCAL_ARCHIVE_PATH,
# the stub, DXFEED_GRAAL_NATIVE_SDK_URL, the releases page) is checked here. The library checks the version of the SDK
# library at run time as well (the creation of the isolate fails with an older one).
set(DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION "4.0.0")
if (DXFEED_GRAAL_NATIVE_SDK_VERSION VERSION_LESS DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION)
    message(FATAL_ERROR "The dxFeed Graal C++ API needs the Graal Native SDK ${DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION} or newer, not ${DXFEED_GRAAL_NATIVE_SDK_VERSION}")
endif ()
set(FMTLIB_VERSION "12.2.1")
set(BOOST_VERSION "1.93.0")
set(UTFCPP_VERSION "5.0.2")
set(DATE_VERSION "3.0.6")
set(PROCESS_VERSION "3.0.2")
set(CONSOLE_VERSION "1.0.1")
set(PORTALS_VERSION "0.18.0")
set(BITS_VERSION "1.0.0")
set(RANGE_VERSION "0.12")
set(DOCTEST_VERSION "2.5.3")
set(GLFW_VERSION "3.5.1")
set(IMGUI_VERSION "1.93.1")
set(IMPLOT_VERSION "1.1")
set(CPM_CMAKE_VERSION "v0.40.2")
set(CONFIG_VERSION "1.0.3")

# SHA-256 of the downloaded archives (URL_HASH): a changed or substituted archive fails the configuration.
set(FMTLIB_SHA256 "870a49acec5bcdab236aeea834ebd7f0b8548a7d8cea33c996b6873a37f2d50c")
set(BOOST_SHA256 "86e28244650fe9204838a7e74fd08e3a31ba4913cafe9cd9e4da30fa192646e5")
set(GLFW_SHA256 "e9a80355e8a0c59b15ae8576c2c3aeae792c2b1082ec426dc93bde70d5017fda")
set(IMGUI_SHA256 "46995be2b3185c6132491673635945b0b18b22a4d28f31ef0e6f331ac165a267")
set(IMPLOT_SHA256 "4eb45050f0cd47fc04037b5e32cad447b0aef4b10b2ffd4b25f4ec31ef0b6a92")
# The Graal Native SDK archives of the releases page by platform, for DXFEED_GRAAL_NATIVE_SDK_SHA256_VERSION only.
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_VERSION "4.0.0")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_amd64-linux "e06410baf4a7ccf3c7993067848b8b4976f3dc2700c9c6cfe9a358787657b702")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_amd64-linux-debug "dbdfd8db888c4ab7fee495f0b7a764bba47232a182a5dbf5d13877231d799bdc")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_aarch64-linux "1987ac4c71b91910f9ab87443634549afc4c964e93f96c599ec9d7307a2d7621")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_aarch64-linux-debug "22a25e11fd7bebb330cd5fbc3809d32b6bd66bcde4efeb37c4736236b0a6dc8a")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_amd64-windows "1645a09b76273ed9948ab77d43986eecec86071827bc430d42eb5f5e3610eeb7")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_amd64-windows-debug "63867dd2d3ccc4751f4d91c17c9c9f68474d9ca3b6994a1338a18cb2d77765e7")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_amd64-windows-static-crt "30e7f031944fff0799490c226a0a831b96171764f18ae69b3decbf27232de905")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_amd64-windows-debug-static-crt "c024aa74dd66050d67bc71d4a02f835dc3a337a504b37015bf96eca4225c2161")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_amd64-windows-static-lib "5d04cb74f7bcb8a675532f574e402cb13e4f1ba1086c9b1c6fa3f25f2c611b8f")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_amd64-windows-debug-static-lib "3bc495345871d400dc87295d49128c01b60c9648e9bf00ed268cd68c4f0356bb")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_aarch64-osx "3793e021fff0c2e4872c3b4a0205ef6335c8cdc1dff52a39eca66848efc8ea1b")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_aarch64-ios "9857265b9191c3e21abdba48ba5453fd9127ee33d2134da99d97169979eb7702")
# The variants of the SDK (DXFCXX_GRAAL_NATIVE_SDK_VARIANT), for DXFEED_GRAAL_NATIVE_SDK_SHA256_VERSION only.
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_amd64-linux-oracle "6e44a8c3b8fd6065490fde8acbfe7c1dc19af4abf1abf24788192e084f347e2b")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_amd64-linux-oracle-g1 "2e53819d760ebd44d20f31e1697697350ec512b9f7b713a3e9b0a1417d307d1d")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_aarch64-linux-oracle "4c7678628ad2ac1c0d538146cbe3ca4776fbf6f3e02e2fd8578ede23d3b1303b")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_aarch64-linux-oracle-g1 "0f9411cf98cc68896437bfec8166af8d7b29814e914105a00dd5b82e8cf77693")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_amd64-windows-oracle "5c44eddc0cba1233b3ab98b2f5be5f03668b598a83405944422fc0ceb2559f51")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_aarch64-osx-oracle "53320babe0a1abcbef54ead485ea2effdfe5e84f43d48851adc90acdf9d09415")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_aarch64-osx-oracle-g1 "84c35bc327db47fb15237201d79f3ef58eff96138c14cbe0887517514199cb10")

include(cmake/third_party/CPM.cmake-${CPM_CMAKE_VERSION}/CPM.cmake)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_EXTENSIONS OFF)

# CMAKE_INSTALL_LIBDIR and the others: the RPATH below and the install rules use them.
include(GNUInstallDirs)

if (NOT DEFINED DXFCXX_IS_ROOT_PROJECT)
    if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
        set(DXFCXX_IS_ROOT_PROJECT ON)
        message(STATUS "CMake version: ${CMAKE_VERSION}")
    else ()
        set(DXFCXX_IS_ROOT_PROJECT OFF)
    endif ()
endif ()

option(DXFCXX_BUILD_UNIT_TESTS "Build tests" ${DXFCXX_IS_ROOT_PROJECT})
option(DXFCXX_BUILD_BENCHMARKS "Build benchmarks" OFF)
option(DXFCXX_BUILD_FUZZERS "Build the libFuzzer targets in fuzz/ (Clang only; instruments the static library for coverage)" OFF)
option(DXFCXX_DYNAMICALLY_LINK_UNIT_TESTS "Dynamically link unit tests" OFF)
option(DXFCXX_ENABLE_NETWORK_TESTS "Build the unit tests that connect to a local QDS server with a test tape (CTest label: network; on Linux CTest starts the server with the Tools)" OFF)
set(DXFCXX_NETWORK_TEST_PORT "17300" CACHE STRING "The port of the local server of the network tests")
set(DXFCXX_NETTEST_KIT_DIR "" CACHE PATH "Overrides the directory of the NetTest kit (cli-vectors.json, pool-vectors.json, nettest-summary.schema.json) of the tests; empty: the kit of the Graal Native SDK archive")
option(DXFCXX_BUILD_SAMPLES "Build samples" ${DXFCXX_IS_ROOT_PROJECT})
option(DXFCXX_DYNAMICALLY_LINK_SAMPLES "Dynamically link samples" OFF)
set(DXFCXX_BUILD_UI_SAMPLES "AUTO" CACHE STRING "Build the UI samples (Dear ImGui, GLFW, OpenGL): AUTO when their dependencies are found, ON (fail without them) or OFF")
set_property(CACHE DXFCXX_BUILD_UI_SAMPLES PROPERTY STRINGS AUTO ON OFF)
option(DXFCXX_SAMPLE_GLFW_BUILD_WAYLAND "Require the GLFW Wayland backend of the UI samples (it is built whenever found)" OFF)
option(DXFCXX_BUILD_TOOLS "Build tools" ${DXFCXX_IS_ROOT_PROJECT})
option(DXFCXX_DYNAMICALLY_LINK_TOOLS "Dynamically link tools" OFF)
option(DXFCXX_EXPORT_INTERNALS "Export the internal classes of the library (DXFCPP_INTERNAL_EXPORT) from the shared library for the tests and the Tools of the build tree; ON with DXFCXX_DYNAMICALLY_LINK_UNIT_TESTS or DXFCXX_DYNAMICALLY_LINK_TOOLS" OFF)
if ((DXFCXX_BUILD_UNIT_TESTS AND DXFCXX_DYNAMICALLY_LINK_UNIT_TESTS) OR (DXFCXX_BUILD_TOOLS AND DXFCXX_DYNAMICALLY_LINK_TOOLS))
    set(DXFCXX_EXPORT_INTERNALS ON)
endif ()
option(DXFCXX_BUILD_DOC "Build documentation" ${DXFCXX_IS_ROOT_PROJECT})
# A project that adds this one as a subproject (add_subdirectory, FetchContent) installs only what it chooses to.
option(DXFCXX_INSTALL "Prepare install" ${DXFCXX_IS_ROOT_PROJECT})
option(DXFCXX_INSTALL_LIB "Prepare install the libraries" ON)
option(DXFCXX_INSTALL_SAMPLES "Prepare install the samples" ${DXFCXX_IS_ROOT_PROJECT})
option(DXFCXX_INSTALL_TOOLS "Prepare install the tools" ${DXFCXX_IS_ROOT_PROJECT})

# The static-mt Full Source Bundle has only the Graal Native SDK with the static C runtime, so it builds with the static
# runtime by default. The platform is not detected yet, hence the literal Windows directory names (see the SDK selection).
set(DXFCXX_LINK_STATIC_RUNTIME_DEFAULT OFF)

if (WIN32
        AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/graal-native-sdk-${DXFEED_GRAAL_NATIVE_SDK_VERSION}-amd64-windows-static-crt/CMakeLists.txt"
        AND NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/graal-native-sdk-${DXFEED_GRAAL_NATIVE_SDK_VERSION}-amd64-windows/CMakeLists.txt")
    set(DXFCXX_LINK_STATIC_RUNTIME_DEFAULT ON)
endif ()

option(DXFCXX_LINK_STATIC_RUNTIME "Compile and link with -MT/-MTd or equivalent flag(s) to use a multi-threaded statically-linked runtime library. Visual Studio only." ${DXFCXX_LINK_STATIC_RUNTIME_DEFAULT})
option(DXFCXX_NODEFAULTLIB "Ignore libcmt/libcmtd/msvcrt/msvcrtd. Use if DXFCXX_LINK_STATIC_RUNTIME == ON." ${DXFCXX_LINK_STATIC_RUNTIME})

option(DXFCXX_ENABLE_METRICS "Enable metrics collection" OFF)

option(DXFCXX_USE_DXFEED_GRAAL_NATIVE_SDK_GITHUB "" ON)
set(DXFEED_GRAAL_NATIVE_SDK_BASE_URL "https://github.com/dxFeed/dxfeed-graal-native-sdk/releases/download/" CACHE STRING "")
option(DXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK "Use the Debug build of the Graal Native SDK (the -debug archive)" OFF)
set(DXFCXX_GRAAL_NATIVE_SDK_VARIANT "ce" CACHE STRING "The variant of the Graal Native SDK: ce (the regular archive), oracle (the -oracle archive, built by Oracle GraalVM) or oracle-g1 (-oracle-g1, the same with the G1 garbage collector; not on Windows)")
set_property(CACHE DXFCXX_GRAAL_NATIVE_SDK_VARIANT PROPERTY STRINGS ce oracle oracle-g1)

option(DXFCXX_USE_DXFG_STUB "Use dxFeed Graal SDK stub" OFF)
set(DXFG_STUB_REPO "https://github.com/ttldtor/DxFeedGraalNativeSdkStub" CACHE STRING "")

set(DXFG_LOCAL_ARCHIVE_PATH "" CACHE STRING "")

# The switches of the builds by package managers (vcpkg, Conan), which have no network and bring the dependencies
# themselves. Both are OFF by default: the build then gets everything itself, as before.
# - The installed SDK: the Graal Native SDK comes from its CMake package (find_package(dxfeed-graal-native-sdk)), not
#   from a download or from third_party. The package of the C++ API then depends on the package of the SDK, and the
#   SDK library is not installed with the C++ API.
# - The system dependencies: the dependencies of the library (fmt, utfcpp, date, range-v3, config, bits) come from
#   find_package, never from third_party, FetchContent or CPM. Process and Console of the Tools (DXFCXX_BUILD_TOOLS) are
#   not covered: the Tools and the samples are not part of such builds (their dependencies come as before).
option(DXFCXX_USE_INSTALLED_DXFEED_GRAAL_NATIVE_SDK "Use the Graal Native SDK from its installed CMake package (find_package(dxfeed-graal-native-sdk)) instead of downloading it" OFF)
option(DXFCXX_USE_SYSTEM_DEPENDENCIES "Take the dependencies of the library (fmt, utfcpp, date, range-v3, config, bits) from find_package instead of third_party and downloads" OFF)

# The libraries a build makes and installs. All are ON by default, as before; a package manager builds one kind of
# library (shared or static), with or without the C API. A library that is OFF is not built by default and not
# installed, and the CMake package has no target of it; the tests, samples and Tools of the build tree still build the
# libraries they link. The shared library of the C API is built on the static C++ library, which is then built too.
option(DXFCXX_BUILD_SHARED_LIBRARY "Build and install the shared library (dxfcxx::dxfcxx, and dxfcxx::dxfc with DXFCXX_BUILD_C_API)" ON)
option(DXFCXX_BUILD_STATIC_LIBRARY "Build and install the static library (dxfcxx::static, and dxfcxx::dxfc_static with DXFCXX_BUILD_C_API)" ON)
option(DXFCXX_BUILD_C_API "Build and install the C API (dxfcxx::dxfc, dxfcxx::dxfc_static) of the kinds of DXFCXX_BUILD_SHARED_LIBRARY and DXFCXX_BUILD_STATIC_LIBRARY" ON)
set(DXFCXX_INSTALL_DOCDIR "." CACHE STRING "The directory of the installed documents and licenses (README.md, LICENSE, ...), relative to the install prefix")

if (NOT DXFCXX_BUILD_SHARED_LIBRARY AND NOT DXFCXX_BUILD_STATIC_LIBRARY)
    message(FATAL_ERROR "DXFCXX_BUILD_SHARED_LIBRARY and DXFCXX_BUILD_STATIC_LIBRARY are both OFF: turn on at least one of them")
endif ()

option(DXFCXX_ENABLE_ASAN "Enable AddressSanitizer for the library and all its consumers" OFF)
option(DXFCXX_ENABLE_UBSAN "Enable UndefinedBehaviorSanitizer (can be combined with ASan; not supported by MSVC)" OFF)
option(DXFCXX_ENABLE_TSAN "Enable ThreadSanitizer (cannot be combined with ASan; not supported by MSVC)" OFF)
option(DXFCXX_USE_PRECOMPILED_HEADERS "Use precompiled headers" ON)
option(DXFCXX_BUILD_HEADER_CHECK "Compile every public header on its own to check that it is self-contained" OFF)

option(DXFCXX_FEATURE_STACKTRACE "Allow capturing stacktraces using boost::stacktrace" OFF)

# https://developercommunity.visualstudio.com/t/Invalid-code-generation-in-release-1940/10678572?sort=newest&viewtype=all
# https://github.com/microsoft/STL/wiki/VS-2022-Changelog#vs-2022-1710
# https://github.com/microsoft/STL/pull/3824
# https://github.com/actions/runner-images/issues/10004
option(DXFCXX_MSVC_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR "Enable _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR workaround for old MSVC runtimes" OFF)


option(DXFCXX_TRACING "Enable tracing" OFF)
option(DXFCXX_LIST_TRACING "Enable list tracing" OFF)
option(DXFCXX_ISOLATES_TRACING "Enable isolates tracing" OFF)

include(FetchContent)

set(FETCHCONTENT_QUIET FALSE)

set(DXFCXX_GRAAL_TARGET_PLATFORM "unknown-unknown" CACHE STRING "")
set(DXFCXX_TARGET_PLATFORM "unknown-unknown" CACHE STRING "")
set(DXFCXX_TARGET_OS "unknown" CACHE STRING "")
set(DXFCXX_GRAAL_TARGET_OS "unknown" CACHE STRING "")
set(DXFCXX_TARGET_CPU "unknown" CACHE STRING "")
set(DXFCXX_GRAAL_TARGET_CPU "unknown" CACHE STRING "")

include(cmake/ParseAndDetectPlatforms.cmake)
include(cmake/LinkStacktrace.cmake)
include(cmake/Sanitizers.cmake)
include(cmake/Hardening.cmake)
include(cmake/CopyRuntime.cmake)
include(cmake/SetupStaticRuntimeMSVC.cmake)

# The find_dependency lines of the installed package (cmake/dxFeedGraalCxxApiConfig.cmake.in) for what the build took
# from find_package: the Graal Native SDK, and the compiled fmt of a system build.
set(DXFCXX_PACKAGE_FIND_DEPENDENCIES "")

if (DXFCXX_USE_INSTALLED_DXFEED_GRAAL_NATIVE_SDK)
    # What selects or downloads an SDK contradicts the package, whose choice is the package manager's.
    if (NOT DXFG_LOCAL_ARCHIVE_PATH STREQUAL "" OR DXFCXX_USE_DXFG_STUB OR DEFINED ENV{DXFEED_GRAAL_NATIVE_SDK_URL})
        message(FATAL_ERROR "DXFCXX_USE_INSTALLED_DXFEED_GRAAL_NATIVE_SDK=ON does not combine with DXFG_LOCAL_ARCHIVE_PATH, DXFCXX_USE_DXFG_STUB=ON or the DXFEED_GRAAL_NATIVE_SDK_URL environment variable: they give another SDK.")
    endif ()

    if (DXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK OR NOT DXFCXX_GRAAL_NATIVE_SDK_VARIANT STREQUAL "ce")
        message(FATAL_ERROR "DXFCXX_USE_INSTALLED_DXFEED_GRAAL_NATIVE_SDK=ON does not combine with DXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK=ON or DXFCXX_GRAAL_NATIVE_SDK_VARIANT other than ce: the installed package is the SDK of the build.")
    endif ()

    # Without the version first: a package that is too old gets its own message here, not the one about a "compatible"
    # configuration file that find_package gives.
    find_package(dxfeed-graal-native-sdk CONFIG QUIET)

    if (dxfeed-graal-native-sdk_FOUND AND dxfeed-graal-native-sdk_VERSION VERSION_LESS DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION)
        message(FATAL_ERROR "The dxFeed Graal C++ API needs the Graal Native SDK ${DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION} or newer, the installed package dxfeed-graal-native-sdk is ${dxfeed-graal-native-sdk_VERSION} (${dxfeed-graal-native-sdk_DIR})")
    endif ()

    # The same version is the dependency of the installed package of the C++ API (dxFeedGraalCxxApiConfig.cmake.in);
    # the major version of the SDK package is the one of the minimum.
    find_package(dxfeed-graal-native-sdk ${DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION} CONFIG REQUIRED)

    if (NOT TARGET DxFeedGraalNativeSdk)
        message(FATAL_ERROR "The package dxfeed-graal-native-sdk (${dxfeed-graal-native-sdk_DIR}) has no target DxFeedGraalNativeSdk")
    endif ()

    message(STATUS "Graal Native SDK: the installed package ${dxfeed-graal-native-sdk_VERSION} (${dxfeed-graal-native-sdk_DIR})")

    # The tests, the samples and the tools get the SDK library next to them from the file of its target. The target of
    # a package may be an interface target without a file of its own (CMakeDeps of Conan); the environment of the
    # package manager finds the library at run time then, and only the libraries of the API are built.
    get_target_property(DXFCXX_GRAAL_TARGET_TYPE DxFeedGraalNativeSdk TYPE)

    if (DXFCXX_GRAAL_TARGET_TYPE STREQUAL "INTERFACE_LIBRARY")
        foreach (option DXFCXX_BUILD_UNIT_TESTS DXFCXX_BUILD_FUZZERS DXFCXX_BUILD_SAMPLES DXFCXX_BUILD_TOOLS)
            if (${option})
                message(FATAL_ERROR "${option}=ON needs the file of the SDK library, and the target DxFeedGraalNativeSdk of the package dxfeed-graal-native-sdk (${dxfeed-graal-native-sdk_DIR}) is an interface target without one: set ${option}=OFF")
            endif ()
        endforeach ()
    endif ()
    # The package does not say which SDK it holds.
    set(DXFCXX_GRAAL_NATIVE_SDK_PACKAGE_VARIANT custom)
    string(APPEND DXFCXX_PACKAGE_FIND_DEPENDENCIES "\n# The Graal Native SDK of the build is the one of its own package; its target comes from there.\n"
            "find_dependency(dxfeed-graal-native-sdk ${DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION} CONFIG)\n")
else ()
# From here to the end of this branch (the matching endif is below): the SDK is selected, downloaded or taken from
# third_party. Not indented to keep the history of the lines.

# The install rule of the SDK library (an option of its CMakeLists.txt); the packages of the samples and the tools need
# the library too.
set(GRAAL_NATIVE_SDK_INSTALL ${DXFCXX_INSTALL})

# The Graal Native SDK archive that the options select, named as on the releases page: the platform, -debug, and on
# Windows with the static runtime the SDK DLL with the static C runtime (-static-crt) and the static library of the SDK
# (-static-lib) that is only installed (both archives define the target DxFeedGraalNativeSdk).
set(DXFEED_GRAAL_NATIVE_SDK_ARCHIVE ${DXFCXX_GRAAL_TARGET_PLATFORM})

if (DXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK)
    set(DXFEED_GRAAL_NATIVE_SDK_ARCHIVE ${DXFEED_GRAAL_NATIVE_SDK_ARCHIVE}-debug)
endif ()

# The variants of the SDK are released for these platforms only, without -debug, -static-crt and -static-lib.
set(DXFCXX_GRAAL_NATIVE_SDK_VARIANTS ce oracle oracle-g1)
set(DXFCXX_GRAAL_NATIVE_SDK_VARIANT_PLATFORMS_oracle amd64-linux aarch64-linux amd64-windows aarch64-osx)
set(DXFCXX_GRAAL_NATIVE_SDK_VARIANT_PLATFORMS_oracle_g1 amd64-linux aarch64-linux aarch64-osx)

# DXFG_LOCAL_ARCHIVE_PATH, the stub and the DXFEED_GRAAL_NATIVE_SDK_URL environment variable give the SDK themselves
# (outside a Full Source Bundle): the variant is ignored then.
if (NOT DXFG_LOCAL_ARCHIVE_PATH STREQUAL "" OR DXFCXX_USE_DXFG_STUB OR DEFINED ENV{DXFEED_GRAAL_NATIVE_SDK_URL})
    set(DXFCXX_GRAAL_NATIVE_SDK_OVERRIDDEN ON)
else ()
    set(DXFCXX_GRAAL_NATIVE_SDK_OVERRIDDEN OFF)
endif ()

if (NOT DXFCXX_GRAAL_NATIVE_SDK_OVERRIDDEN AND (DXFCXX_GRAAL_TARGET_PLATFORM MATCHES "^(x86_64|amd64)-osx$"
        OR (APPLE AND CMAKE_OSX_ARCHITECTURES MATCHES "x86_64")))
    message(FATAL_ERROR "The Graal Native SDK has no library for macOS x64 (Intel Macs) since 4.0.0. The last version with it is the SDK 3.21, and the last version of the dxFeed Graal C++ API that supports it is 9.3.")
endif ()

if (NOT DXFCXX_GRAAL_NATIVE_SDK_VARIANT IN_LIST DXFCXX_GRAAL_NATIVE_SDK_VARIANTS)
    message(FATAL_ERROR "Unknown DXFCXX_GRAAL_NATIVE_SDK_VARIANT=${DXFCXX_GRAAL_NATIVE_SDK_VARIANT}: use ce, oracle or oracle-g1.")
endif ()

if (NOT DXFCXX_GRAAL_NATIVE_SDK_VARIANT STREQUAL "ce")
    string(REPLACE "-" "_" DXFCXX_GRAAL_NATIVE_SDK_VARIANT_KEY "${DXFCXX_GRAAL_NATIVE_SDK_VARIANT}")
    set(DXFCXX_GRAAL_NATIVE_SDK_VARIANT_PLATFORMS ${DXFCXX_GRAAL_NATIVE_SDK_VARIANT_PLATFORMS_${DXFCXX_GRAAL_NATIVE_SDK_VARIANT_KEY}})
    list(JOIN DXFCXX_GRAAL_NATIVE_SDK_VARIANT_PLATFORMS ", " DXFCXX_GRAAL_NATIVE_SDK_VARIANT_PLATFORMS_TEXT)
    set(DXFCXX_GRAAL_NATIVE_SDK_VARIANT_SUPPORTED "The -${DXFCXX_GRAAL_NATIVE_SDK_VARIANT} archives of the Graal Native SDK are released for ${DXFCXX_GRAAL_NATIVE_SDK_VARIANT_PLATFORMS_TEXT}, without the Debug SDK and, on Windows, only with the dynamic C runtime (DXFCXX_LINK_STATIC_RUNTIME=OFF).")

    if (NOT DXFCXX_GRAAL_NATIVE_SDK_VARIANT_PLATFORMS)
        message(FATAL_ERROR "No platform list DXFCXX_GRAAL_NATIVE_SDK_VARIANT_PLATFORMS_${DXFCXX_GRAAL_NATIVE_SDK_VARIANT_KEY} for DXFCXX_GRAAL_NATIVE_SDK_VARIANT=${DXFCXX_GRAAL_NATIVE_SDK_VARIANT}.")
    endif ()

    # An override takes the SDK from elsewhere; with a Full Source Bundle, the bundle check below reports the variant.
    if (NOT DXFCXX_GRAAL_NATIVE_SDK_OVERRIDDEN)
        if (NOT DXFCXX_GRAAL_TARGET_PLATFORM IN_LIST DXFCXX_GRAAL_NATIVE_SDK_VARIANT_PLATFORMS)
            message(FATAL_ERROR "DXFCXX_GRAAL_NATIVE_SDK_VARIANT=${DXFCXX_GRAAL_NATIVE_SDK_VARIANT} is not available for ${DXFCXX_GRAAL_TARGET_PLATFORM}. ${DXFCXX_GRAAL_NATIVE_SDK_VARIANT_SUPPORTED}")
        endif ()

        if (DXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK)
            message(FATAL_ERROR "DXFCXX_GRAAL_NATIVE_SDK_VARIANT=${DXFCXX_GRAAL_NATIVE_SDK_VARIANT} does not combine with DXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK=ON. ${DXFCXX_GRAAL_NATIVE_SDK_VARIANT_SUPPORTED}")
        endif ()

        if (WIN32 AND DXFCXX_LINK_STATIC_RUNTIME)
            message(FATAL_ERROR "DXFCXX_GRAAL_NATIVE_SDK_VARIANT=${DXFCXX_GRAAL_NATIVE_SDK_VARIANT} does not combine with DXFCXX_LINK_STATIC_RUNTIME=ON. ${DXFCXX_GRAAL_NATIVE_SDK_VARIANT_SUPPORTED}")
        endif ()
    endif ()

    set(DXFEED_GRAAL_NATIVE_SDK_ARCHIVE ${DXFEED_GRAAL_NATIVE_SDK_ARCHIVE}-${DXFCXX_GRAAL_NATIVE_SDK_VARIANT})
endif ()

# The variant that the installed package reports: custom when an override (below) gives another archive.
set(DXFCXX_GRAAL_NATIVE_SDK_PACKAGE_VARIANT ${DXFCXX_GRAAL_NATIVE_SDK_VARIANT})

if (WIN32 AND DXFCXX_LINK_STATIC_RUNTIME)
    set(DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_ARCHIVE ${DXFEED_GRAAL_NATIVE_SDK_ARCHIVE}-static-lib)
    set(DXFEED_GRAAL_NATIVE_SDK_ARCHIVE ${DXFEED_GRAAL_NATIVE_SDK_ARCHIVE}-static-crt)
endif ()

# The Full Source Bundles have the SDK archives unpacked into third_party/graal-native-sdk-<version>-<archive>. If there
# is one for the platform, the archive that the options select must be there too.
set(DXFCXX_BUNDLED_SDK_NAME_PREFIX "graal-native-sdk-${DXFEED_GRAAL_NATIVE_SDK_VERSION}-")
set(DXFCXX_BUNDLED_SDK_PREFIX "third_party/${DXFCXX_BUNDLED_SDK_NAME_PREFIX}")
file(GLOB DXFCXX_BUNDLED_SDK_FILES RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/third_party" LIST_DIRECTORIES false
        "${CMAKE_CURRENT_SOURCE_DIR}/${DXFCXX_BUNDLED_SDK_PREFIX}${DXFCXX_GRAAL_TARGET_PLATFORM}*/CMakeLists.txt")

if (DXFCXX_BUNDLED_SDK_FILES)
    set(DXFCXX_BUNDLED_SDK_MISSING "")

    if (NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${DXFCXX_BUNDLED_SDK_PREFIX}${DXFEED_GRAAL_NATIVE_SDK_ARCHIVE}/CMakeLists.txt")
        list(APPEND DXFCXX_BUNDLED_SDK_MISSING ${DXFEED_GRAAL_NATIVE_SDK_ARCHIVE})
    endif ()

    if (DEFINED DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_ARCHIVE AND NOT EXISTS
            "${CMAKE_CURRENT_SOURCE_DIR}/${DXFCXX_BUNDLED_SDK_PREFIX}${DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_ARCHIVE}/DxFeedGraalNativeSdk_static.lib")
        list(APPEND DXFCXX_BUNDLED_SDK_MISSING ${DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_ARCHIVE})
    endif ()

    if (DXFCXX_BUNDLED_SDK_MISSING)
        set(DXFCXX_BUNDLED_SDK_ARCHIVES "")

        # graal-native-sdk-<version>-<archive>/CMakeLists.txt -> <archive>
        foreach (DXFCXX_BUNDLED_SDK_FILE IN LISTS DXFCXX_BUNDLED_SDK_FILES)
            string(REPLACE "${DXFCXX_BUNDLED_SDK_NAME_PREFIX}" "" DXFCXX_BUNDLED_SDK_FILE "${DXFCXX_BUNDLED_SDK_FILE}")
            string(REPLACE "/CMakeLists.txt" "" DXFCXX_BUNDLED_SDK_FILE "${DXFCXX_BUNDLED_SDK_FILE}")
            list(APPEND DXFCXX_BUNDLED_SDK_ARCHIVES ${DXFCXX_BUNDLED_SDK_FILE})
        endforeach ()

        list(SORT DXFCXX_BUNDLED_SDK_ARCHIVES)
        list(JOIN DXFCXX_BUNDLED_SDK_ARCHIVES ", " DXFCXX_BUNDLED_SDK_ARCHIVES_TEXT)
        list(JOIN DXFCXX_BUNDLED_SDK_MISSING " and " DXFCXX_BUNDLED_SDK_MISSING_TEXT)
        if (DXFCXX_GRAAL_NATIVE_SDK_VARIANT STREQUAL "ce")
            set(DXFCXX_BUNDLED_SDK_OPTIONS_TEXT "DXFCXX_LINK_STATIC_RUNTIME=${DXFCXX_LINK_STATIC_RUNTIME} and DXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK=${DXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK}")
        else ()
            set(DXFCXX_BUNDLED_SDK_OPTIONS_TEXT "DXFCXX_LINK_STATIC_RUNTIME=${DXFCXX_LINK_STATIC_RUNTIME}, DXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK=${DXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK} and DXFCXX_GRAAL_NATIVE_SDK_VARIANT=${DXFCXX_GRAAL_NATIVE_SDK_VARIANT}")
        endif ()

        set(DXFCXX_BUNDLED_SDK_ERROR "third_party has the Graal Native SDK ${DXFEED_GRAAL_NATIVE_SDK_VERSION} ${DXFCXX_BUNDLED_SDK_ARCHIVES_TEXT}, but not ${DXFCXX_BUNDLED_SDK_MISSING_TEXT} that ${DXFCXX_BUNDLED_SDK_OPTIONS_TEXT} select.")

        if (NOT DXFCXX_GRAAL_NATIVE_SDK_VARIANT STREQUAL "ce")
            string(APPEND DXFCXX_BUNDLED_SDK_ERROR " The Full Source Bundles have the regular (ce) SDK only, and they take precedence over DXFG_LOCAL_ARCHIVE_PATH: for the ${DXFCXX_GRAAL_NATIVE_SDK_VARIANT} variant, build from a source tree without third_party/${DXFCXX_BUNDLED_SDK_NAME_PREFIX}* (online, or with DXFG_LOCAL_ARCHIVE_PATH), or set DXFCXX_GRAAL_NATIVE_SDK_VARIANT=ce.")
        elseif (WIN32 AND DXFCXX_LINK_STATIC_RUNTIME)
            string(APPEND DXFCXX_BUNDLED_SDK_ERROR " The SDK with the static C runtime is in the *-Full-Source-Bundle-static-mt.zip bundle. To build from *-Full-Source-Bundle.zip, set DXFCXX_LINK_STATIC_RUNTIME=OFF.")
        elseif (WIN32)
            string(APPEND DXFCXX_BUNDLED_SDK_ERROR " The SDK with the dynamic C runtime is in the *-Full-Source-Bundle.zip bundle. To build from *-Full-Source-Bundle-static-mt.zip, set DXFCXX_LINK_STATIC_RUNTIME=ON (its default).")
        endif ()

        message(FATAL_ERROR "${DXFCXX_BUNDLED_SDK_ERROR}")
    endif ()

    message(STATUS "Graal Native SDK: ${DXFCXX_BUNDLED_SDK_PREFIX}${DXFEED_GRAAL_NATIVE_SDK_ARCHIVE}")
    add_subdirectory(${DXFCXX_BUNDLED_SDK_PREFIX}${DXFEED_GRAAL_NATIVE_SDK_ARCHIVE})

    if (DEFINED DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_ARCHIVE)
        message(STATUS "Graal Native SDK static library: ${DXFCXX_BUNDLED_SDK_PREFIX}${DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_ARCHIVE}")
        set(DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/${DXFCXX_BUNDLED_SDK_PREFIX}${DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_ARCHIVE}")
    endif ()
else ()
    if (DXFCXX_GRAAL_NATIVE_SDK_OVERRIDDEN)
        set(DXFCXX_GRAAL_NATIVE_SDK_PACKAGE_VARIANT custom)

        if (NOT DXFCXX_GRAAL_NATIVE_SDK_VARIANT STREQUAL "ce")
            message(STATUS "Graal Native SDK: DXFCXX_GRAAL_NATIVE_SDK_VARIANT=${DXFCXX_GRAAL_NATIVE_SDK_VARIANT} is ignored, DXFG_LOCAL_ARCHIVE_PATH, DXFCXX_USE_DXFG_STUB or the DXFEED_GRAAL_NATIVE_SDK_URL environment variable gives the SDK")
        endif ()
    endif ()

    if (NOT DXFG_LOCAL_ARCHIVE_PATH STREQUAL "")
        FetchContent_Declare(DxFeedGraalNativeSdk
                URL "${DXFG_LOCAL_ARCHIVE_PATH}"
        )
    else ()
        if (DXFCXX_USE_DXFG_STUB)
            FetchContent_Declare(
                    DxFeedGraalNativeSdk
                    GIT_REPOSITORY "${DXFG_STUB_REPO}.git" GIT_TAG "v${DXFEED_GRAAL_NATIVE_SDK_VERSION}"
                    USES_TERMINAL_DOWNLOAD TRUE
                    GIT_PROGRESS TRUE
                    DOWNLOAD_NO_EXTRACT FALSE
            )
        else ()
            if (DEFINED ENV{DXFEED_GRAAL_NATIVE_SDK_URL})
                FetchContent_Declare(
                        DxFeedGraalNativeSdk
                        URL $ENV{DXFEED_GRAAL_NATIVE_SDK_URL}
                        USES_TERMINAL_DOWNLOAD TRUE
                        GIT_PROGRESS TRUE
                        DOWNLOAD_NO_EXTRACT FALSE
                )
            else ()
                if (DXFCXX_USE_DXFEED_GRAAL_NATIVE_SDK_GITHUB)
                    set(DXFEED_GRAAL_NATIVE_SDK_URL "${DXFEED_GRAAL_NATIVE_SDK_BASE_URL}v${DXFEED_GRAAL_NATIVE_SDK_VERSION}/graal-native-sdk-${DXFEED_GRAAL_NATIVE_SDK_VERSION}")
                endif ()

                # The platforms that have Graal Native SDK archives on the releases page.
                set(DXFCXX_GRAAL_SUPPORTED_PLATFORMS amd64-linux aarch64-linux amd64-windows aarch64-osx aarch64-ios)
                set(DXFCXX_GRAAL_SUPPORTED_DEBUG_PLATFORMS amd64-linux aarch64-linux amd64-windows)

                if (DXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK)
                    set(DXFCXX_GRAAL_SUPPORTED_PLATFORMS ${DXFCXX_GRAAL_SUPPORTED_DEBUG_PLATFORMS})
                endif ()

                if (NOT DXFCXX_GRAAL_TARGET_PLATFORM IN_LIST DXFCXX_GRAAL_SUPPORTED_PLATFORMS)
                    list(JOIN DXFCXX_GRAAL_SUPPORTED_PLATFORMS ", " DXFCXX_GRAAL_SUPPORTED_PLATFORMS_TEXT)
                    message(FATAL_ERROR "Unsupported platform ${DXFCXX_GRAAL_TARGET_PLATFORM}: the Graal Native SDK archives are built for ${DXFCXX_GRAAL_SUPPORTED_PLATFORMS_TEXT}. To use another build, set DXFG_LOCAL_ARCHIVE_PATH or the DXFEED_GRAAL_NATIVE_SDK_URL environment variable.")
                endif ()

                set(DXFEED_GRAAL_NATIVE_SDK_ARCHIVE_URL_PREFIX ${DXFEED_GRAAL_NATIVE_SDK_URL})
                set(DXFEED_GRAAL_NATIVE_SDK_URL ${DXFEED_GRAAL_NATIVE_SDK_URL}-${DXFEED_GRAAL_NATIVE_SDK_ARCHIVE}.zip)
                set(DXFEED_GRAAL_NATIVE_SDK_URL_HASH "")
                set(DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_URL_HASH "")

                # A variant is downloaded only with its hash.
                if (NOT DXFCXX_GRAAL_NATIVE_SDK_VARIANT STREQUAL "ce" AND (NOT DXFEED_GRAAL_NATIVE_SDK_VERSION STREQUAL DXFEED_GRAAL_NATIVE_SDK_SHA256_VERSION
                        OR NOT DEFINED DXFEED_GRAAL_NATIVE_SDK_SHA256_${DXFEED_GRAAL_NATIVE_SDK_ARCHIVE}))
                    message(FATAL_ERROR "No SHA-256 for the Graal Native SDK ${DXFEED_GRAAL_NATIVE_SDK_VERSION} ${DXFEED_GRAAL_NATIVE_SDK_ARCHIVE} (known: ${DXFEED_GRAAL_NATIVE_SDK_SHA256_VERSION}): add DXFEED_GRAAL_NATIVE_SDK_SHA256_${DXFEED_GRAAL_NATIVE_SDK_ARCHIVE} (see DEPENDENCIES.md), or set DXFCXX_GRAAL_NATIVE_SDK_VARIANT=ce.")
                endif ()

                if (DXFEED_GRAAL_NATIVE_SDK_VERSION STREQUAL DXFEED_GRAAL_NATIVE_SDK_SHA256_VERSION)
                    set(DXFEED_GRAAL_NATIVE_SDK_URL_HASH URL_HASH SHA256=${DXFEED_GRAAL_NATIVE_SDK_SHA256_${DXFEED_GRAAL_NATIVE_SDK_ARCHIVE}})

                    if (DEFINED DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_ARCHIVE)
                        set(DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_URL_HASH URL_HASH SHA256=${DXFEED_GRAAL_NATIVE_SDK_SHA256_${DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_ARCHIVE}})
                    endif ()
                else ()
                    message(WARNING "No SHA-256 for the Graal Native SDK ${DXFEED_GRAAL_NATIVE_SDK_VERSION} (known: ${DXFEED_GRAAL_NATIVE_SDK_SHA256_VERSION}): the downloaded archive is not verified")
                endif ()

                if (DEFINED DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_ARCHIVE)
                    # SOURCE_SUBDIR without CMakeLists.txt: download and extract only.
                    FetchContent_Declare(
                            DxFeedGraalNativeSdkStaticLib
                            URL ${DXFEED_GRAAL_NATIVE_SDK_ARCHIVE_URL_PREFIX}-${DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_ARCHIVE}.zip
                            ${DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_URL_HASH}
                            SOURCE_SUBDIR no-cmake-project
                            USES_TERMINAL_DOWNLOAD TRUE
                            DOWNLOAD_NO_EXTRACT FALSE
                    )
                    FetchContent_MakeAvailable(DxFeedGraalNativeSdkStaticLib)
                    set(DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_DIR "${dxfeedgraalnativesdkstaticlib_SOURCE_DIR}")
                endif ()

                FetchContent_Declare(
                        DxFeedGraalNativeSdk
                        URL ${DXFEED_GRAAL_NATIVE_SDK_URL}
                        ${DXFEED_GRAAL_NATIVE_SDK_URL_HASH}
                        USES_TERMINAL_DOWNLOAD TRUE
                        GIT_PROGRESS TRUE
                        DOWNLOAD_NO_EXTRACT FALSE
                )
            endif ()
        endif ()
    endif ()

    FetchContent_MakeAvailable(DxFeedGraalNativeSdk)
    # DxFeedGraalNativeSdk_SOURCE_DIR
endif ()

if (WIN32 AND DXFCXX_LINK_STATIC_RUNTIME AND NOT DEFINED DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_DIR)
    message(WARNING "DXFCXX_LINK_STATIC_RUNTIME: the Graal Native SDK is taken neither from the releases page nor from the static-mt Full Source Bundle, so its C runtime and its static library are up to the given SDK")
endif ()

endif () # DXFCXX_USE_INSTALLED_DXFEED_GRAAL_NATIVE_SDK

# Process and Console are the dependencies of the Tools only.
if (DXFCXX_BUILD_TOOLS)
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/Process-${PROCESS_VERSION}/CMakeLists.txt")
        add_subdirectory(third_party/Process-${PROCESS_VERSION})
    else ()
        CPMAddPackage("gh:ttldtor/Process#v${PROCESS_VERSION}")
    endif ()

    if (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" OR (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC"))
        SetupStaticRuntimeMSVC(process ${DXFCXX_LINK_STATIC_RUNTIME} ${DXFCXX_NODEFAULTLIB})
    endif ()

    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/Console-${CONSOLE_VERSION}/CMakeLists.txt")
        add_subdirectory(third_party/Console-${CONSOLE_VERSION})
    else ()
        CPMAddPackage("gh:ttldtor/Console#v${CONSOLE_VERSION}")
    endif ()

    if (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" OR (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC"))
        SetupStaticRuntimeMSVC(console ${DXFCXX_LINK_STATIC_RUNTIME} ${DXFCXX_NODEFAULTLIB})
    endif ()
endif ()

# find_package(fmt) and find_package(Boost) of the other subprojects find the dependencies of this project only when it
# is the root one: a project that adds this one keeps its own.
if (DXFCXX_IS_ROOT_PROJECT)
    set(DXFCXX_OVERRIDE_FIND_PACKAGE OVERRIDE_FIND_PACKAGE)
else ()
    set(DXFCXX_OVERRIDE_FIND_PACKAGE "")
endif ()

# The dependencies of the library: find_package (the system ones) or third_party, FetchContent and CPM. In both cases
# the library links fmt, utfcpp and range-v3 through the targets dxfcxx_dep_* (below). DXFCXX_FMT_DEFINITIONS are the
# definitions that the fmt of the build needs: the compiled fmt of a system build needs none.
set(DXFCXX_FMT_DEFINITIONS FMT_HEADER_ONLY=1)
# The target of the compiled fmt that the installed static library links (a system build only: the other dependencies
# are header-only).
set(DXFCXX_FMT_INSTALL_TARGET "")

if (DXFCXX_USE_SYSTEM_DEPENDENCIES)
    include(cmake/SystemDependencies.cmake)
else ()
    # bits (header-only): the bit operations of the library sources, a private dependency. EXCLUDE_FROM_ALL disables its
    # own install rules: FetchContent passes it to add_subdirectory() since CMake 3.28, older versions ignore it there.
    if (NOT DEFINED FETCHCONTENT_SOURCE_DIR_BITS AND
            EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/bits-${BITS_VERSION}/CMakeLists.txt")
        set(FETCHCONTENT_SOURCE_DIR_BITS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/bits-${BITS_VERSION}")
    endif ()

    FetchContent_Declare(
            bits
            GIT_REPOSITORY https://github.com/ttldtor/bits.git
            GIT_TAG 9b59e45d2cc75303ffc4cc6d5b42363f8ab3508b # v1.0.0
            EXCLUDE_FROM_ALL
    )
    if (CMAKE_VERSION VERSION_LESS 3.28)
        FetchContent_GetProperties(bits)
        if (NOT bits_POPULATED)
            FetchContent_Populate(bits)
            add_subdirectory(${bits_SOURCE_DIR} ${bits_BINARY_DIR} EXCLUDE_FROM_ALL)
        endif ()
    else ()
        FetchContent_MakeAvailable(bits)
    endif ()

    # utfcpp (header-only) has no option for its install rules: EXCLUDE_FROM_ALL keeps them out of our packages.
    add_subdirectory(third_party/utfcpp-${UTFCPP_VERSION} EXCLUDE_FROM_ALL)

    set(FMT_INSTALL OFF)
    # Nothing here uses the C++20 module of fmt. fmt turns it on by the version of the compiler, but CMake before 4.4
    # does not support the modules of clang-cl and fails to generate the build.
    set(FMT_MODULE OFF)

    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/fmt-${FMTLIB_VERSION}/CMakeLists.txt")
        add_subdirectory(third_party/fmt-${FMTLIB_VERSION})
    else ()
        FetchContent_Declare(
                fmt
                URL https://github.com/fmtlib/fmt/releases/download/${FMTLIB_VERSION}/fmt-${FMTLIB_VERSION}.zip # downloading a zip release speeds up the download
                URL_HASH SHA256=${FMTLIB_SHA256}
                USES_TERMINAL_DOWNLOAD TRUE
                GIT_PROGRESS TRUE
                DOWNLOAD_NO_EXTRACT FALSE
                ${DXFCXX_OVERRIDE_FIND_PACKAGE}
        )
        FetchContent_MakeAvailable(fmt)
    endif ()

    if (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" OR (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC"))
        SetupStaticRuntimeMSVC(fmt ${DXFCXX_LINK_STATIC_RUNTIME} ${DXFCXX_NODEFAULTLIB})
    endif ()

    #set(BUILD_TZ_LIB ON)
    #set(USE_SYSTEM_TZ_DB ON)
    set(ENABLE_DATE_INSTALL OFF)
    add_subdirectory(third_party/date-${DATE_VERSION})
endif ()

if (DXFCXX_FEATURE_STACKTRACE)
    set(BOOST_INCLUDE_LIBRARIES stacktrace)

    if (DXFCXX_LINK_STATIC_RUNTIME AND
            (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" OR
                    (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")))
        # Not forced: a project that adds this one, or the user, may have chosen already.
        set(BOOST_RUNTIME_LINK static CACHE STRING "Boost runtime library selection for the MS ABI")
    endif ()

    # The shared library links the static libraries of Boost.Stacktrace (a backend and boost_stacktrace_dump), so they
    # are built as position-independent code, since the compiler default (PIE on most Linux distributions) does not
    # allow every relocation of a shared object, and with hidden symbols, which the library does not export.
    set(DXFCXX_BOOST_BUILD_VARIABLES
            CMAKE_POSITION_INDEPENDENT_CODE CMAKE_CXX_VISIBILITY_PRESET CMAKE_VISIBILITY_INLINES_HIDDEN)

    foreach (DXFCXX_VARIABLE IN LISTS DXFCXX_BOOST_BUILD_VARIABLES)
        if (DEFINED ${DXFCXX_VARIABLE})
            set(DXFCXX_SAVED_${DXFCXX_VARIABLE} "${${DXFCXX_VARIABLE}}")
        endif ()
    endforeach ()

    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    set(CMAKE_CXX_VISIBILITY_PRESET hidden)
    set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
    CPMAddPackage(
            NAME Boost
            VERSION ${BOOST_VERSION}
            URL https://github.com/boostorg/boost/releases/download/boost-${BOOST_VERSION}/boost-${BOOST_VERSION}-cmake.tar.xz
            URL_HASH SHA256=${BOOST_SHA256}
            OPTIONS "BOOST_ENABLE_CMAKE ON"
            USES_TERMINAL_DOWNLOAD TRUE
            GIT_PROGRESS TRUE
            ${DXFCXX_OVERRIDE_FIND_PACKAGE}
    )

    foreach (DXFCXX_VARIABLE IN LISTS DXFCXX_BOOST_BUILD_VARIABLES)
        if (DEFINED DXFCXX_SAVED_${DXFCXX_VARIABLE})
            set(${DXFCXX_VARIABLE} "${DXFCXX_SAVED_${DXFCXX_VARIABLE}}")
            unset(DXFCXX_SAVED_${DXFCXX_VARIABLE})
        else ()
            unset(${DXFCXX_VARIABLE})
        endif ()
    endforeach ()

    unset(DXFCXX_BOOST_BUILD_VARIABLES)
endif ()

if (NOT DXFCXX_USE_SYSTEM_DEPENDENCIES)
    # config (header-only) is used by the library sources only: EXCLUDE_FROM_ALL keeps its install rules (headers and
    # a CMake package config) out of the packages.
    add_subdirectory(third_party/config-${CONFIG_VERSION} EXCLUDE_FROM_ALL)
endif ()

# The dependencies of the library under the names that its link lines use. fmt, utf8cpp and range-v3 are known by
# several target names (see cmake/SystemDependencies.cmake), the build tree has its own targets for them.
add_library(dxfcxx_dep_fmt INTERFACE)
add_library(dxfcxx_dep_utf8cpp INTERFACE)
add_library(dxfcxx_dep_range_v3 INTERFACE)

if (DXFCXX_USE_SYSTEM_DEPENDENCIES)
    target_link_libraries(dxfcxx_dep_fmt INTERFACE ${DXFCXX_FMT_TARGET})
    target_link_libraries(dxfcxx_dep_utf8cpp INTERFACE ${DXFCXX_UTF8CPP_TARGET})
    target_link_libraries(dxfcxx_dep_range_v3 INTERFACE ${DXFCXX_RANGE_V3_TARGET})
else ()
    target_link_libraries(dxfcxx_dep_fmt INTERFACE fmt::fmt-header-only)
    target_link_libraries(dxfcxx_dep_utf8cpp INTERFACE utf8cpp)
    target_include_directories(dxfcxx_dep_range_v3 SYSTEM INTERFACE
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/range-v3-${RANGE_VERSION}/include")
endif ()

include(cmake/Warnings.cmake)

# The include directories of the system dependencies are system ones already.
if (DXFCXX_USE_SYSTEM_DEPENDENCIES)
    dxfcxx_system_includes(process::process console::console)
else ()
    dxfcxx_system_includes(fmt::fmt-header-only fmt::fmt utf8cpp date::date config::config bits::bits process::process
            console::console)
endif ()

if (DXFCXX_FEATURE_STACKTRACE AND DEFINED Boost_SOURCE_DIR)
    dxfcxx_system_includes_in_directory("${Boost_SOURCE_DIR}")
endif ()

set(dxFeedGraalCxxApi_Internal_Sources
        src/internal/CEntryPointErrors.cpp
        src/internal/Handler.cpp
        src/internal/Isolate.cpp
        src/internal/JavaObjectHandle.cpp
        src/internal/EventClassList.cpp
        src/internal/Common.cpp
        src/internal/Metrics.cpp
        src/internal/Platform.cpp
        src/internal/StopWatch.cpp
        src/internal/TimeFormat.cpp
        src/internal/Timer.cpp
        src/internal/context/ApiContext.cpp
)

set(dxFeedGraalCxxApi_InternalUtils_Sources
        src/internal/utils/GraalArena.cpp
        src/internal/utils/StringUtils.cpp
        src/internal/utils/JavaUtils.cpp
        src/internal/utils/CandleUtils.cpp
        src/internal/utils/EnumUtils.cpp
        src/internal/utils/CmdArgsUtils.cpp
)

set(dxFeedGraalCxxApi_InternalUtilsDebug_Sources
        src/internal/utils/debug/Debug.cpp
)

set(dxFeedGraalCxxApi_Exceptions_Sources
        src/exceptions/RuntimeException.cpp
        src/exceptions/InvalidArgumentException.cpp
        src/exceptions/GraalException.cpp
        src/exceptions/JavaException.cpp
        src/exceptions/ErrorManager.cpp
)

set(dxFeedGraalCxxApi_Executors_Sources
        src/executors/InPlaceExecutor.cpp
)

set(dxFeedGraalCxxApi_Glossary_Sources
        src/glossary/AdditionalUnderlyings.cpp
        src/glossary/CFI.cpp
        src/glossary/PriceIncrements.cpp
)

set(dxFeedGraalCxxApi_Isolated_Sources
        src/isolated/api/IsolatedDXFeed.cpp
        src/isolated/api/IsolatedDXEndpoint.cpp
        src/isolated/api/IsolatedMessageConnector.cpp
        src/isolated/api/IsolatedDXFeedSubscription.cpp
        src/isolated/api/IsolatedDXPublisher.cpp
        src/isolated/api/IsolatedDXPublisherObservableSubscription.cpp
        src/isolated/api/IsolatedSubscriptionController.cpp
        src/isolated/api/IsolatedEventQueue.cpp
        src/isolated/api/osub/IsolatedObservableSubscriptionChangeListener.cpp
        src/isolated/candlewebservice/IsolatedHistoryEndpoint.cpp
        src/isolated/auth/IsolatedAuthToken.cpp
        src/isolated/auth/IsolatedLoginHandler.cpp
        src/isolated/auth/IsolatedLoginRequest.cpp
        src/isolated/event/IsolatedEventType.cpp
        src/isolated/executors/IsolatedInPlaceExecutor.cpp
        src/isolated/glossary/IsolatedAdditionalUnderlyings.cpp
        src/isolated/glossary/IsolatedCFI.cpp
        src/isolated/glossary/IsolatedPriceIncrements.cpp
        src/isolated/internal/IsolatedString.cpp
        src/isolated/internal/IsolatedObject.cpp
        src/isolated/internal/IsolatedTimeFormat.cpp
        src/isolated/internal/IsolatedTools.cpp
        src/isolated/promise/IsolatedPromise.cpp
        src/isolated/ipf/IsolatedInstrumentProfile.cpp
        src/isolated/ipf/IsolatedInstrumentProfileReader.cpp
        src/isolated/ipf/IsolatedInstrumentProfileWriter.cpp
        src/isolated/ipf/live/IsolatedInstrumentProfileCollector.cpp
        src/isolated/ipf/live/IsolatedInstrumentProfileConnection.cpp
        src/isolated/logging/IsolatedLogging.cpp
        src/isolated/model/IsolatedTxModelListener.cpp
        src/isolated/model/IsolatedIndexedTxModel.cpp
        src/isolated/model/IsolatedIndexedEventTxModel.cpp
        src/isolated/model/IsolatedTimeSeriesTxModel.cpp
        src/isolated/model/IsolatedObservableListModel.cpp
        src/isolated/model/IsolatedOrderBookModel.cpp
        src/isolated/model/IsolatedIndexedEventModel.cpp
        src/isolated/model/IsolatedTimeSeriesEventModel.cpp
        src/isolated/ondemand/IsolatedOnDemandService.cpp
        src/isolated/orcs/IsolatedPriceLevelService.cpp
        src/isolated/util/IsolatedTimePeriod.cpp
        src/isolated/schedule/IsolatedDay.cpp
        src/isolated/schedule/IsolatedSession.cpp
        src/isolated/schedule/IsolatedSchedule.cpp
)

set(dxFeedGraalCxxApi_Api_Sources
        src/api/ConnectionError.cpp
        src/api/DXEndpoint.cpp
        src/api/DXFeed.cpp
        src/api/MessageConnectorInfo.cpp
        src/api/DXFeedSubscription.cpp
        src/api/DXPublisherObservableSubscription.cpp
        src/api/DXPublisher.cpp
        src/api/SubscriptionController.cpp
        src/api/EventQueue.cpp
)

set(dxFeedGraalCxxApi_ApiOsub_Sources
        src/api/osub/WildcardSymbol.cpp
        src/api/osub/TimeSeriesSubscriptionSymbol.cpp
        src/api/osub/IndexedEventSubscriptionSymbol.cpp
        src/api/osub/ObservableSubscriptionChangeListener.cpp
)

set(dxFeedGraalCxxApi_Auth_Sources
        src/auth/AuthToken.cpp
        src/auth/LoginHandler.cpp
        src/auth/LoginRequest.cpp
)

set(dxFeedGraalCxxApi_CandleWebService_Sources
        src/candlewebservice/HistoryEndpoint.cpp
)

set(dxFeedGraalCxxApi_Ipf_Sources
        src/ipf/InstrumentProfile.cpp
        src/ipf/InstrumentProfileType.cpp
        src/ipf/InstrumentProfileField.cpp
        src/ipf/InstrumentProfileReader.cpp
        src/ipf/InstrumentProfileWriter.cpp
        src/ipf/live/InstrumentProfileCollector.cpp
        src/ipf/live/InstrumentProfileConnection.cpp
        src/ipf/live/IterableInstrumentProfile.cpp
)

set(dxFeedGraalCxxApi_Logging_Sources
        src/logging/Logging.cpp
)

set(dxFeedGraalCxxApi_Model_Sources
        src/model/TxModelListener.cpp
        src/model/IndexedTxModel.cpp
        src/model/IndexedEventTxModel.cpp
        src/model/TimeSeriesTxModel.cpp
        src/model/MarketDepthModel.cpp
        src/model/OrderBookModel.cpp
        src/model/IndexedEventModel.cpp
        src/model/TimeSeriesEventModel.cpp
)

set(dxFeedGraalCxxApi_OnDemand_Sources
        src/ondemand/OnDemandService.cpp
)

set(dxFeedGraalCxxApi_Orcs_Sources
        src/orcs/AuthOrderSource.cpp
        src/orcs/PriceLevelChecker.cpp
        src/orcs/PriceLevelService.cpp
)

set(dxFeedGraalCxxApi_Promise_Sources
        src/promise/Promise.cpp
        src/promise/PromiseContext.cpp
        src/promise/Promises.cpp
)

set(dxFeedGraalCxxApi_Symbols_Sources
        src/symbols/StringSymbol.cpp
        src/symbols/SymbolWrapper.cpp
)

set(dxFeedGraalCxxApi_System_Sources
        src/system/System.cpp
)

set(dxFeedGraalCxxApi_Tape_Sources
        src/tape/TapeWriter.cpp
)

set(dxFeedGraalCxxApi_Event_Sources
        src/event/EventTypeEnum.cpp
        src/event/IndexedEventSource.cpp
        src/event/EventFlag.cpp
        src/event/IndexedEvent.cpp
        src/event/EventMapper.cpp
        src/event/EventSourceWrapper.cpp
        src/event/TimeSeriesEvent.cpp
)

set(dxFeedGraalCxxApi_EventCandle_Sources
        src/event/candle/Candle.cpp
        src/event/candle/CandleAlignment.cpp
        src/event/candle/CandleDataType.cpp
        src/event/candle/CandleExchange.cpp
        src/event/candle/CandlePeriod.cpp
        src/event/candle/CandlePrice.cpp
        src/event/candle/CandlePriceLevel.cpp
        src/event/candle/CandleType.cpp
        src/event/candle/CandleSession.cpp
        src/event/candle/CandleSymbol.cpp
        src/event/candle/DailyCandle.cpp
)

set(dxFeedGraalCxxApi_EventMarket_Sources
        src/event/market/AnalyticOrder.cpp
        src/event/market/AuctionType.cpp
        src/event/market/OtcMarketsPriceType.cpp
        src/event/market/OtcMarketsOrder.cpp
        src/event/market/Direction.cpp
        src/event/market/IcebergType.cpp
        src/event/market/ImbalanceSide.cpp
        src/event/market/MarketEvent.cpp
        src/event/market/MarketEventSymbols.cpp
        src/event/market/MarketMaker.cpp
        src/event/market/OptionSale.cpp
        src/event/market/Order.cpp
        src/event/market/OrderAction.cpp
        src/event/market/OrderBase.cpp
        src/event/market/OrderImbalance.cpp
        src/event/market/OrderSource.cpp
        src/event/market/PriceType.cpp
        src/event/market/Profile.cpp
        src/event/market/Quote.cpp
        src/event/market/Scope.cpp
        src/event/market/ShortSaleRestriction.cpp
        src/event/market/Side.cpp
        src/event/market/SpreadOrder.cpp
        src/event/market/Summary.cpp
        src/event/market/TimeAndSale.cpp
        src/event/market/TimeAndSaleType.cpp
        src/event/market/Trade.cpp
        src/event/market/TradeBase.cpp
        src/event/market/TradeETH.cpp
        src/event/market/TradingStatus.cpp
)

set(dxFeedGraalCxxApi_EventOption_Sources
        src/event/option/Greeks.cpp
        src/event/option/Underlying.cpp
        src/event/option/TheoPrice.cpp
        src/event/option/Series.cpp
)

set(dxFeedGraalCxxApi_EventMisc_Sources
        src/event/misc/Message.cpp
        src/event/misc/TextConfiguration.cpp
        src/event/misc/TextMessage.cpp
)

set(dxFeedGraalCxxApi_EventCustom_Sources
        src/event/custom/NuamOrder.cpp
        src/event/custom/NuamOrderType.cpp
        src/event/custom/NuamTimeAndSale.cpp
        src/event/custom/NuamTimeInForceType.cpp
        src/event/custom/NuamTrade.cpp
)

set(dxFeedGraalCxxApi_Schedule_Sources
        src/schedule/SessionFilter.cpp
        src/schedule/SessionType.cpp
        src/schedule/DayFilter.cpp
        src/schedule/Day.cpp
        src/schedule/Session.cpp
        src/schedule/Schedule.cpp
)

set(dxFeedGraalCxxApi_Util_Sources
        src/util/TimePeriod.cpp
        src/util/TimePeriodInfo.cpp
)

set(dxFeedGraalCxxApi_Sources
        ${dxFeedGraalCxxApi_Internal_Sources}
        ${dxFeedGraalCxxApi_InternalUtils_Sources}
        ${dxFeedGraalCxxApi_InternalUtilsDebug_Sources}
        ${dxFeedGraalCxxApi_Isolated_Sources}
        ${dxFeedGraalCxxApi_Exceptions_Sources}
        ${dxFeedGraalCxxApi_Executors_Sources}
        ${dxFeedGraalCxxApi_Glossary_Sources}
        ${dxFeedGraalCxxApi_Api_Sources}
        ${dxFeedGraalCxxApi_ApiOsub_Sources}
        ${dxFeedGraalCxxApi_Auth_Sources}
        ${dxFeedGraalCxxApi_CandleWebService_Sources}
        ${dxFeedGraalCxxApi_Ipf_Sources}
        ${dxFeedGraalCxxApi_Logging_Sources}
        ${dxFeedGraalCxxApi_Model_Sources}
        ${dxFeedGraalCxxApi_OnDemand_Sources}
        ${dxFeedGraalCxxApi_Orcs_Sources}
        ${dxFeedGraalCxxApi_Promise_Sources}
        ${dxFeedGraalCxxApi_Symbols_Sources}
        ${dxFeedGraalCxxApi_System_Sources}
        ${dxFeedGraalCxxApi_Tape_Sources}
        ${dxFeedGraalCxxApi_Event_Sources}
        ${dxFeedGraalCxxApi_EventCandle_Sources}
        ${dxFeedGraalCxxApi_EventMarket_Sources}
        ${dxFeedGraalCxxApi_EventOption_Sources}
        ${dxFeedGraalCxxApi_EventMisc_Sources}
        ${dxFeedGraalCxxApi_EventCustom_Sources}
        ${dxFeedGraalCxxApi_Schedule_Sources}
        ${dxFeedGraalCxxApi_Util_Sources}
)

if (${CMAKE_SYSTEM_NAME} MATCHES "Darwin")
    set(CMAKE_MACOSX_RPATH ON)
    set(CMAKE_SKIP_BUILD_RPATH ON)
    set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)
    set(CMAKE_INSTALL_RPATH_USE_LINK_PATH OFF)
    set(CMAKE_BUILD_RPATH_USE_ORIGIN ON)
    set(CMAKE_INSTALL_RPATH "@loader_path/../${CMAKE_INSTALL_LIBDIR};@loader_path;@executable_path;@executable_path/../Frameworks")
elseif (UNIX)
    set(CMAKE_SKIP_BUILD_RPATH ON)
    set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)
    set(CMAKE_INSTALL_RPATH_USE_LINK_PATH OFF)
    set(CMAKE_BUILD_RPATH_USE_ORIGIN ON)
    set(CMAKE_INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}:$ORIGIN/../lib64:$ORIGIN/../lib:$ORIGIN")
endif ()

add_library(${PROJECT_NAME}_static STATIC
        ${dxFeedGraalCxxApi_Sources}
        src/api.cpp
)

if (WIN32)
    if (MINGW)
        if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
            list(APPEND CMAKE_RC_FLAGS "--use-temp-file")
        endif ()
    endif ()

    add_library(${PROJECT_NAME} SHARED
            ${dxFeedGraalCxxApi_Sources}
            resources/dxFeedGraalCxxApi.rc
            src/api.cpp
    )
else ()
    add_library(${PROJECT_NAME} SHARED
            ${dxFeedGraalCxxApi_Sources}
            src/api.cpp
    )
endif ()

# The names of the targets for the projects that use the library, the same as in its CMake package
# (dxFeedGraalCxxApiConfig.cmake): dxfcxx::dxfcxx (dxfcxx), dxfcxx::static, dxfcxx::graal.
add_library(dxfcxx ALIAS ${PROJECT_NAME})
add_library(dxfcxx::dxfcxx ALIAS ${PROJECT_NAME})
add_library(dxfcxx::static ALIAS ${PROJECT_NAME}_static)
add_library(dxfcxx::graal ALIAS DxFeedGraalNativeSdk)
set_target_properties(${PROJECT_NAME} PROPERTIES EXPORT_NAME dxfcxx)
set_target_properties(${PROJECT_NAME}_static PROPERTIES EXPORT_NAME static)

# A library that is switched off is built only for the targets that link it (see DXFCXX_BUILD_SHARED_LIBRARY).
if (NOT DXFCXX_BUILD_SHARED_LIBRARY)
    set_target_properties(${PROJECT_NAME} PROPERTIES EXCLUDE_FROM_ALL ON)
endif ()

if (NOT DXFCXX_BUILD_STATIC_LIBRARY)
    set_target_properties(${PROJECT_NAME}_static PROPERTIES EXCLUDE_FROM_ALL ON)
endif ()

# libdxFeedGraalCxxApi.so.9 (SONAME) -> .so.9.1.0, libdxFeedGraalCxxApi.9.dylib (install name) -> .9.1.0.dylib.
# The major version changes with every incompatible change of the ABI.
set_target_properties(${PROJECT_NAME} PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION ${PROJECT_VERSION_MAJOR})

# The file of the shared library that programs load: the one named by the SONAME (the install name) on Linux (macOS).
# The copies next to the samples, Tools and tests use it.
if (WIN32)
    set(DXFCXX_SHARED_LIBRARY_RUNTIME_FILE "$<TARGET_FILE:dxfcxx>")
else ()
    set(DXFCXX_SHARED_LIBRARY_RUNTIME_FILE "$<TARGET_SONAME_FILE:dxfcxx>")
endif ()

if (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" OR (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC"))
    # set_target_properties(${PROJECT_NAME} PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
    SetupStaticRuntimeMSVC(${PROJECT_NAME}_static ${DXFCXX_LINK_STATIC_RUNTIME} ${DXFCXX_NODEFAULTLIB})
    # The DLL links the static CRT itself, so no /NODEFAULTLIB.
    SetupStaticRuntimeMSVC(${PROJECT_NAME} ${DXFCXX_LINK_STATIC_RUNTIME} OFF)
endif ()

target_include_directories(${PROJECT_NAME} PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
# The public headers need C++20: the users of the library targets get it without setting the standard themselves.
target_compile_features(${PROJECT_NAME} PUBLIC cxx_std_20)
# DXFCPP_USE_DLLS is PUBLIC: the users of the shared library get dllimport (MSVC) or default visibility (gcc, clang)
# from DXFCPP_EXPORT without defining anything themselves.
target_compile_definitions(${PROJECT_NAME} PUBLIC DXFCPP_USE_DLLS)
target_compile_definitions(${PROJECT_NAME} PRIVATE
        LIBDXFCPP_EXPORTS ${DXFCXX_FMT_DEFINITIONS} _SILENCE_ALL_MS_EXT_DEPRECATION_WARNINGS=1)
if (DXFCXX_EXPORT_INTERNALS)
    # Only the targets of the build tree (tests, Tools) get the definition, never the users of the installed package.
    target_compile_definitions(${PROJECT_NAME} PUBLIC $<BUILD_INTERFACE:DXFCXX_EXPORT_INTERNALS>)
endif ()
# Only DXFCPP_EXPORT is exported. MinGW keeps exporting everything: its import side has no DXFCPP_EXPORT attribute.
if (NOT MINGW)
    set_target_properties(${PROJECT_NAME} PROPERTIES
            CXX_VISIBILITY_PRESET hidden
            C_VISIBILITY_PRESET hidden
            VISIBILITY_INLINES_HIDDEN ON)
endif ()

target_include_directories(${PROJECT_NAME}_static PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(${PROJECT_NAME}_static PUBLIC cxx_std_20)
target_compile_definitions(${PROJECT_NAME}_static PRIVATE
        ${DXFCXX_FMT_DEFINITIONS} _SILENCE_ALL_MS_EXT_DEPRECATION_WARNINGS=1)

# The public headers leave the windows.h macros to the user; the library sources get windows.h without min/max.
if (WIN32)
    target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_definitions(${PROJECT_NAME}_static PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif ()

# The options and definitions of the library targets below are PRIVATE: the projects that use the library compile and
# link with their own. The warning level, /bigobj and /utf-8 come from dxfcxx_warnings (cmake/Warnings.cmake).
set(DXFCXX_MSVC_DEBUG_LINK_OPTIONS /PDBALTPATH:$<TARGET_PDB_FILE_NAME:${PROJECT_NAME}>)
set(DXFCXX_GCC_LIKE_COMPILE_OPTIONS "")
set(DXFCXX_GCC_LIKE_LINK_OPTIONS "")

# The static library goes into shared libraries of its users too. The shared one is position-independent anyway.
set_target_properties(${PROJECT_NAME}_static PROPERTIES POSITION_INDEPENDENT_CODE ON)

# clang-cl takes the MSVC options.
set(DXFCXX_MSVC_LIKE_CXX "$<AND:$<COMPILE_LANGUAGE:CXX>,$<BOOL:${MSVC}>>")
set(DXFCXX_MSVC_LIKE_C "$<AND:$<COMPILE_LANGUAGE:C>,$<BOOL:${MSVC}>>")
set(DXFCXX_GCC_LIKE_CXX "$<AND:$<COMPILE_LANG_AND_ID:CXX,GNU,Clang,AppleClang,Intel>,$<NOT:$<BOOL:${MSVC}>>>")
set(DXFCXX_GCC_LIKE_C "$<AND:$<COMPILE_LANG_AND_ID:C,GNU,Clang,AppleClang,Intel>,$<NOT:$<BOOL:${MSVC}>>>")

# The wide decimal conversion rounds a product before adding to it, as Java does; a fused multiply-add (aarch64)
# would change the last digit.
set_source_files_properties(src/internal/utils/JavaUtils.cpp PROPERTIES
        COMPILE_OPTIONS "$<${DXFCXX_GCC_LIKE_CXX}:-ffp-contract=off>")

#A workaround to fix 'relocation truncated to fit: IMAGE_REL_AMD64_SECREL' error (MinGW + Debug)
set(DXFCXX_MINGW_DEBUG_LINK_OPTIONS "-Wl,--disable-dynamicbase,--disable-high-entropy-va,--default-image-base-low")

add_library(dxfcxx_mingw_debug_link_options_interface INTERFACE)

if (MINGW)
    target_link_options(dxfcxx_mingw_debug_link_options_interface
            INTERFACE
            $<$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>>:${DXFCXX_MINGW_DEBUG_LINK_OPTIONS}>
    )
endif ()

if (DXFCXX_MSVC_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
    # https://developercommunity.visualstudio.com/t/Invalid-code-generation-in-release-1940/10678572?sort=newest&viewtype=all
    # https://github.com/microsoft/STL/wiki/VS-2022-Changelog#vs-2022-1710
    # https://github.com/microsoft/STL/pull/3824
    # https://github.com/actions/runner-images/issues/10004
    if (MSVC)
        target_compile_definitions(${PROJECT_NAME} PRIVATE _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
        target_compile_definitions(${PROJECT_NAME}_static PRIVATE _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
    endif ()
endif ()

if (${CMAKE_SYSTEM_NAME} MATCHES "Linux")
    set(DXFCXX_GCC_LIKE_COMPILE_OPTIONS ${DXFCXX_GCC_LIKE_COMPILE_OPTIONS} "-Wa,--noexecstack")
    # The GCC of Red Hat's gcc-toolset (Oracle Linux 8, the Linux packages) links the parts of its libstdc++ that the
    # system one lacks from libstdc++_nonshared.a into the library; they are not part of the API and stay hidden.
    set(DXFCXX_GCC_LIKE_LINK_OPTIONS ${DXFCXX_GCC_LIKE_LINK_OPTIONS} "-Wl,-z,noexecstack"
            "-Wl,--exclude-libs,libstdc++_nonshared.a")
endif ()

target_compile_options(${PROJECT_NAME}
        PRIVATE
        $<${DXFCXX_GCC_LIKE_CXX}:${DXFCXX_GCC_LIKE_COMPILE_OPTIONS}>
        $<${DXFCXX_GCC_LIKE_C}:${DXFCXX_GCC_LIKE_COMPILE_OPTIONS}>
)

target_link_options(${PROJECT_NAME}
        PRIVATE
        $<$<AND:${DXFCXX_MSVC_LIKE_CXX},$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>>>:${DXFCXX_MSVC_DEBUG_LINK_OPTIONS}>
        $<$<AND:${DXFCXX_MSVC_LIKE_C},$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>>>:${DXFCXX_MSVC_DEBUG_LINK_OPTIONS}>
        $<${DXFCXX_GCC_LIKE_CXX}:${DXFCXX_GCC_LIKE_LINK_OPTIONS}>
        $<${DXFCXX_GCC_LIKE_C}:${DXFCXX_GCC_LIKE_LINK_OPTIONS}>
)

# A static library is not linked: its link options would only go to its users.
target_compile_options(${PROJECT_NAME}_static
        PRIVATE
        $<${DXFCXX_GCC_LIKE_CXX}:${DXFCXX_GCC_LIKE_COMPILE_OPTIONS}>
        $<${DXFCXX_GCC_LIKE_C}:${DXFCXX_GCC_LIKE_COMPILE_OPTIONS}>
)

dxfcxx_harden(${PROJECT_NAME} ${PROJECT_NAME}_static)

if (DXFCXX_USE_PRECOMPILED_HEADERS)
    target_precompile_headers(${PROJECT_NAME} PRIVATE src/internal/PrecompiledHeaders.hpp)
    target_precompile_headers(${PROJECT_NAME}_static PRIVATE src/internal/PrecompiledHeaders.hpp)
endif ()

target_link_libraries(${PROJECT_NAME}
        PRIVATE
        dxfcxx_warnings
        DxFeedGraalNativeSdk bits::bits dxfcxx_dep_utf8cpp dxfcxx_dep_fmt dxfcxx_dep_range_v3 date::date config::config dxfcxx_mingw_debug_link_options_interface
)

# The users of the static library link the SDK library too (its CMake package has a target of it). The other
# dependencies are header-only or options of this build ($<BUILD_INTERFACE:>: not in the CMake package). The static
# and the shared library of the C API link the same.
set(DXFCXX_STATIC_PRIVATE_DEPENDENCIES
        DxFeedGraalNativeSdk
        $<BUILD_INTERFACE:dxfcxx_warnings>
        $<BUILD_INTERFACE:bits::bits>
        $<BUILD_INTERFACE:dxfcxx_dep_utf8cpp>
        $<BUILD_INTERFACE:dxfcxx_dep_fmt>
        $<BUILD_INTERFACE:dxfcxx_dep_range_v3>
        $<BUILD_INTERFACE:date::date>
        $<BUILD_INTERFACE:config::config>
        $<BUILD_INTERFACE:dxfcxx_mingw_debug_link_options_interface>
)

# The compiled fmt of a system build is a link dependency of the users of the static library.
if (DXFCXX_FMT_INSTALL_TARGET)
    list(APPEND DXFCXX_STATIC_PRIVATE_DEPENDENCIES $<INSTALL_INTERFACE:${DXFCXX_FMT_INSTALL_TARGET}>)
endif ()
target_link_libraries(${PROJECT_NAME}_static PRIVATE ${DXFCXX_STATIC_PRIVATE_DEPENDENCIES})

if (DXFCXX_FEATURE_STACKTRACE)
    LinkStacktrace(${PROJECT_NAME})
    LinkStacktrace(${PROJECT_NAME}_static)
    dxfcxx_embed_stacktrace(${PROJECT_NAME}_static)

    target_compile_definitions(${PROJECT_NAME} PRIVATE DXFCXX_FEATURE_STACKTRACE)
    target_compile_definitions(${PROJECT_NAME}_static PRIVATE DXFCXX_FEATURE_STACKTRACE)
endif ()

# Threads: before glibc 2.34, pthread is a separate library (libpthread). PUBLIC: the library and the programs that
# use std::thread with it link it.
find_package(Threads REQUIRED)
target_link_libraries(${PROJECT_NAME} PUBLIC Threads::Threads)
target_link_libraries(${PROJECT_NAME}_static PUBLIC Threads::Threads)

# Both library targets are instrumented; PUBLIC propagates the options and the sanitizer runtime to every consumer of
# the build tree. The packages are not made from sanitized builds.
target_link_libraries(${PROJECT_NAME} PUBLIC $<BUILD_INTERFACE:dxfcxx_sanitizers>)
target_link_libraries(${PROJECT_NAME}_static PUBLIC $<BUILD_INTERFACE:dxfcxx_sanitizers>)

if (DXFCXX_BUILD_FUZZERS)
    # libFuzzer ships with LLVM Clang only (not with AppleClang, GCC or MSVC).
    if (NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        message(FATAL_ERROR "DXFCXX_BUILD_FUZZERS requires LLVM Clang (libFuzzer), the compiler is ${CMAKE_CXX_COMPILER_ID}")
    endif ()

    # Coverage instrumentation of the library code for libFuzzer; the fuzz targets link libFuzzer itself.
    target_compile_options(${PROJECT_NAME}_static PRIVATE -fsanitize=fuzzer-no-link)
endif ()

if (DXFCXX_SANITIZERS_ENABLED)
    # Deliberately defective functions for the sanitizer canary tests (tests/sanitizers); sanitized builds only.
    target_sources(${PROJECT_NAME} PRIVATE src/internal/SanitizerCanary.cpp)
    target_sources(${PROJECT_NAME}_static PRIVATE src/internal/SanitizerCanary.cpp)
endif ()

if (DXFCXX_BUILD_HEADER_CHECK)
    # One translation unit per public header, containing only `#include <header>` and compiled without precompiled
    # headers: a header that relies on includes it does not make fails to compile here.
    file(GLOB_RECURSE DXFCXX_PUBLIC_HEADERS CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp" "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h")
    set(DXFCXX_HEADER_CHECK_SOURCES "")

    foreach (header ${DXFCXX_PUBLIC_HEADERS})
        string(MAKE_C_IDENTIFIER "${header}" headerId)

        if (header MATCHES "\\.h$")
            set(source "${CMAKE_CURRENT_BINARY_DIR}/header_check/${headerId}.c") # C headers are checked as C
        else ()
            set(source "${CMAKE_CURRENT_BINARY_DIR}/header_check/${headerId}.cpp")
        endif ()

        file(CONFIGURE OUTPUT "${source}" CONTENT "#include <${header}>\n")
        list(APPEND DXFCXX_HEADER_CHECK_SOURCES "${source}")
    endforeach ()

    add_library(dxfcxx_header_check OBJECT ${DXFCXX_HEADER_CHECK_SOURCES})
    # The same include directories, definitions, options and dependencies as the library itself.
    target_link_libraries(dxfcxx_header_check PRIVATE ${PROJECT_NAME}_static dxfcxx_warnings
            DxFeedGraalNativeSdk dxfcxx_dep_utf8cpp dxfcxx_dep_fmt dxfcxx_dep_range_v3 date::date config::config)
    target_compile_definitions(dxfcxx_header_check PRIVATE ${DXFCXX_FMT_DEFINITIONS} _SILENCE_ALL_MS_EXT_DEPRECATION_WARNINGS=1)
endif ()

# The C API (include/dxfeed_graal_c_api/api.h, C_API.md): the library dxfc, shared and static, with its own version
# (DXFC_API_VERSION_* of the header). Its C layer (src/c_api) is built on the static C++ library, whose core is compiled
# without exports: the shared dxfc exports only the functions marked DXFC_EXPORT, the core linked into it stays hidden.
# The static dxfc holds only the C layer and links the static C++ library.
file(STRINGS include/dxfeed_graal_c_api/api.h DXFC_VERSION_LINES REGEX "^#define DXFC_API_VERSION_[A-Z]+ [0-9]+")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS include/dxfeed_graal_c_api/api.h)

foreach (part MAJOR MINOR PATCH)
    if (NOT DXFC_VERSION_LINES MATCHES "#define DXFC_API_VERSION_${part} ([0-9]+)")
        message(FATAL_ERROR "No DXFC_API_VERSION_${part} in include/dxfeed_graal_c_api/api.h")
    endif ()

    set(DXFC_VERSION_${part} ${CMAKE_MATCH_1})
endforeach ()

set(DXFC_VERSION "${DXFC_VERSION_MAJOR}.${DXFC_VERSION_MINOR}.${DXFC_VERSION_PATCH}")

# The ABI version of the shared library (SONAME on ELF, the compatibility version on Mach-O): the major version, and
# while it is 0 also the minor one, because a minor release of a 0.y version may break the ABI.
if (DXFC_VERSION_MAJOR EQUAL 0)
    set(DXFC_SOVERSION "0.${DXFC_VERSION_MINOR}")
else ()
    set(DXFC_SOVERSION "${DXFC_VERSION_MAJOR}")
endif ()

set(DXFC_SOURCES src/c_api/LastError.cpp src/c_api/errors.cpp src/c_api/endpoint.cpp src/c_api/events.cpp
        src/c_api/feed.cpp src/c_api/publisher.cpp src/c_api/subscription.cpp src/c_api/system.cpp)

add_library(dxFeedGraalCApi SHARED ${DXFC_SOURCES})
add_library(dxFeedGraalCApi_static STATIC ${DXFC_SOURCES})

# The names of the targets, the same as in the CMake package: dxfcxx::dxfc (dxfc) and dxfcxx::dxfc_static.
add_library(dxfc ALIAS dxFeedGraalCApi)
add_library(dxfcxx::dxfc ALIAS dxFeedGraalCApi)
add_library(dxfcxx::dxfc_static ALIAS dxFeedGraalCApi_static)

# libdxFeedGraalCApi.so.0.1 (SONAME) -> .so.0.1.0, libdxFeedGraalCApi.0.1.dylib (install name) -> .0.1.0.dylib.
set_target_properties(dxFeedGraalCApi PROPERTIES
        EXPORT_NAME dxfc
        VERSION ${DXFC_VERSION}
        SOVERSION ${DXFC_SOVERSION}
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)
set_target_properties(dxFeedGraalCApi_static PROPERTIES EXPORT_NAME dxfc_static POSITION_INDEPENDENT_CODE ON)

if (NOT (DXFCXX_BUILD_C_API AND DXFCXX_BUILD_SHARED_LIBRARY))
    set_target_properties(dxFeedGraalCApi PROPERTIES EXCLUDE_FROM_ALL ON)
endif ()

if (NOT (DXFCXX_BUILD_C_API AND DXFCXX_BUILD_STATIC_LIBRARY))
    set_target_properties(dxFeedGraalCApi_static PROPERTIES EXCLUDE_FROM_ALL ON)
endif ()
target_compile_definitions(dxFeedGraalCApi PRIVATE LIBDXFC_EXPORTS)

if (WIN32)
    set(DXFC_SHARED_LIBRARY_RUNTIME_FILE "$<TARGET_FILE:dxfc>")
else ()
    set(DXFC_SHARED_LIBRARY_RUNTIME_FILE "$<TARGET_SONAME_FILE:dxfc>")
endif ()

foreach (target dxFeedGraalCApi dxFeedGraalCApi_static)
    target_include_directories(${target} PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
    # The C layer is compiled as the core it is built on: the same definitions and options.
    target_compile_definitions(${target} PRIVATE $<TARGET_PROPERTY:${PROJECT_NAME}_static,COMPILE_DEFINITIONS>)
    target_compile_options(${target} PRIVATE $<TARGET_PROPERTY:${PROJECT_NAME}_static,COMPILE_OPTIONS>)
    # A static library passes its PRIVATE dependencies on to the link of its users only: the users of the static dxfc
    # link the static C++ library and the SDK library, without its include directories and its C++ standard.
    target_link_libraries(${target} PRIVATE ${PROJECT_NAME}_static ${DXFCXX_STATIC_PRIVATE_DEPENDENCIES})
endforeach ()

if (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" OR (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC"))
    SetupStaticRuntimeMSVC(dxFeedGraalCApi_static ${DXFCXX_LINK_STATIC_RUNTIME} ${DXFCXX_NODEFAULTLIB})
    # The DLL links the static C runtime itself, so no /NODEFAULTLIB. It passes no C++ objects to its users, so it is
    # also shipped with the static C runtime.
    SetupStaticRuntimeMSVC(dxFeedGraalCApi ${DXFCXX_LINK_STATIC_RUNTIME} OFF)
endif ()

# Only the dxfc_* functions are exported. The exported names are listed (a version script on ELF, a pattern on Mach-O):
# hidden visibility alone keeps the std:: instantiations of the C layer exported, since libstdc++ marks its namespace
# with default visibility. ELF also hides the symbols of the static libraries linked into it (the core, the standard
# library parts of gcc-toolset, Boost.Stacktrace). Windows exports only DXFC_EXPORT (dllexport).
set(DXFC_LINK_OPTIONS "")

if (APPLE)
    set(DXFC_LINK_OPTIONS "-Wl,-exported_symbol,_dxfc_*")
elseif (NOT WIN32)
    set(DXFC_VERSION_SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/dxfc.map")
    file(CONFIGURE OUTPUT "${DXFC_VERSION_SCRIPT}" CONTENT "{\n  global: dxfc_*;\n  local: *;\n};\n")
    set(DXFC_LINK_OPTIONS ${DXFCXX_GCC_LIKE_LINK_OPTIONS} "-Wl,--exclude-libs,ALL"
            "-Wl,--version-script=${DXFC_VERSION_SCRIPT}")
    set_property(TARGET dxFeedGraalCApi APPEND PROPERTY LINK_DEPENDS "${DXFC_VERSION_SCRIPT}")
endif ()

target_link_options(dxFeedGraalCApi PRIVATE
        $<$<AND:$<BOOL:${MSVC}>,$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>>>:/PDBALTPATH:$<TARGET_PDB_FILE_NAME:dxFeedGraalCApi>>
        ${DXFC_LINK_OPTIONS}
)

dxfcxx_harden(dxFeedGraalCApi dxFeedGraalCApi_static)

# An interface target of an installed SDK has no file to copy (see DXFCXX_USE_INSTALLED_DXFEED_GRAAL_NATIVE_SDK).
get_target_property(DXFCXX_GRAAL_TARGET_TYPE DxFeedGraalNativeSdk TYPE)

if (NOT DXFCXX_GRAAL_TARGET_TYPE STREQUAL "INTERFACE_LIBRARY")
    dxfcxx_copy_runtime(dxfcxx_graal_runtime FILES $<TARGET_FILE:DxFeedGraalNativeSdk>
            TARGETS ${PROJECT_NAME} ${PROJECT_NAME}_static dxFeedGraalCApi dxFeedGraalCApi_static)
endif ()

target_compile_definitions(${PROJECT_NAME} PRIVATE
        DXFCXX_VERSION="${DXFCXX_VERSION}"
        DXFCXX_MAJOR_VERSION=${DXFCXX_MAJOR_VERSION}
        DXFCXX_MINOR_VERSION=${DXFCXX_MINOR_VERSION}
        DXFCXX_PATCH_VERSION=${DXFCXX_PATCH_VERSION}
        DXFCXX_GRAAL_NATIVE_SDK_MINIMUM_VERSION="${DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION}"
)

target_compile_definitions(${PROJECT_NAME}_static PRIVATE
        DXFCXX_VERSION="${DXFCXX_VERSION}"
        DXFCXX_MAJOR_VERSION=${DXFCXX_MAJOR_VERSION}
        DXFCXX_MINOR_VERSION=${DXFCXX_MINOR_VERSION}
        DXFCXX_PATCH_VERSION=${DXFCXX_PATCH_VERSION}
        DXFCXX_GRAAL_NATIVE_SDK_MINIMUM_VERSION="${DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION}"
)

if (DXFCXX_ENABLE_METRICS)
    target_compile_definitions(${PROJECT_NAME} PRIVATE DXFCXX_ENABLE_METRICS=1)
    target_compile_definitions(${PROJECT_NAME}_static PRIVATE DXFCXX_ENABLE_METRICS=1)
endif ()

if (DXFCXX_TRACING)
    target_compile_definitions(${PROJECT_NAME} PRIVATE DXFCPP_DEBUG=1)
    target_compile_definitions(${PROJECT_NAME}_static PRIVATE DXFCPP_DEBUG=1)

    if (DXFCXX_LIST_TRACING)
        target_compile_definitions(${PROJECT_NAME} PRIVATE DXFCPP_TRACE_LISTS=1)
        target_compile_definitions(${PROJECT_NAME}_static PRIVATE DXFCPP_TRACE_LISTS=1)
    endif ()

    if (DXFCXX_ISOLATES_TRACING)
        target_compile_definitions(${PROJECT_NAME} PRIVATE DXFCPP_TRACE_ISOLATES=1)
        target_compile_definitions(${PROJECT_NAME}_static PRIVATE DXFCPP_TRACE_ISOLATES=1)
    endif ()
endif ()

if (DXFCXX_BUILD_UNIT_TESTS)
    # The local server of the network tests is the QDS of the Tools.
    if (DXFCXX_ENABLE_NETWORK_TESTS AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT DXFCXX_BUILD_TOOLS)
        message(FATAL_ERROR "DXFCXX_ENABLE_NETWORK_TESTS=ON needs DXFCXX_BUILD_TOOLS=ON on Linux: the Tools run the local server of the network tests")
    endif ()

    include(CTest)
    add_subdirectory(tests)
endif ()

if (DXFCXX_BUILD_FUZZERS)
    add_subdirectory(fuzz)
endif ()

if (DXFCXX_BUILD_SAMPLES)
    add_subdirectory(samples/cpp/API/AuthSample)
    add_subdirectory(samples/cpp/API/ConnectSample)
    add_subdirectory(samples/cpp/API/LoginHandlerSample)
    add_subdirectory(samples/cpp/API/PrintQuoteEventsSample)
    add_subdirectory(samples/cpp/API/PublishProfilesSample)
    add_subdirectory(samples/cpp/API/QuoteAndTradeSample)
    add_subdirectory(samples/cpp/API/ReconnectSample)
    add_subdirectory(samples/cpp/API/RequestProfileSample)
    add_subdirectory(samples/cpp/Candle/CandleSample)
    add_subdirectory(samples/cpp/Candle/FetchDailyCandlesSample)
    add_subdirectory(samples/cpp/Candle/CandleDataSample)
    add_subdirectory(samples/cpp/Console/LastEventConsoleSample)
    add_subdirectory(samples/cpp/File/ConvertTapeFileSample)
    add_subdirectory(samples/cpp/File/FileParserSample)
    add_subdirectory(samples/cpp/File/TapeWriterSample)
    add_subdirectory(samples/cpp/File/WriteTapeFileSample)
    add_subdirectory(samples/cpp/IPF/IpfSample)
    add_subdirectory(samples/cpp/IPF/IpfWriteSample)
    add_subdirectory(samples/cpp/IPF/IpfLiveSample)
    add_subdirectory(samples/cpp/IPF/OptionChainSample)
    add_subdirectory(samples/cpp/Model/IncOrderSnapshotSample)
    add_subdirectory(samples/cpp/Model/MultipleMarketDepthSample)
    add_subdirectory(samples/cpp/Model/OrderBookModelSample)
    add_subdirectory(samples/cpp/Model/PriceLevelBookSample)
    add_subdirectory(samples/cpp/Model/SimpleOrderBookSample)
    add_subdirectory(samples/cpp/OnDemand/OnDemandSample)
    add_subdirectory(samples/cpp/Orcs/PriceLevelServiceClientSample)
    add_subdirectory(samples/cpp/Schedule/ScheduleSample)

    include(cmake/UiSamples.cmake)
    include(cmake/Portals.cmake)
    dxfcxx_add_portals(DXFCXX_PORTALS_ENABLED)

    if (DXFCXX_PORTALS_ENABLED)
        add_subdirectory(samples/cpp/Model/MarketDepthModelSample)
        add_subdirectory(samples/cpp/Console/DXFeedCandleChartTuiSample)
        add_subdirectory(samples/cpp/Console/DXFeedTimeAndSalesTuiSample)
    endif ()

    dxfcxx_check_ui_samples(DXFCXX_UI_SAMPLES_ENABLED)

    if (DXFCXX_UI_SAMPLES_ENABLED)
        # GLFW, Dear ImGui and the scaffold shared by the UI samples (the target dxfcxx_ui_common).
        add_subdirectory(samples/cpp/UI/common)
        add_subdirectory(samples/cpp/UI/DXFeedCandleChartSample)
        add_subdirectory(samples/cpp/UI/DXFeedMarketDepthSample)
        add_subdirectory(samples/cpp/UI/DXFeedTimeAndSalesSample)
        add_subdirectory(samples/cpp/UI/DXFeedPriceLevelBookSample)
    endif ()
endif ()

add_subdirectory(docs)

if (DXFCXX_BUILD_TOOLS)
    add_subdirectory(tools/Tools)
endif ()

if (DXFCXX_INSTALL)
    # The packages are made by the root project only: CPack of a project that adds this one stays its own.
    if (DXFCXX_IS_ROOT_PROJECT)
        set(CPACK_OUTPUT_CONFIG_FILE "${CMAKE_BINARY_DIR}/${PROJECT_NAME}PackConfig.cmake")
        set(CPACK_SOURCE_GENERATOR ZIP)
        set(CPACK_PACKAGE_VENDOR "Devexperts LLC")
        set(CPACK_PACKAGE_NAME "${PROJECT_NAME}")
        set(CPACK_PACKAGE_VERSION "${DXFCXX_VERSION}")
        set(CPACK_PACKAGE_FILE_NAME "${PROJECT_NAME}-${DXFCXX_VERSION}-${DXFCXX_TARGET_PLATFORM}${DXFCXX_PACKAGE_SUFFIX}")
        include(CPack)
    endif ()

    if (DXFCXX_INSTALL_LIB)
        include(CMakePackageConfigHelpers)

        set(DXFCXX_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}")
        set(DXFCXX_INSTALL_DESTINATIONS
                RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
                LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
                ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})

        # The CMake package (find_package(dxFeedGraalCxxApi)): the targets dxfcxx::dxfcxx and dxfcxx::static, and of
        # the C API dxfcxx::dxfc and dxfcxx::dxfc_static, as far as DXFCXX_BUILD_SHARED_LIBRARY,
        # DXFCXX_BUILD_STATIC_LIBRARY and DXFCXX_BUILD_C_API build them. The DLL of the C API passes no C++ objects to its
        # users, so it is installed with either C runtime.
        set(DXFCXX_INSTALL_TARGETS "")

        if (DXFCXX_BUILD_STATIC_LIBRARY)
            list(APPEND DXFCXX_INSTALL_TARGETS ${PROJECT_NAME}_static)
        endif ()

        # With the static runtime on Windows the DLL has its own C runtime and heap, and the C++ API passes the objects
        # of the standard library across the DLL boundary, so the DLL is built but not installed; the C API has its own
        # DLL.
        if (DXFCXX_BUILD_SHARED_LIBRARY AND NOT (WIN32 AND DXFCXX_LINK_STATIC_RUNTIME))
            list(APPEND DXFCXX_INSTALL_TARGETS ${PROJECT_NAME})
        endif ()

        if (DXFCXX_BUILD_C_API AND DXFCXX_BUILD_SHARED_LIBRARY)
            list(APPEND DXFCXX_INSTALL_TARGETS dxFeedGraalCApi)
        endif ()

        if (DXFCXX_BUILD_C_API AND DXFCXX_BUILD_STATIC_LIBRARY)
            list(APPEND DXFCXX_INSTALL_TARGETS dxFeedGraalCApi_static)
        endif ()

        if (NOT DXFCXX_INSTALL_TARGETS)
            message(FATAL_ERROR "No library to install: with DXFCXX_LINK_STATIC_RUNTIME=ON the shared C++ library is not installed, turn on DXFCXX_BUILD_STATIC_LIBRARY or DXFCXX_BUILD_C_API")
        endif ()

        install(TARGETS ${DXFCXX_INSTALL_TARGETS} EXPORT ${PROJECT_NAME}Targets ${DXFCXX_INSTALL_DESTINATIONS})

        install(DIRECTORY "include/" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}" PATTERN "build" EXCLUDE)

        # The static library links the SDK import library on Windows. The -static-mt archives also link it with the
        # static library of the SDK (downloaded or from the static-mt Full Source Bundle) and the Windows libraries of
        # link-flags.txt. The SDK of its own package is installed by that package, not here.
        if (WIN32 AND NOT DXFCXX_USE_INSTALLED_DXFEED_GRAAL_NATIVE_SDK)
            install(FILES $<TARGET_LINKER_FILE:DxFeedGraalNativeSdk> DESTINATION ${CMAKE_INSTALL_LIBDIR})

            if (DXFCXX_LINK_STATIC_RUNTIME AND DEFINED DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_DIR)
                install(FILES
                        "${DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_DIR}/DxFeedGraalNativeSdk_static.lib"
                        "${DXFEED_GRAAL_NATIVE_SDK_STATIC_LIB_DIR}/link-flags.txt"
                        DESTINATION ${CMAKE_INSTALL_LIBDIR})
            endif ()
        endif ()

        # The name of the SDK library file (Linux, macOS), for the imported target of the package. The package of the
        # installed SDK has its own target.
        set(DXFCXX_GRAAL_LIBRARY_FILE_NAME "")

        if (NOT DXFCXX_USE_INSTALLED_DXFEED_GRAAL_NATIVE_SDK)
            get_target_property(DXFCXX_GRAAL_LIBRARY_FILE DxFeedGraalNativeSdk IMPORTED_LOCATION)
            get_filename_component(DXFCXX_GRAAL_LIBRARY_FILE_NAME "${DXFCXX_GRAAL_LIBRARY_FILE}" NAME)
        endif ()

        # The static library of Boost.Stacktrace. The static library of the API has its object files (see
        # dxfcxx_embed_stacktrace); the file stays in the package for the builds whose link line names it.
        set(DXFCXX_STACKTRACE_LIBRARY_FILE_NAME "")
        set(DXFCXX_STACKTRACE_SYSTEM_LIBRARIES "")

        if (DXFCXX_FEATURE_STACKTRACE AND DXFCXX_BUILD_STATIC_LIBRARY)
            dxfcxx_stacktrace_backend(DXFCXX_STACKTRACE_BACKEND DXFCXX_STACKTRACE_SYSTEM_LIBRARIES)
            get_target_property(DXFCXX_STACKTRACE_BACKEND_TARGET ${DXFCXX_STACKTRACE_BACKEND} ALIASED_TARGET)
            set(DXFCXX_STACKTRACE_LIBRARY_FILE_NAME
                    "${CMAKE_STATIC_LIBRARY_PREFIX}${DXFCXX_STACKTRACE_BACKEND_TARGET}${CMAKE_STATIC_LIBRARY_SUFFIX}")
            install(FILES $<TARGET_FILE:${DXFCXX_STACKTRACE_BACKEND}> DESTINATION ${CMAKE_INSTALL_LIBDIR}
                    RENAME "${DXFCXX_STACKTRACE_LIBRARY_FILE_NAME}")
        endif ()

        install(EXPORT ${PROJECT_NAME}Targets NAMESPACE dxfcxx:: DESTINATION "${DXFCXX_INSTALL_CMAKEDIR}")
        configure_package_config_file(cmake/${PROJECT_NAME}Config.cmake.in
                "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake"
                INSTALL_DESTINATION "${DXFCXX_INSTALL_CMAKEDIR}")
        # A new major version is an incompatible change of the API and the ABI.
        write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake"
                VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
        install(FILES
                "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake"
                "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake"
                DESTINATION "${DXFCXX_INSTALL_CMAKEDIR}")
    endif ()

    install(FILES "DEPENDENCIES.md" "LICENSE" "README.md" "ReleaseNotes.md" "THIRD_PARTY_LICENSES.md"
            DESTINATION "${DXFCXX_INSTALL_DOCDIR}")
endif ()
