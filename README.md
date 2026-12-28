![dxFeed](docs/images/logo_light.svg#gh-light-mode-only)
![dxFeed](docs/images/logo_dark.svg#gh-dark-mode-only)

This package provides access to [dxFeed market data](https://dxfeed.com/market-data/).
The library is built as a language-specific wrapper over
the [dxFeed Graal Native](https://dxfeed.jfrog.io/artifactory/maven-open/com/dxfeed/graal-native-sdk/) library,
which was compiled with [GraalVM Native Image](https://www.graalvm.org/latest/reference-manual/native-image/)
and [dxFeed Java API](https://docs.dxfeed.com/dxfeed/api/overview-summary.html) (our flagman API).

ℹ️ If you already use [dxFeed C API](https://github.com/dxFeed/dxfeed-c-api), please see
the [Overview](#overview) section.<br>

[![Build](https://github.com/dxFeed/dxfeed-graal-cxx-api/actions/workflows/build.yml/badge.svg?branch=main&event=push)](https://github.com/dxFeed/dxfeed-graal-cxx-api/actions/workflows/build.yml?query=branch%3Amain+event%3Apush)
![Graal Native SDK](https://img.shields.io/badge/Graal%20Native%20SDK-v3.21.1-yellow)
![Platform](https://img.shields.io/badge/platform-win--x64%20%7C%20linux--x64%20%7C%20linux--aarch64%20%7C%20osx--x64%20%7C%20osx--aarch64-lightgrey)
![](https://img.shields.io/badge/C++%20standard-C++20-blueviolet) ![](https://img.shields.io/badge/C%20standard-C11-blueviolet)
[![Release](https://img.shields.io/github/v/release/dxFeed/dxfeed-graal-cxx-api)](https://github.com/dxFeed/dxfeed-graal-cxx-api/releases/latest)
[![License](https://img.shields.io/badge/license-MPL--2.0-orange)](https://github.com/dxFeed/dxfeed-graal-cxx-api/blob/master/LICENSE)
<!-- [![Downloads](https://img.shields.io/github/downloads/dxFeed/dxfeed-graal-cxx-api/total)](https://github.com/dxFeed/dxfeed-graal-cxx-api/releases/latest) -->

## Table of Contents

- [Overview](#overview)
  * [Reasons for the New C/C++ API Repository](#reasons-for-the-new-cxx-api-repository)
  * [Benefits of the New Version](#benefits-of-the-new-version)
  * [Milestones](#milestones)
  * [Migration](#migration)
  * [Implementation Details](#implementation-details)
  * [Architectural Restrictions and Other Limitations in the Old Version](#architectural-restrictions-and-other-limitations-of-the-old-version)
- [Documentation](#documentation)
  * [C API](#c-api)
- [Requirements](#requirements)
- [Installation](#installation)
  * [With CMake](#with-cmake)
  * [With vcpkg or Conan](#with-vcpkg-or-conan)
  * [Without CMake](#without-cmake)
  * [Windows without the Visual C++ Redistributable](#windows-without-the-visual-c-redistributable)
  * [Verifying a download](#verifying-a-download)
- [Usage](#usage)
  * [How to connect to QD endpoint](#how-to-connect-to-qd-endpoint)
  * [How to connect to dxLink](#how-to-connect-to-dxlink)
  * [Authentication](#authentication)
  * [Versions and addresses in the log](#versions-and-addresses-in-the-log)
- [Tools](#tools)
- [Samples](#samples)
- [Current State](#current-state)
- [Troubleshooting](TROUBLESHOOTING.md)
- [Performance](PERFORMANCE.md)
- [Data Model](DATA_MODEL.md)
- [C API Design](C_API.md)
- [Dependencies](DEPENDENCIES.md)
- [How To Build](HOW_TO_BUILD.md)
- [How To Develop](HOW_TO_DEVELOP.md)
- [Scripts and CI](SCRIPTS_AND_CI.md)
- [3rd Party Licenses](THIRD_PARTY_LICENSES.md)
- [WIKI](https://github.com/dxFeed/dxfeed-graal-cxx-api/wiki)

## Overview

### Reasons for the New CXX API Repository

The old version of [dxFeed C API](https://github.com/dxFeed/dxfeed-c-api), has
several [architectural restrictions](#architectural-restrictions-and-other-limitations-of-the-old-version)
that prevent us from providing a state-of-the-art technological solution.

### Benefits of the New Version

- 🚀 Increased performance
- 🌌 Wider functionality
- ♊ Identical programming interfaces to our best API
- 👍 Higher quality of support and service

### Milestones

Feature development has already stopped for the [old version](https://github.com/dxFeed/dxfeed-c-api) of dxFeed C
API.

The old version will be considered deprecated, and at the end of 2024, we plan to end the service. If you’re already our customer and have difficulty with a future transition, please contact us via our customer portal.

### Migration

To help you rewrite the existing API calls, we’ve prepared [samples](#samples) demonstrating how to work with the new
API and how several functionalities are implemented. More examples will follow. The table below shows the sample mapping
between the old and new versions.

Our support team on our [customer portal](https://jira.in.devexperts.com/servicedesk/customer/portal/1/create/122) is
ready to answer any questions and help with the transition.

### Implementation Details

We use [GraalVM Native Image](https://www.graalvm.org/latest/reference-manual/native-image/) technology and specially
written code that *wraps* Java methods into native ones
to get dynamically linked libraries for different platforms (Linux, macOS, and Windows) based on
the [latest Java API package](https://dxfeed.jfrog.io/artifactory/maven-open/com/devexperts/qd/dxfeed-api/).

Then, the resulting dynamic link library (dxFeed Graal-native) is used through
C [ABI](https://en.wikipedia.org/wiki/Application_binary_interface) (application binary interface),
and we write programming interfaces that describe our business model (similar to Java API).

As a result, we get a full-featured, similar performance as with Java API.
Regardless of the language, writing the final application logic using API calls will be very similar (only the syntax
will be amended, *"best practices"*, specific language restrictions).

Below is a scheme of this process:

![API scheme](docs/images/scheme_light.svg#gh-light-mode-only)
![API scheme](docs/images/scheme_dark.svg#gh-dark-mode-only)

### Architectural Restrictions and Other Limitations of the Old Version

| # | Limitation                                                                                                                                                                                                                                                                                                                                         | How It’s Solved in the New Version                                                                                                                                                                                                                                                       |
|:-:|----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| 1 | Single-threaded architecture limiting throughput                                                                                                                                                                                                                                                                                                   | Based on the Java API, each subscription object ([DXFeedSubscription](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeedSubscription.html)) *can* run on its own thread                                                                                                            |
| 2 | User code in event callbacks (for example, [dxf_event_listener_t](https://docs.dxfeed.com/c-api/group__event-data-structures-event-subscription-stuff.html#gac8bcb70cd4c8857f286f4be65e9522c6)) is executed in the socket read thread, which can significantly reduce throughput                                                                   | Socket processing threads and callback threads are separated                                                                                                                                                                                                                             |
| 3 | In event callbacks, one market event type and one data portion always arrive (excluding snapshot subscription), which increases the load on the CPU with a large amount of incoming data                                                                                                                                                           | Event callbacks can receive different market event types, and more than one by batch                                                                                                                                                                                                     |
| 4 | It’s impossible to subscribe to data without getting [regionals](https://kb.dxfeed.com/en/data-model/exchange-codes.html) (if it is available for the market event) or only for a certain regional                                                                                                                                                 | `subscription->addSymbols({"AAPL"});` - [composite](https://kb.dxfeed.com/en/data-model/qd-model-of-market-events.html#quote-47603)<br>`subscription->addSymbols({"AAPL&Q"});` - [regional](https://kb.dxfeed.com/en/data-model/qd-model-of-market-events.html#quote-x--regional-quote-) |
| 5 | It’s impossible to subscribe to `Order` event (excluding snapshot subscription) without getting: all [sources](https://kb.dxfeed.com/en/data-model/qd-model-of-market-events.html#order-x), `Order` by `Quote` (including regionals), Order by [MarketMaker](https://kb.dxfeed.com/en/data-model/qd-model-of-market-events.html#marketmaker-47603) | `subscription->addSymbols(IndexedEventSubscriptionSymbol::create("AAPL", OrderSource::NTV));` - [OrderSource](https://github.com/dxFeed/dxfeed-graal-cxx-api/blob/main/include/dxfeed_graal_cpp_api/event/market/OrderSource.hpp) determines which data is being subscribed to    |
| 6 | Data is mixed up when creating two subscriptions (regular and time series) for the same market event type. Both regular and time series data go to both subscriptions                                                                                                                                                                              | Each subscription instance receives only the data requested                                                                                                                                                                                                                              |
| 7 | Each subsequent request for the same symbol set in a subscription instance overwrites the existing one in another subscription instance                                                                                                                                                                                                            | Subscription instances and the data they receive are independent of each other                                                                                                                                                                                                           |
| 8 | Removing a symbol from one subscription instance caused it to be removed from all others                                                                                                                                                                                                                                                           | Subscription instances and the data they receive are independent of each other                                                                                                                                                                                                           |
| 9 | Incorrect behavior when reading from a file (if a market event in the file has not been subscribed to). Reading from a file always occurs at maximum speed. The supported format is binary only                                                                                                                                                    | `endpoint->connect("file:tape.txt[format=text]");` - processing a text file with at it's "real" speed by timestamps<br>`endpoint->connect("file:tape.bin[format=binary,speed=max]");` - processing a binary file with max speed                                                          |

## Documentation

Find useful information in our self-service dxFeed Knowledge Base or CXX API documentation:

- [dxFeed Graal C/C++ API documentation](https://dxfeed.github.io/dxfeed-graal-cxx-api/)
- [Troubleshooting](TROUBLESHOOTING.md): no data, connection errors, latency, what is restored after a reconnect
- [Performance](PERFORMANCE.md): where the time goes, the variants of the SDK, batches, threads, the allocator
- [Data Model](DATA_MODEL.md): conflated events, event flags and snapshots, `NaN`, time precision, order sources
- [C API Design](C_API.md): the contract of the preliminary C API: errors, handles, callbacks, `NULL` arguments,
  endpoint states
- [dxFeed Knowledge Base](https://kb.dxfeed.com/index.html?lang=en)
  * [Getting Started](https://kb.dxfeed.com/en/getting-started.html)
  * [Troubleshooting](https://kb.dxfeed.com/en/troubleshooting-guidelines.html)
  * [Market Events](https://kb.dxfeed.com/en/data-model/dxfeed-api-market-events.html)
  * [Event Delivery contracts](https://kb.dxfeed.com/en/data-model/model-of-event-publishing.html#event-delivery-contracts)
  * [dxFeed API Event classes](https://kb.dxfeed.com/en/data-model/model-of-event-publishing.html#dxfeed-api-event-classes)
  * [Exchange Codes](https://kb.dxfeed.com/en/data-model/exchange-codes.html)
  * [Order Sources](https://kb.dxfeed.com/en/data-model/qd-model-of-market-events.html#order-x)
  * [Order Book reconstruction](https://kb.dxfeed.com/en/data-model/dxfeed-order-book/order-book-reconstruction.html)
  * [Symbology Guide](https://kb.dxfeed.com/en/data-model/symbology-guide.html)

### C API

The library also has a C API: the `dxfc_` functions of `include/dxfeed_graal_c_api/api.h`, in a library of its own,
`dxFeedGraalCApi` (`dxfcxx::dxfc` and `dxfcxx::dxfc_static` in CMake, see [Installation](#installation)). It is
preliminary: its functions and binary interface may change in a minor release until a version of it is declared ready,
and today it covers only system properties and endpoints. Take `dxfc_` to write a C program, or a binding of your own,
without managing Graal isolates; it is the successor of the old dxFeed C API. To build a wrapper for another language
that needs the whole Java API and its own control over isolates, take the C API of the Graal Native SDK, the
`dxfg_v4_` functions. The rules of the `dxfc_` functions are in [C API Design](C_API.md).

## Requirements

### Windows

Only x64 versions are supported.

| OS                                    | Version        | Architectures |
|---------------------------------------|----------------|---------------|
| [Windows][Windows-client]             | 8, 8.1         | x64           |
| [Windows 10][Windows-client]          | Version 1607+  | x64           |
| [Windows 11][Windows-client]          | Version 22000+ | x64           |
| [Windows Server][Windows-Server]      | 2012+          | x64           |
| [Windows Server Core][Windows-Server] | 2012+          | x64           |
| [Nano Server][Nano-Server]            | Version 1809+  | x64           |

#### Requirements

* [Visual C++ Redistributable for Visual Studio 2015][vc_redist], except for the `-static-mt` archives (see
  [Windows without the Visual C++ Redistributable](#windows-without-the-visual-c-redistributable))

[Windows-client]: https://www.microsoft.com/windows/

[Windows-Server]: https://learn.microsoft.com/windows-server/

[Nano-Server]: https://learn.microsoft.com/windows-server/get-started/getting-started-with-nano-server

[vc_redist]: https://aka.ms/vs/17/release/vc_redist.x64.exe

### Linux

x64 and aarch64 (arm64) versions are prebuilt.

#### libc compatibility

- [glibc][glibc]: 2.28+ and the `libstdc++` of GCC 8+: Oracle Linux / RHEL 8+, Debian 10+, Ubuntu 20.04+. Every
  release is checked on Oracle Linux 8 and Ubuntu 22.04.
- [musl][musl]: temporarily unsupported

#### libpthread compatibility

A symlink on `libpthread.so`, `libpthread.so.0`, or `libcoreclr.so` must exist.

[glibc]: https://www.gnu.org/software/libc/

[musl]: https://musl.libc.org/

### macOS

| OS             | Version | Architectures |
|----------------|---------|---------------|
| [macOS][macOS] | 10.15+  | x64           |
| [macOS][macOS] | 11+     | Arm64         |

[macOS]: https://support.apple.com/macos

## Installation

Examples of how to install the library and integrate with the library can be
found [here](https://github.com/dxFeed/dxfeed-graal-cxx-api-samples).

The API is delivered as a shared library and a static one, built from the sources or unpacked from the `Lib` archive
of a release:

| File                     | Windows                                                | Linux                                    | macOS                                     |
|--------------------------|--------------------------------------------------------|------------------------------------------|-------------------------------------------|
| Shared library           | `bin\dxFeedGraalCxxApi.dll`, `lib\dxFeedGraalCxxApi.lib` | `lib/libdxFeedGraalCxxApi.so.<major>`    | `lib/libdxFeedGraalCxxApi.<major>.dylib`  |
| Static library           | `lib\dxFeedGraalCxxApi_static.lib`                     | `lib/libdxFeedGraalCxxApi_static.a`      | `lib/libdxFeedGraalCxxApi_static.a`       |
| C API, shared            | `bin\dxFeedGraalCApi.dll`, `lib\dxFeedGraalCApi.lib`   | `lib/libdxFeedGraalCApi.so.<abi>`        | `lib/libdxFeedGraalCApi.<abi>.dylib`      |
| C API, static            | `lib\dxFeedGraalCApi_static.lib`                       | `lib/libdxFeedGraalCApi_static.a`        | `lib/libdxFeedGraalCApi_static.a`         |
| dxFeed Graal Native SDK  | `bin\DxFeedGraalNativeSdk.dll`, `lib\DxFeedGraalNativeSdk.lib` | `lib/libDxFeedGraalNativeSdk.so` | `lib/libDxFeedGraalNativeSdk.dylib`       |

`<major>` is the major version of the release; `<abi>` is the major version of the C API (`DXFC_API_VERSION_MAJOR`),
and while it is `0` also the minor one, for example `0.1` (see [C API Design](C_API.md)).

The archives of a release are `.tar.gz` on Linux and macOS, which keeps the unversioned library names as links, and
`.zip` on Windows. They use `lib/`. Installed from the sources, the libraries go to the `CMAKE_INSTALL_LIBDIR` of
`GNUInstallDirs`, which is `lib64` on the Red Hat family of Linux distributions; `-DCMAKE_INSTALL_LIBDIR=lib` keeps
`lib/`.

All the libraries of the API load the library of the dxFeed Graal Native SDK at run time: ship it with your program,
next to it or in the search path of the dynamic loader (`PATH`, `RPATH`/`RUNPATH`, `LD_LIBRARY_PATH`), and the shared
library of the API too when you use one. The major version in the name of a shared library changes with every
incompatible change of its interface, except the C API: while it is preliminary, its major version stays `0` and a
minor release may change it (see [C API Design](C_API.md)). No library passes its compiler options to your code:
compile it with your own.

### With CMake

The targets are the same in all the ways below: `dxfcxx::dxfcxx` (the shared library), `dxfcxx::static` (the static
library) and `dxfcxx::graal` (the SDK library); for the [C API](#c-api), `dxfcxx::dxfc` and `dxfcxx::dxfc_static`.
They give your target the include directory and the definitions it needs, such as `DXFCPP_USE_DLLS` with the shared
library.

An installed or unpacked package (`CMAKE_PREFIX_PATH` points to it):

```cmake
find_package(dxFeedGraalCxxApi CONFIG REQUIRED)
target_link_libraries(app PRIVATE dxfcxx::dxfcxx) # or dxfcxx::static
```

The sources, by `FetchContent` or as a directory of your project:

```cmake
include(FetchContent)
FetchContent_Declare(dxFeedGraalCxxApi URL https://github.com/dxFeed/dxfeed-graal-cxx-api/archive/refs/tags/<version>.zip)
FetchContent_MakeAvailable(dxFeedGraalCxxApi)
# or: add_subdirectory(dxfeed-graal-cxx-api)
target_link_libraries(app PRIVATE dxfcxx::static) # or dxfcxx::dxfcxx
```

As a subproject, the API builds no tests, samples or tools and installs nothing (`-DDXFCXX_INSTALL=ON` installs it with
your project). The `-static-mt` packages have no `dxfcxx::dxfcxx` (see below).

On Windows, copy the DLLs next to your program:

```cmake
add_custom_command(TARGET app POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_RUNTIME_DLLS:app> $<TARGET_FILE_DIR:app> COMMAND_EXPAND_LISTS)
```

On Linux and macOS, the programs of your build tree find the libraries by `RUNPATH`; install them with your program and
set its `INSTALL_RPATH` (for example, `$ORIGIN/../lib`).

### With vcpkg or Conan

[vcpkg](https://vcpkg.io) and [Conan 2](https://conan.io) build the API from its sources and bring its dependencies,
the dxFeed Graal Native SDK included. The packages support Windows x64, Linux and macOS (x64 and arm64). A package has
one kind of library, shared or static, and the [C API](#c-api) of the same kind when you ask for it:

|                | Shared library                                | Static library                                          | C API               |
|----------------|-----------------------------------------------|---------------------------------------------------------|---------------------|
| vcpkg          | a dynamic triplet, such as `x64-windows`      | a static triplet, such as `x64-windows-static`, `x64-linux`, `arm64-osx` | the feature `c-api` |
| Conan          | the option `shared=True`                      | by default                                              | the option `with_c_api=True` |
| CMake targets  | `dxfcxx::dxfcxx`, `dxfcxx::dxfc`              | `dxfcxx::static`, `dxfcxx::dxfc_static`                 |                     |

In both cases your `CMakeLists.txt` finds the same package:

```cmake
find_package(dxFeedGraalCxxApi CONFIG REQUIRED)
target_link_libraries(app PRIVATE dxfcxx::static) # or dxfcxx::dxfcxx
```

**vcpkg.** Put two files next to your `CMakeLists.txt`. `vcpkg-configuration.json` adds the
[dxFeed registry](https://github.com/dxFeed/vcpkg-registry):

```json
{
  "default-registry": {
    "kind": "git",
    "repository": "https://github.com/microsoft/vcpkg",
    "baseline": "5cad5d02c2d9e42995c440b56e9a99a9e164fe05"
  },
  "registries": [
    {
      "kind": "git",
      "repository": "https://github.com/dxFeed/vcpkg-registry",
      "baseline": "124daef7e34c32f4cd38df1bef0b9ef162640919",
      "packages": ["dxfeed-*", "ttldtor-*"]
    }
  ]
}
```

`vcpkg.json` names the package (without the C API, just `"dependencies": ["dxfeed-graal-cxx-api"]`):

```json
{
  "dependencies": [
    { "name": "dxfeed-graal-cxx-api", "features": ["c-api"] }
  ]
}
```

A baseline is a commit of the registry, which sets the versions of the packages: `vcpkg x-update-baseline` moves both
to the latest ones. Build with the toolchain file of vcpkg, which installs the packages:

```shell
cmake -B build -DCMAKE_BUILD_TYPE=Release "-DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake"
cmake --build build --config Release
```

The default triplet is `x64-windows` on Windows, so link `dxfcxx::dxfcxx` there, and a static one on Linux and macOS;
`-DVCPKG_TARGET_TRIPLET=<triplet>` chooses another. `x64-windows-static` has the static C runtime: set
`CMAKE_MSVC_RUNTIME_LIBRARY` to `MultiThreaded$<$<CONFIG:Debug>:Debug>` in your project.

**Conan.** The [dxFeed recipes](https://github.com/dxFeed/conan-recipes) need no server: Conan (2.2 or newer) reads
them from a clone. Keep the `conancenter` remote, the other dependencies come from it.

```shell
git clone https://github.com/dxFeed/conan-recipes.git
conan remote add dxfeed ./conan-recipes --type=local-recipes-index
```

`conanfile.txt` next to your `CMakeLists.txt`:

```ini
[requires]
dxfeed-graal-cxx-api/[>=9.2 <10]

[options]
dxfeed-graal-cxx-api/*:with_c_api=True

[generators]
CMakeDeps
CMakeToolchain
```

The API needs C++20, in your Conan profile or on the command line (no profile yet: run `conan profile detect` first):

```shell
conan install . --output-folder=build --build=missing -s compiler.cppstd=20
cmake -B build -DCMAKE_BUILD_TYPE=Release "-DCMAKE_TOOLCHAIN_FILE=build/conan_toolchain.cmake"
cmake --build build --config Release
```

The SDK library is shared in every package, and your program loads it at run time. In the build tree, vcpkg copies the
DLLs next to the program on Windows and sets the `RUNPATH` on Linux and macOS. With Conan, first load the environment
that finds the library: `. build/conanrun.sh`, or `build\conanrun.bat` in the Windows command prompt. The READMEs of the
two repositories tell more.

### Without CMake

Add the `include` directory to the include path and link the libraries of the table above:

- The shared library: define `DXFCPP_USE_DLLS` (required on Windows, and on Linux and macOS when your code is compiled
  with `-fvisibility=hidden`), link `lib\dxFeedGraalCxxApi.lib` (Windows) or `-ldxFeedGraalCxxApi` (Linux, macOS),
  ship the shared library and the SDK library.
- The static library: do not define `DXFCPP_USE_DLLS`, link the static library and the SDK library
  (`lib\DxFeedGraalNativeSdk.lib`, `-lDxFeedGraalNativeSdk`), and `-lpthread` on Linux; ship the SDK library.
- A package built with `DXFCXX_FEATURE_STACKTRACE=ON` (the releases) links its static library with Boost.Stacktrace:
  link `lib/libboost_stacktrace_backtrace.a -ldl -lbacktrace` (Linux), `lib/libboost_stacktrace_addr2line.a -ldl`
  (macOS) or `lib\boost_stacktrace_windbg.lib ole32.lib dbgeng.lib` (Windows) too, whichever is in `lib`.
- The shared library of the C API: link `lib\dxFeedGraalCApi.lib` (Windows) or `-ldxFeedGraalCApi` (Linux, macOS),
  ship it and the SDK library. No definitions are needed.
- The static library of the C API: link `dxFeedGraalCApi_static` before the static C++ library, then the libraries
  of the static C++ library above. It contains C++ code: on Linux and macOS, link a C program with the C++ compiler
  (`g++`, `clang++`) or add its standard library (`-lstdc++`, `-lc++`).
- MSVC: compile C++ code with `/std:c++20 /EHsc`; `/utf-8` is not needed.

### Windows without the Visual C++ Redistributable

The `dxFeedGraalCxxApi-<version>-x86_64-windows-<build type>-static-mt.zip` archives are built with the static C
runtime and need no Visual C++ Redistributable. Compile your code with `/MT` (`/MTd` with the `Debug` archive) and
`/std:c++20`, with Visual Studio 2022 17.14 or newer (MSVC 14.44 or newer): an older linker or standard library does
not link the static libraries of the archive. Link the static C++ API in one of two ways:

| Way                     | Link                                                                                                             | Ship next to your exe or dll   |
|-------------------------|------------------------------------------------------------------------------------------------------------------|--------------------------------|
| Static C++ API, SDK DLL | `lib\dxFeedGraalCxxApi_static.lib`, `lib\DxFeedGraalNativeSdk.lib`                                               | `bin\DxFeedGraalNativeSdk.dll` |
| Single exe or dll       | `lib\dxFeedGraalCxxApi_static.lib`, `lib\DxFeedGraalNativeSdk_static.lib`, the libraries of `lib\link-flags.txt` | nothing                        |

The single exe or dll depends only on Windows DLLs and adds about 90 MB. `lib\link-flags.txt` lists the Windows
libraries one per line (`psapi.lib`, `winhttp.lib`, `ws2_32.lib`, etc.), so `cl` takes it as a response file:
`@lib\link-flags.txt`. The `Debug` archive contains the same SDK libraries as the other archives: they do not depend
on the C runtime variant.

These archives have no `dxFeedGraalCxxApi.dll`: with the static C runtime, the DLL and your code would each have their
own C runtime, and the interface of the C++ API passes standard library objects (`std::string`, `std::shared_ptr`,
etc.) between them. The shared library of the C API, `dxFeedGraalCApi.dll`, passes no such objects and is in these
archives too. To build the libraries yourself, use the static-mt Full Source Bundle (see "Full Source Bundles" in
[HOW_TO_BUILD.md](HOW_TO_BUILD.md)).

With CMake, `find_package(dxFeedGraalCxxApi CONFIG)` gives `dxfcxx::static` (the first way) and `dxfcxx::graal`, and
for the C API `dxfcxx::dxfc` and `dxfcxx::dxfc_static`; set `CMAKE_MSVC_RUNTIME_LIBRARY` to
`MultiThreaded$<$<CONFIG:Debug>:Debug>` in your project.

For example, a `build.cmd` run from the x64 Native Tools Command Prompt (`%1` is the unpacked archive):

```bat
@echo off
set "A=%~f1"

rem Static C++ API, SDK DLL
cl /nologo /std:c++20 /MT /EHsc /I "%A%\include" main.cpp "%A%\lib\dxFeedGraalCxxApi_static.lib" ^
    "%A%\lib\DxFeedGraalNativeSdk.lib" /Fe:main.exe || exit /b 1
copy /y "%A%\bin\DxFeedGraalNativeSdk.dll" . >nul

rem Single exe
cl /nologo /std:c++20 /MT /EHsc /I "%A%\include" main.cpp "%A%\lib\dxFeedGraalCxxApi_static.lib" ^
    "%A%\lib\DxFeedGraalNativeSdk_static.lib" @"%A%\lib\link-flags.txt" /Fe:main-single.exe
```

### Verifying a download

From v9 on, each archive of a release has an SBOM next to it: `<archive name without .zip or .tar.gz>.cdx.json` (CycloneDX 1.6
JSON). It lists what the archive contains: the C++ libraries of the archive, the Graal Native SDK with the GraalVM and
the JDK that built it and the Java libraries of the SDK, with their versions, licenses and links.

`SHA256SUMS` of the release has the SHA-256 of every archive and SBOM. Download it to the directory of the archives
and check them:

```shell
sha256sum -c SHA256SUMS --ignore-missing    # Linux
shasum -a 256 -c SHA256SUMS --ignore-missing # macOS
```

On Windows, compare the output of `Get-FileHash <archive>` (PowerShell) with the line of the archive in `SHA256SUMS`.

The files listed in `SHA256SUMS` also have a build provenance attestation: it shows that the file was built by the
release workflow of this repository, and from which commit. Check it with the GitHub CLI:

```shell
gh attestation verify dxFeedGraalCxxApi-<version>-<platform>-Release.tar.gz --repo dxFeed/dxfeed-graal-cxx-api
```

## Usage

### How to connect to QD endpoint

To use the dynamic library define the `DXFCPP_USE_DLLS` preprocessor directive.

```cpp
#include <iostream>
#include <dxfeed_graal_cpp_api/api.hpp>

int main() {
    using namespace dxfcpp;
    
    // For token-based authorization, use the following address format:
    // "demo.dxfeed.com:7300[login=entitle:token]"
    auto endpoint = DXEndpoint::newBuilder()
            ->withProperty("dxfeed.address", "demo.dxfeed.com:7300")
            ->build();
    
    // Another way to connect the endpoint.
    // auto endpoint = DXEndpoint::create()->connect("demo.dxfeed.com:7300");
    
    auto subscription = endpoint->getFeed()->createSubscription(Quote::TYPE);
    
    subscription->addEventListener([](auto&& events) {
        for (auto&& e : events) {
            std::cout << e << "\n";
        }
    });
    
    subscription->addSymbols({"AAPL"});
    
    std::cin.get();
}
```

<details>
<summary>Output</summary>
<br>

```
I 221219 224811.681 [main] QD - Using QDS-3.313+file-UNKNOWN+mars-UNKNOWN+monitoring-UNKNOWN+tools-UNKNOWN, (C) Devexperts
I 221219 224811.695 [main] QD - Using scheme com.dxfeed.api.impl.DXFeedScheme DH2FdjP0DtOEIOAbE4pRVpmJsPnaZzAo1mICPJ6b06w
I 221219 224812.010 [main] QD - qd with collectors [Ticker, Stream, History]
I 221219 224812.017 [main] ClientSocket-Distributor - Starting ClientSocketConnector to demo.dxfeed.com:7300
I 221219 224812.017 [demo.dxfeed.com:7300-Reader] ClientSocketConnector - Resolving IPs for demo.dxfeed.com
I 221219 224812.021 [demo.dxfeed.com:7300-Reader] ClientSocketConnector - Connecting to 208.93.103.170:7300
I 221219 224812.170 [demo.dxfeed.com:7300-Reader] ClientSocketConnector - Connected to 208.93.103.170:7300
D 221219 224812.319 [demo.dxfeed.com:7300-Reader] QD - Distributor received protocol descriptor multiplexor@WQMPz [type=qtp, version=QDS-3.306, opt=hs, mars.root=mdd.demo-amazon.multiplexor-demo1] sending [TICKER, STREAM, HISTORY, DATA] from 208.93.103.170
Quote{AAPL, eventTime=0, time=20221219-223311.000, timeNanoPart=0, sequence=0, bidTime=20221219-223311, bidExchange=Q, bidPrice=132.16, bidSize=2, askTime=20221219-223311, askExchange=K, askPrice=132.17, askSize=10}
Quote{AAPL, eventTime=0, time=20221219-223312.000, timeNanoPart=0, sequence=0, bidTime=20221219-223312, bidExchange=Q, bidPrice=132.16, bidSize=6, askTime=20221219-223312, askExchange=K, askPrice=132.17, askSize=10}
Quote{AAPL, eventTime=0, time=20221219-223312.000, timeNanoPart=0, sequence=0, bidTime=20221219-223312, bidExchange=K, bidPrice=132.16, bidSize=10, askTime=20221219-223312, askExchange=V, askPrice=132.17, askSize=4}
```

</details>

### How to connect to dxLink

```cpp
#include <iostream>
#include <dxfeed_graal_cpp_api/api.hpp>

int main() {
    using namespace dxfcpp;
    
    // Enable experimental feature.
    System::setProperty("dxfeed.experimental.dxlink.enable", "true");
    // Set scheme for dxLink.
    System::setProperty("scheme", "ext:opt:sysprops,opt:dxprops,resource:dxlink.xml");
    
    // For token-based authorization, use the following address format:
    // "dxlink:wss://demo.dxfeed.com/market-data/dxlink-ws[login=dxlink:token]"
    auto endpoint = DXEndpoint::newBuilder()
            ->withProperty("dxfeed.address", "dxlink:wss://demo.dxfeed.com/market-data/dxlink-ws")
            ->build();
    
    // Another way to connect the endpoint.
    // auto endpoint = DXEndpoint::create()->connect("dxlink:wss://demo.dxfeed.com/market-data/dxlink-ws");
    
    auto subscription = endpoint->getFeed()->createSubscription(Quote::TYPE);
    
    subscription->addEventListener([](auto&& events) {
        for (auto&& e : events) {
            std::cout << e << "\n";
        }
    });
    
    subscription->addSymbols({"AAPL"});
    
    std::cin.get();
}
```

<details>
<summary>Output</summary>
<br>

```
I 231130 154554.594 [main] QD - Using QDS-3.325+file-UNKNOWN, (C) Devexperts
I 231130 154554.602 [main] QD - Using scheme com.dxfeed.api.impl.DXFeedScheme slfwemJduh1J7ibvy9oo8DABTNhNALFQfw0KmE40CMI
I 231130 154555.094 [main] MARS - Started time synchronization tracker using multicast 239.192.51.45:5145 with gixCx
I 231130 154555.100 [main] MARS - Started JVM self-monitoring
I 231130 154555.100 [main] QD - monitoring with collectors [Ticker, Stream, History]
I 231130 154555.103 [main] QD - monitoring DXEndpoint with dxfeed.address=dxlink:wss://demo.dxfeed.com/market-data/dxlink-ws
I 231130 154555.105 [main] DxLinkClientWebSocket-Distributor - Starting DxLinkClientWebSocketConnector to wss://demo.dxfeed.com/market-data/dxlink-ws
I 231130 154555.107 [wss://demo.dxfeed.com/market-data/dxlink-ws-Writer] DxLinkClientWebSocket-Distributor - Connecting to wss://demo.dxfeed.com/market-data/dxlink-ws
I 231130 154556.640 [wss://demo.dxfeed.com/market-data/dxlink-ws-Writer] DxLinkClientWebSocket-Distributor - Connected to wss://demo.dxfeed.com/market-data/dxlink-ws
D 231130 154557.801 [oioEventLoopGroup-2-1] QD - Distributor received protocol descriptor [type=dxlink, version=0.1-0.18-20231017-133150, keepaliveTimeout=120, acceptKeepaliveTimeout=5] sending [] from wss://demo.dxfeed.com/market-data/dxlink-ws
D 231130 154557.802 [oioEventLoopGroup-2-1] QD - Distributor received protocol descriptor [type=dxlink, version=0.1-0.18-20231017-133150, keepaliveTimeout=120, acceptKeepaliveTimeout=5, authentication=] sending [] from wss://demo.dxfeed.com/market-data/dxlink-ws
Quote{AAPL, eventTime=0, time=20231130-152903.000, timeNanoPart=0, sequence=0, bidTime=20231130-152903, bidExchange=P, bidPrice=189.9, bidSize=5.0, askTime=20231130-152854, askExchange=K, askPrice=189.98, askSize=10.0}
```

</details>

To familiarize with the dxLink protocol, please click [here](https://demo.dxfeed.com/market-data/dxlink-ws/debug/#/protocol).

### Authentication

A token or a user and a password can be part of the address: `host:port[login=entitle:<token>]` or
`host:port[user=<user>,password=<password>]`. To renew a token without a restart, connect through a `LoginHandler` (an experimental API):
a named source of the tokens that answers the login requests of the servers from a C++ function. The function runs on
the thread that reads the connection and must not block, so a token that takes time is fetched on another thread,
which then answers the request:

```cpp
auto handler = LoginHandler::create([](const std::shared_ptr<LoginRequest> &request, const std::string &reason) {
    std::thread([request] {
        request->complete(AuthToken::createBearerToken(fetchToken())); // the token service of the application
    }).detach();
});
auto endpoint = DXEndpoint::create();

// host:port[login=callback:<the name of the handler>]; a dxLink address works the same way.
endpoint->connect(handler->address("demo.dxfeed.com:7300"));

// Later, before the token expires: the next login sends the new token, reconnect() switches to it at once.
handler->setToken(AuthToken::createBearerToken(fetchToken()));
endpoint->reconnect();
```

Keep the handler while an endpoint is connected through it: close the endpoint first, then destroy the handler.
Since SDK 3.20 the value `callback:<name>` of the `login` property always selects the handler with that name, and
connect() throws an exception if there is none; before, it was a basic login of the user `callback`.
See [LoginHandlerSample](samples/cpp/API/LoginHandlerSample/src/main.cpp).

### Versions and addresses in the log

When there is no data, start with the [Diagnose](#tools) command of the Tools: it checks the way to the data step by
step and prints a verdict.

```shell
Tools Diagnose demo.dxfeed.com:7300 Quote,Trade AAPL,IBM --report diagnose.txt
```

It prints the versions, resolves each host to its IP addresses and tries a TCP connect to each, connects an endpoint and
prints its states and connection errors, subscribes for 10 seconds (`--duration`) and prints the first events, the
number of events per type, the time of the last event per symbol and the delay of the events. The verdict:

- `DATA`: the events came for all types and symbols; `PARTIAL DATA`: for some of them (the others are listed);
- `CONNECTED, NO DATA`: connected, but no events: likely not entitled or not in the endpoint filter; check the endpoint
  IPF (a symbol that does not trade now is silent too);
- `CANNOT CONNECT`: with the last connection error; `CANNOT RESOLVE`: the host name does not resolve.

`--compare <address2>` runs the same check for a second address and compares the two. `--report <file>` writes the
output to a file that can be attached to a question to the support: logins, passwords and tokens are hidden. The exit
code is 0 for `DATA` and 2 to 5 for the other verdicts. The next steps for each verdict, the connection errors and
what the endpoint restores after a reconnect are in [Troubleshooting](TROUBLESHOOTING.md).

When a question goes to the support, start with these lines of the output of the program:

- `[dxfcpp] INFO #1 DXEndpoint: dxFeed Graal C++ API v9.0.0, dxFeed Graal Native SDK 3.21.1, Windows x86_64(16 cores)`:
  the versions and the platform, written to `stderr` once per process when the first
  endpoint is created (through `ErrorManager`, see its documentation to redirect or turn off the output);
- `Using QDS-<version>, (C) Devexperts`: the version of QD inside the SDK;
- `DXEndpoint is loading properties from <file>` and `<name> DXEndpoint with dxfeed.address=<address>`: the
  properties file (`dxfeed.properties`) and the address that the endpoint uses.

`DXEndpoint::connect` takes a QD address such as `demo.dxfeed.com:7300[login=entitle:token]` or
`dxlink:wss://...`. An `http(s)://` or `ws(s)://` URL (REST, CometD, IPF) is not an address of an endpoint: `connect`
throws `InvalidArgumentException` with the expected form.

## Tools

[Tools](https://github.com/dxFeed/dxfeed-graal-cxx-api/blob/main/tools/Tools/)
is a collection of utilities that allow you to subscribe to various market events for the specified symbols. The tools
can
be downloaded from [Release](https://github.com/dxFeed/dxfeed-graal-cxx-api/releases):

* [Diagnose](https://github.com/dxFeed/dxfeed-graal-cxx-api/blob/main/tools/Tools/src/Diagnose/DiagnoseTool.hpp)
  checks the way to the data of an address step by step (DNS, TCP, the endpoint, the events) and prints a verdict with a
  hint: the first step when there is no data (see [Versions and addresses in the log](#versions-and-addresses-in-the-log))
* [Connect](https://github.com/dxFeed/dxfeed-graal-cxx-api/blob/main/tools/Tools/src/Connect/ConnectTool.hpp)
  connects to the specified address(es) and subscribes to the specified events with the specified symbol
* [Dump](https://github.com/dxFeed/dxfeed-graal-cxx-api/blob/main/tools/Tools/src/Dump/DumpTool.hpp)
  dumps all events received from address. This was designed to retrieve data from a file
* [PerfTest](https://github.com/dxFeed/dxfeed-graal-cxx-api/blob/main/tools/Tools/src/PerfTest/PerfTestTool.hpp)
  connects to the specified address(es) and calculates performance counters (events per second, memory usage, CPU usage,
  etc.)
* [LatencyTest](https://github.com/dxFeed/dxfeed-graal-cxx-api/blob/main/tools/Tools/src/LatencyTest/LatencyTestTool.hpp)
  connects to the specified address(es) and calculates latency
* [Qds](https://github.com/dxFeed/dxfeed-graal-cxx-api/blob/main/tools/Tools/src/Qds/QdsTool.hpp)
  collection of tools ported from the Java qds-tools
* [NetTest](#nettest) publishes generated events or receives them and measures the end-to-end lag, by the NetTest
  specification of the Graal Native SDK

On macOS, it might be required to remove the quarantine attribute to run certain tools:
```shell
sudo /usr/bin/xattr -r -d com.apple.quarantine <directory_with_tools>
```

### NetTest

`Tools NetTest` is the C++ API tool of the NetTest specification `nettest/1` of the Graal Native SDK 3.20.0
(`docs/wrapper-guide/nettest.md` of the SDK sources): the command line, the output lines, the summary file, the
`/metrics` endpoint and the exit codes are those of the NetTest of the other APIs, so one stand runs and compares them.
`Tools NetTest --help` prints the options. For example, a producer at 500,000 events per second and a consumer of the
stream contract with the summary of each side:

```shell
Tools NetTest p :7001 -S 100000 -c stream -r */500k --duration 5m --summary producer.json
Tools NetTest c 127.0.0.1:7001 -S 100000 -c stream --warmup 30s --duration 5m --summary consumer.json
```

`--event` selects the event type: `Trade` (the default), `TimeAndSale` or `Quote`. Quote, like Trade, has the `ticker`
contract and is conflated by the `FEED` role; the consumer measures its lag from its time (the later of the bid and ask
times, in milliseconds) and its nanosecond part.

`--delivery` selects how the consumer takes the events: `listener` (the default) or `poll`. With `poll`, each instance
creates an `EventQueue` on its subscription before the symbols and polls it from a thread of its own, with a timeout of
100 ms and up to 4096 events per call; a call that returns events counts as a call of the listener. A failed poll ends
the run with the status `error` and exit code 1. Of the optional features of the specification, the tool has
`isolate`, `quote` and `delivery`.

The summary file and the messages on stderr hide the logins, passwords and tokens of the address and of the `-D`
system properties as Diagnose does: `127.0.0.1:7001[user=***,password=***]`, `-Ddxfeed.password=***`.

A tape (a `tape:` address on `p`, alone or in a multiple address) writes the published records to a file; it needs
`-Ddxfeed.wildcard.enable=true`. Before `p` closes its endpoints it waits until they have processed what was published,
so the tape gets the records still in its buffer. With the role `PUBLISHER` the tape drops its oldest records when it
falls behind, and `p` prints a warning at the start; with `STREAM_PUBLISHER` (`-c stream`) the publisher slows down to
the rate of the tape instead.

The `-Xmx<size>`, `-Xms<size>`, `-Xmn<size>`, `-Xss<size>` and `-XX:<option>` options go to the Graal isolate, in the
command line order, when it is created (as `System::setIsolateArguments()` does); the `DXFCPP_ISOLATE_ARGUMENTS`
environment variable adds its arguments after them. Other `-X` arguments are command line errors. An option that the isolate rejects (`-Xmx64q`, an unknown `-XX:` option)
ends the tool with exit code 2: the isolate prints its reason to stderr, and the tool adds the line
`NetTest: the isolate rejected one of the options: <the options>`.

#### Differences from the specification

- `--legacy` is not supported (`unsupported option: --legacy`, exit code 2): the C++ API has no deprecated publishing
  call.
- `--delivery` is not supported yet (exit code 2): the consumer takes the events through a listener.
- `reuse_effective` of the producer summary is always `false`: the C++ API copies the published events into the isolate, so
  `--reuse` changes only the C++ objects.
- The isolate is not torn down at the end of the run, so the options of the isolate that print at its tear-down, such
  as `-XX:+PrintGCSummary`, print nothing.

## Samples

### API

- [x] [AuthSample](samples/cpp/API/AuthSample/src/main.cpp)
  demonstrates how to connect to an endpoint that requires an authentication token,
  subscribe to market data events, and handle periodic token updates
- [x] [ConnectSample](samples/cpp/API/ConnectSample/src/main.cpp)
  demonstrates how to connect to the endpoint and subscribe to various market events
- [x] [LoginHandlerSample](samples/cpp/API/LoginHandlerSample/src/main.cpp)
  demonstrates how to connect through a login handler that fetches the token on another thread when the server asks
  for a login, and renews the token without a restart
- [x] [PrintQuoteEventsSample](samples/cpp/API/PrintQuoteEventsSample/src/main.cpp)
  is a simple demonstration of how to subscribe to the `Quote` event, using a `DxFeed` instance singleton
  and `dxfeed.properties` file
- [x] [PublishProfilesSample](samples/cpp/API/PublishProfilesSample/src/main.cpp)
  is a simple demonstration of how to publish market events
- [x] [RequestProfileSample](samples/cpp/API/RequestProfileSample/src/main.cpp)
  using address like "localhost:7700" and a symbol list "A:TEST" it connects to the running PublishProfilesSample, prints symbol profile event, and exits.
- [x] [QuoteAndTradeSample](samples/cpp/API/QuoteAndTradeSample/src/main.cpp)
  demonstrates how to create multiple event listeners and subscribe to `Quote` and `Trade` events
- [x] [ReconnectSample](samples/cpp/API/ReconnectSample/src/main.cpp)
  demonstrates how to connect to an endpoint, subscribe to market data events, handle reconnections
  and re-subscribing, connect to a list of addresses and log the state of the connectors with the last connection
  error

### Candle

- [x] [CandleSample](samples/cpp/Candle/CandleSample/src/main.cpp)
  demonstrates how to subscribe to `Candle` events from a time with the candle symbol attributes
- [x] [CandleDataSample](samples/cpp/Candle/CandleDataSample/src/main.cpp)
  demonstrates how to query the CandleData service using the `HistoryEndpoint`.
- [x] [FetchDailyCandlesSample](samples/cpp/Candle/FetchDailyCandlesSample/src/main.cpp)
  demonstrates how to fetch last N-days of candles for a specified symbol

### Console

- [x] [LastEventConsoleSample](samples/cpp/Console/LastEventConsoleSample/src/main.cpp)
  demonstrates how to subscribe to various market events with the dxFeed API, cache them in memory, and
  take snapshots of these events based on user input

### File

- [x] [ConvertTapeFileSample](samples/cpp/File/ConvertTapeFileSample/src/main.cpp)
  demonstrates how to convert one tape file to another tape file with optional intermediate processing or filtering
- [x] [FileParserSample](samples/cpp/File/FileParserSample/src/main.cpp)
  demonstrates how to read events from a tape file
- [x] [TapeWriterSample](samples/cpp/File/TapeWriterSample/src/main.cpp)
  demonstrates how to write quotes to a tape file with the experimental native tape writer, without an endpoint
- [x] [WriteTapeFileSample](samples/cpp/File/WriteTapeFileSample/src/main.cpp)
  demonstrates how to write events to a tape file

### IPF

- [x] [IpfSample](samples/cpp/IPF/IpfSample/src/main.cpp)
  is a simple demonstration of how to get Instrument Profiles
- [x] [IpfLiveSample](samples/cpp/IPF/IpfLiveSample/src/main.cpp)
  is a simple demonstration of how to get live updates for Instrument Profiles from the IPF service or a file
- [x] [OptionChainSample](samples/cpp/IPF/OptionChainSample/src/main.cpp)
  demonstrates how to build option chains, and prints quotes for nearby option strikes

### Model

- [x] [SimpleOrderBookSample](samples/cpp/Model/SimpleOrderBookSample/src/main.cpp)
  demonstrates how to build an order book of a symbol and an order source with `IndexedEventTxModel`, with the
  scope of each order and a filter by scope
- [x] [IncOrderSnapshotSample](samples/cpp/Model/IncOrderSnapshotSample/src/main.cpp)
  demonstrates how to subscribe to the Order event and handle snapshots and updates
- [x] [MultipleMarketDepthSample](samples/cpp/Model/MultipleMarketDepthSample/src/main.cpp)
  demonstrates how to use the `MarketDepthModel` to manage and display order books for multiple symbols
- [x] [PriceLevelBookSample](samples/cpp/Model/PriceLevelBookSample/src/main.cpp)
  demonstrates how to compile a price level book (market by price) that aggregates individual orders
  (market by order)
- [x] [MarketDepthModelSample](samples/cpp/Model/MarketDepthModelSample/src/main.cpp)
  demonstrates how to use the `MarketDepthModel`
- [x] [OrderBookModelSample](samples/cpp/Model/OrderBookModelSample/src/main.cpp)
  demonstrates how to use the `OrderBookModel`: the orders of all scopes, a filter by scope and a lot size; it shows
  the book as two columns, BID and ASK, redrawn in place, optionally only of the given sources (`--source`), and
  without an address it publishes a changing book to a local hub

### Schedule

- [x] [ScheduleSample](samples/cpp/Schedule/ScheduleSample/src/main.cpp)
  demonstrates how to get various scheduling information for instruments: whether the market is open at a time,
  the sessions and the holidays

### OnDemand

- [x] [OnDemandSample](samples/cpp/OnDemand/OnDemandSample/src/main.cpp)
  a sample that demonstrates how to use the dxFeed on-demand history data replay service API

### ORCS

- [x] [PriceLevelServiceClientSample](samples/cpp/Orcs/PriceLevelServiceClientSample/src/main.cpp)
  demonstrates how to get the price levels and the quotes of a symbol for a period from the Order Reconstruction
  Service (ORCS) with `PriceLevelService`

### UI

- [x] [DXFeedTimeAndSalesSample](samples/cpp/UI/DXFeedTimeAndSalesSample/src/main.cpp)
  displays the latest 30 `TimeAndSale` events and the instrument description in a cross-platform Dear ImGui window.
  It accumulates the trades of the last hour received from `TimeSeriesTxModel`; the endpoint is configured in
  `dxfeed.system.properties`. It opens with `AAPL` (or the symbol of its first argument); enter a symbol and press
  Enter (or **Subscribe**) to change the subscription.
- [x] [DXFeedCandleChartSample](samples/cpp/UI/DXFeedCandleChartSample/src/main.cpp)
  draws the candles and the volume of a symbol in a cross-platform Dear ImGui and ImPlot window.
  It reads `Candle` events from `TimeSeriesTxModel` and opens with `AAPL` (or the symbol of its first argument);
  the endpoint is configured in `dxfeed.system.properties`.
  Enter a symbol and choose a period (1m, 5m, 15m, 1h, 1D, 1W) to change the subscription.
- [x] [DXFeedMarketDepthSample](samples/cpp/UI/DXFeedMarketDepthSample/src/main.cpp)
  shows the order book of a symbol from `OrderBookModel` in a cross-platform Dear ImGui window: the bid and the ask
  orders with the exchange, the market maker, the price, the size, the scope, the source and the time, and the
  instrument description from `Profile`. It opens with `AAPL` (or the symbol of its first argument); the symbol, the
  filter and the lot size can be changed in the window.
- [x] [DXFeedPriceLevelBookSample](samples/cpp/UI/DXFeedPriceLevelBookSample/src/main.cpp)
  shows the price level book (market by price) of a symbol in a cross-platform Dear ImGui window: the bid and the ask
  levels with the total size, from the `PriceLevelBook` of the console `PriceLevelBookSample`. It opens with `AAPL` and
  the `NTV` source (or the arguments); the symbol, the source, the depth and the aggregation can be changed in the
  window.
- [x] [DXFeedTimeAndSalesTuiSample](samples/cpp/Console/DXFeedTimeAndSalesTuiSample/src/main.cpp)
  the terminal twin of `DXFeedTimeAndSalesSample` on Portals: a table of the latest 30 `TimeAndSale` events, the newest
  first, from the same store. The optional argument is the symbol (`AAPL` by default); quit with q, Esc or Ctrl+C.
  Built on Windows and Linux with C++23 (Portals does not support macOS yet).
- [x] [DXFeedCandleChartTuiSample](samples/cpp/Console/DXFeedCandleChartTuiSample/src/main.cpp)
  the terminal twin of `DXFeedCandleChartSample` on Portals: the candles and the volume of a symbol from the same
  store. The optional arguments are the symbol (`AAPL` by default) and the period (`1m`, `5m`, `15m`, `1h`, `1D`, `1W`);
  the keys 1-6 change the period; quit with q, Esc or Ctrl+C. Built on Windows and Linux with C++23.

On macOS, it might be required to remove the quarantine attribute to run certain samples:
```shell
sudo /usr/bin/xattr -r -d com.apple.quarantine <directory_with_samples>
```

## Current State

### Endpoint Roles

- [FEED](https://dxfeed.github.io/dxfeed-graal-cxx-api/d3/d03/structDXEndpoint.html#a4257e04caaa1ff898a60ece339e02810ae352a08d4fba713e5ae1e538bf27258c) connects to the remote data
  feed provider and is optimized for real-time or delayed data processing, this is a default role
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [STREAM_FEED](https://dxfeed.github.io/dxfeed-graal-cxx-api/d3/d03/structDXEndpoint.html#a4257e04caaa1ff898a60ece339e02810a08e8da2638e7a4a4dfb3d29ab5afb751) is similar to
  FEED and also connects to the remote data feed provider but is designed for bulk data parsing from files
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [PUBLISHER](https://dxfeed.github.io/dxfeed-graal-cxx-api/d3/d03/structDXEndpoint.html#a4257e04caaa1ff898a60ece339e02810a02c25714ac6e2973dfb530a7520c80ae) connects to the
  remote publisher hub (also known as multiplexor) or creates a publisher on the local
  host ([WriteTapeFile](samples/cpp/File/WriteTapeFileSample/src/main.cpp))
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [STREAM_PUBLISHER](https://dxfeed.github.io/dxfeed-graal-cxx-api/d3/d03/structDXEndpoint.html#a4257e04caaa1ff898a60ece339e02810a511c10e349c1261b726f4bf830c8a0e2) is
  similar to PUBLISHER and also connects to the remote publisher hub, but is designed for bulk data publishing
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [LOCAL_HUB](https://dxfeed.github.io/dxfeed-graal-cxx-api/d3/d03/structDXEndpoint.html#a4257e04caaa1ff898a60ece339e02810a16722a7e83ac68f9bc32cae5242046f5) is a local hub
  without the ability to establish network connections. Events published via publisher are delivered to local feed only.
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [ON_DEMAND_FEED](https://dxfeed.github.io/dxfeed-graal-cxx-api/d3/d03/structDXEndpoint.html#a4257e04caaa1ff898a60ece339e02810a4e0e3dbd8f06b71f54c84c97fea30e22) is similar
  to FEED, but it is designed to be used with OnDemandService for historical data replay only
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API

### Event Types

- [Order](https://dxfeed.github.io/dxfeed-graal-cxx-api/d5/d03/classOrder.html) is a snapshot of the full available
  market depth for a symbol
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [SpreadOrder](https://dxfeed.github.io/dxfeed-graal-cxx-api/d5/d02/classSpreadOrder.html) is a snapshot of the
  full available market depth for all spreads
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [AnalyticOrder](https://dxfeed.github.io/dxfeed-graal-cxx-api/df/d01/classAnalyticOrder.html) represents an
  extension of Order introducing analytic information, e.g., adding iceberg-related
  information to this order
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [Trade](https://dxfeed.github.io/dxfeed-graal-cxx-api/d6/d03/classTrade.html) is a snapshot of the price and size
  of the last trade during regular trading hours and an overall day
  volume and day turnover
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [TradeETH](https://dxfeed.github.io/dxfeed-graal-cxx-api/dc/d03/classTradeETH.html) is a snapshot of the price
  and size of the last trade during extended trading hours and the extended
  trading hours day volume and day turnover
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [Candle](https://dxfeed.github.io/dxfeed-graal-cxx-api/d0/d02/classCandle.html) - event with open, high, low, and
  close prices and other information for a specific period
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- `DailyCandle` - a `Candle` with the same fields under its own event type (deprecated in Java: use `Candle`)
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [Quote](https://dxfeed.github.io/dxfeed-graal-cxx-api/df/d00/classQuote.html) is a snapshot of the best bid and
  ask prices and other fields that change with each quote
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [Profile](https://dxfeed.github.io/dxfeed-graal-cxx-api/dd/d00/classProfile.html) is a snapshot that contains the
  security instrument description
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [Summary](https://dxfeed.github.io/dxfeed-graal-cxx-api/de/d02/classSummary.html) is a snapshot of the trading
  session, including session highs, lows, etc.
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [TimeAndSale](https://dxfeed.github.io/dxfeed-graal-cxx-api/d7/d02/classTimeAndSale.html) - represents a trade or
  other market event with price, like market open/close price, etc.
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [Greeks](https://dxfeed.github.io/dxfeed-graal-cxx-api/da/d02/classGreeks.html) is a snapshot of the option
  price, Black-Scholes volatility, and Greeks
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [Series](https://dxfeed.github.io/dxfeed-graal-cxx-api/d3/d00/classSeries.html) is a snapshot of computed values
  available for all options series for a given underlying symbol based on options market prices
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [TheoPrice](https://dxfeed.github.io/dxfeed-graal-cxx-api/d2/d00/classTheoPrice.html) is a snapshot of the
  theoretical option price computation that is periodically performed
  by [dxPrice](http://www.devexperts.com/en/products/price.html) model-free computation
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [Underlying](https://dxfeed.github.io/dxfeed-graal-cxx-api/de/d02/classUnderlying.html) is a snapshot of computed
  values available for an option underlying symbol based on the market’s option prices
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [Message](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/misc/Message.html) is an event with an
  application-specific attachment
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [OptionSale](https://dxfeed.github.io/dxfeed-graal-cxx-api/d1/d00/classOptionSale.html) is an event that represents
  a trade or another market event with the price (for example, market open/close price, etc.) for each option symbol
  listed under the specified Underlying
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [OtcMarketsOrder](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/OtcMarketsOrder.html) represents an
  extension of `Order` for the symbols traded on the OTC Markets
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [OrderImbalance](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/OrderImbalance.html) shows
  the imbalance between buy and sell orders during auctions
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [NuamOrder](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/custom/NuamOrder.html) is an
  extension of `Order` for the NUAM exchange
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [NuamTrade](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/custom/NuamTrade.html) is an
  extension of `Trade` for the NUAM exchange
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [NuamTimeAndSale](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/custom/NuamTimeAndSale.html) is an
  extension of `TimeAndSale` for the NUAM exchange
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [MarketMaker](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/MarketMaker.html) is the bid and ask of a
  market maker on an exchange
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [TextConfiguration](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/misc/TextConfiguration.html) is a
  configuration event with a text payload and a version
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API

### Subscription Symbols

- String is a string representation of the symbol
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [TimeSeriesSubscriptionSymbol](https://dxfeed.github.io/dxfeed-graal-cxx-api/db/d03/classTimeSeriesSubscriptionSymbol.html)
  represents subscription to time-series events
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [IndexedEventSubscriptionSymbol](https://dxfeed.github.io/dxfeed-graal-cxx-api/db/d03/classIndexedEventSubscriptionSymbol.html)
  represents subscription to a specific source of indexed events
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [WildcardSymbol.ALL](https://dxfeed.github.io/dxfeed-graal-cxx-api/d9/d00/structWildcardSymbol.html)  represents a
  *wildcard* subscription to all events of the specific event type
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [CandleSymbol](https://dxfeed.github.io/dxfeed-graal-cxx-api/dc/d01/structCandleSymbol.html)  symbol used
  with [DXFeedSubscription](https://dxfeed.github.io/dxfeed-graal-cxx-api/d7/d00/classDXFeedSubscription.html) class to
  subscribe for [Candle](https://dxfeed.github.io/dxfeed-graal-cxx-api/d0/d02/classCandle.html) events
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API

### Subscriptions & Models

- [DXFeedSubscription](https://dxfeed.github.io/dxfeed-graal-cxx-api/d7/d00/classDXFeedSubscription.html) is a subscription for
  a set of symbols and event types
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- EventQueue delivers the events of a subscription to an application thread that polls them, instead of the listeners
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [GetLastEvent](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeed.html#getLastEvent-E-)
  returns the last event for the specified event instance
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [GetTimeSeriesPromise](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeed.html#getTimeSeriesPromise-java.lang.Class-java.lang.Object-long-long-)
  requests time series events for the specified event type, symbol, and time range
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API

### IPF & Schedule

- [InstrumentProfile](https://dxfeed.github.io/dxfeed-graal-cxx-api/d3/d03/structInstrumentProfile.html) represents basic
  profile information about a market instrument
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API ([IpfSample](samples/cpp/IPF/IpfSample/src/main.cpp))
- [InstrumentProfileReader](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/ipf/InstrumentProfileReader.html) reads
  instrument profiles from the stream using Instrument Profile Format (IPF).
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [InstrumentProfileWriter](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/ipf/InstrumentProfileWriter.html) writes
  instrument profiles to a file (plain, `.zip` or `.gz` by the name) or to bytes using Instrument Profile Format (IPF).
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API ([IpfWriteSample](samples/cpp/IPF/IpfWriteSample/src/main.cpp))
- [InstrumentProfileConnection](https://dxfeed.github.io/dxfeed-graal-cxx-api/da/d03/classInstrumentProfileConnection.html)
  connects to an instrument profile URL and reads instrument profiles with support of streaming live updates.
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API
- [InstrumentProfileCollector](https://dxfeed.github.io/dxfeed-graal-cxx-api/d8/d00/classInstrumentProfileCollector.html)
  collects instrument profile updates and provides the live instrument profiles list
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API ([IpfLiveSample](samples/cpp/IPF/IpfLiveSample/src/main.cpp))
- [Schedule](https://dxfeed.github.io/dxfeed-graal-cxx-api/dc/d01/structSchedule.html) provides API to retrieve and
  explore various exchanges’ trading schedules and different financial instrument
  classes
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API ([ScheduleSample](samples/cpp/Schedule/ScheduleSample/src/main.cpp))

### Services

- [OnDemandService](https://dxfeed.github.io/dxfeed-graal-cxx-api/d3/d00/structOnDemandService.html) provides on-demand
  historical tick data replay
  controls ([OnDemandSample](samples/cpp/OnDemand/OnDemandSample/src/main.cpp))
  - [ ] dxFeed Graal C API
  - [x] dxFeed Graal C++ API

<!-- 2024-11-21 20:25 -->
