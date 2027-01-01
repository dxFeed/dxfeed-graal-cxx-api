# How To Build

## Prerequisites

- CMake
- clang, gcc or Visual Studio

## Build

```shell
mkdir build
cd build
cmake -DCMAKE_BUILD_TYPE=Release ..
cmake --build . --config Release 

```

or use the `scripts/build.sh` or `scripts/build.cmd`. Make sure that you use `command prompt for VS` on Win.

On macOS, the library is built for macOS 14.0 and later, the minimum of the arm64 Graal Native SDK, whatever the version
of the build machine is; `-DCMAKE_OSX_DEPLOYMENT_TARGET=<version>` changes it. A project that adds the library as a
subproject and a toolchain file (vcpkg and Conan have one) choose the version themselves. A build directory that was
configured before v9.3.0 keeps its version: delete it or pass the option.

## Graal Native SDK variants

The releases of the Graal Native SDK have, besides the regular archives (GraalVM Community), variants built by Oracle
GraalVM. `DXFCXX_GRAAL_NATIVE_SDK_VARIANT` selects the variant that CMake downloads:

| Value              | Archive                                               | Platforms                                                                |
|--------------------|-------------------------------------------------------|--------------------------------------------------------------------------|
| `ce` (the default) | `graal-native-sdk-<version>-<platform>.zip`           | all (see the releases page)                                              |
| `oracle`           | `graal-native-sdk-<version>-<platform>-oracle.zip`    | `amd64-linux`, `aarch64-linux`, `amd64-windows`, `aarch64-osx`           |
| `oracle-g1`        | `graal-native-sdk-<version>-<platform>-oracle-g1.zip` | `amd64-linux`, `aarch64-linux`, `aarch64-osx` (the G1 garbage collector) |

```shell
cmake -B build -DCMAKE_BUILD_TYPE=Release -DDXFCXX_GRAAL_NATIVE_SDK_VARIANT=oracle
```

- On NetTest with the SDK 3.19.0 on Windows x64, the `oracle` variant published ~20 % more events per second and
  spent ~20 % less CPU per received event than `ce`, with ~30 % lower latency. That `ce` was built with the `-O2`
  optimization level. Since the SDK 3.21.0 `ce` is built with `-O3`, as the other variants are, so the difference is
  not the same: measure it with your load.
- With `-O3` the library of `ce` is larger too: `DxFeedGraalNativeSdk.dll` is 94 MB in 3.21.0 and 56 MB in 3.20.0.
- The variants have no Debug SDK (`DXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK`) and, on Windows, no static C runtime
  (`DXFCXX_LINK_STATIC_RUNTIME`); such a combination, an unknown value or a platform without the variant fails the
  configuration. The archive of a variant is always checked against its SHA-256.
- With `oracle-g1` (SDK 3.19.0), a wrong value of a heap option among the isolate arguments
  (`System::setIsolateArguments`, `DXFCPP_ISOLATE_ARGUMENTS`), such as `-Xmx64q`, ends the process with the message of
  the SDK instead of an error of the isolate creation; the tests skip such scenarios there. The garbage collector values
  of `System::getRuntimeStatistics` are `-1` on G1, and `System::getBuildInfo(System::BUILD_INFO_GC)` may be empty.
- The Full Source Bundles and the release packages of the C++ API have the `ce` SDK only.
- `DXFG_LOCAL_ARCHIVE_PATH`, `DXFCXX_USE_DXFG_STUB` and the `DXFEED_GRAAL_NATIVE_SDK_URL` environment variable give
  the SDK themselves: the variant and the checks above are ignored then (a Full Source Bundle still takes precedence).
- The installed package sets `dxFeedGraalCxxApi_GRAAL_NATIVE_SDK_VARIANT` (`ce`, `oracle`, `oracle-g1`, or `custom`
  for an SDK from those overrides). A process loads one SDK library: do not mix libraries built with different SDKs.
- The variants are built by Oracle GraalVM, which is distributed under the
  [GraalVM Free Terms and Conditions](https://www.oracle.com/downloads/licenses/graal-free-license.html); check that
  they suit your use before you redistribute the library.

## Package managers: the installed SDK and the system dependencies

Package managers (vcpkg, Conan) build offline and bring the dependencies themselves. Two independent switches, both
`OFF` by default, make the build use them; with both `OFF` nothing changes.

- `DXFCXX_USE_INSTALLED_DXFEED_GRAAL_NATIVE_SDK=ON` - the Graal Native SDK comes from its CMake package
  (`find_package(dxfeed-graal-native-sdk <minimum version> CONFIG REQUIRED)`, the target `DxFeedGraalNativeSdk`)
  instead of a download, a Full Source Bundle or `third_party`. A package that is older than the version the library
  needs (`DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION` in `CMakeLists.txt`) fails the configuration. The SDK library is not
  installed with the C++ API, and the installed package of the C++ API finds the SDK package itself
  (`find_dependency(dxfeed-graal-native-sdk)`), so `CMAKE_PREFIX_PATH` of a program has to reach both. The switch does
  not combine with `DXFG_LOCAL_ARCHIVE_PATH`, `DXFCXX_USE_DXFG_STUB`, the `DXFEED_GRAAL_NATIVE_SDK_URL` environment
  variable, `DXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK` and `DXFCXX_GRAAL_NATIVE_SDK_VARIANT` other than `ce`: they
  fail the configuration. The tests of NetTest read a kit that only the SDK archive has: they are skipped unless
  `DXFCXX_NETTEST_KIT_DIR` gives the kit.
- `DXFCXX_USE_SYSTEM_DEPENDENCIES=ON` - the dependencies of the library come from `find_package(... REQUIRED)`, never
  from `third_party`, FetchContent or CPM: `fmt`, `utf8cpp` (utfcpp), `date`, `range-v3`, `config` (`config::config`)
  and `bits` (`bits::bits`). The targets of `utf8cpp` (`utf8cpp::utf8cpp` or `utf8cpp`), `fmt` (`fmt::fmt-header-only`,
  else the compiled `fmt::fmt`) and `range-v3` (`range-v3::range-v3` or `range-v3`) may have either name. With the
  compiled `fmt`, the installed package finds `fmt` for the users of the static library. The unit tests still use
  `doctest` from `third_party`. Boost.Stacktrace (`DXFCXX_FEATURE_STACKTRACE`) is not covered. Process and Console are
  dependencies of the Tools only and are not looked for as packages, so the Tools and the samples (which take `fmt` as
  `fmt::fmt-header-only` and `range-v3` from `third_party`) are not part of such a build: turn them off.

```shell
cmake -B build -DCMAKE_BUILD_TYPE=Release -DDXFCXX_USE_INSTALLED_DXFEED_GRAAL_NATIVE_SDK=ON \
    -DDXFCXX_USE_SYSTEM_DEPENDENCIES=ON -DFETCHCONTENT_FULLY_DISCONNECTED=ON -DDXFCXX_BUILD_SAMPLES=OFF \
    -DDXFCXX_BUILD_TOOLS=OFF -DDXFCXX_BUILD_DOC=OFF
```

Process and Console are fetched or taken from `third_party` only when `DXFCXX_BUILD_TOOLS=ON`, in any mode.

With either switch, a call of a deprecated function is a warning of GCC and Clang, not an error as in the other builds:
a package can be newer than this release of the C++ API and deprecate a function that the release still calls.

A package manager also builds one kind of library. Three switches, all `ON` by default, choose the libraries a build
makes and installs, and so the targets of its CMake package:

| Switch                        | Library and target                                                  |
|-------------------------------|---------------------------------------------------------------------|
| `DXFCXX_BUILD_SHARED_LIBRARY` | the shared library, `dxfcxx::dxfcxx`                                |
| `DXFCXX_BUILD_STATIC_LIBRARY` | the static library, `dxfcxx::static`                                |
| `DXFCXX_BUILD_C_API`          | the C API of the kinds above: `dxfcxx::dxfc`, `dxfcxx::dxfc_static` |

A library that is `OFF` is neither built by default nor installed; the unit tests, samples and Tools of the build
still build the libraries they link. Both kinds `OFF` fail the configuration. The shared library of the C API is
built on the static C++ library, which is then built but not installed. With `DXFCXX_LINK_STATIC_RUNTIME=ON` (Windows)
the shared C++ library is never installed, as in the `-static-mt` archives. `DXFCXX_INSTALL_DOCDIR` (`.` by default)
is the directory, relative to the install prefix, of the installed `README.md`, `LICENSE` and the other documents.

```shell
cmake -B build -DCMAKE_BUILD_TYPE=Release -DDXFCXX_BUILD_SHARED_LIBRARY=OFF -DDXFCXX_BUILD_C_API=ON \
    -DDXFCXX_INSTALL_DOCDIR=share/doc/dxfeed-graal-cxx-api -DDXFCXX_BUILD_UNIT_TESTS=OFF \
    -DDXFCXX_BUILD_SAMPLES=OFF -DDXFCXX_BUILD_TOOLS=OFF -DDXFCXX_BUILD_DOC=OFF
```

## Full Source Bundles (Windows x64, offline)

A release has two source bundles for Windows x64. Each has the sources and all the dependencies, the Graal Native SDK
too, so it builds without network access. They differ in the C runtime of the SDK:

| Bundle                                                                        | C runtime        | Graal Native SDK in `third_party`                                                                    |
|-------------------------------------------------------------------------------|------------------|------------------------------------------------------------------------------------------------------|
| `dxFeedGraalCxxApi-<version>-x86_64-windows-Full-Source-Bundle.zip`           | dynamic (`/MD`)  | `amd64-windows`, `amd64-windows-debug`                                                               |
| `dxFeedGraalCxxApi-<version>-x86_64-windows-Full-Source-Bundle-static-mt.zip` | static (`/MT`)   | `amd64-windows-static-crt`, `amd64-windows-debug-static-crt`, `amd64-windows-static-lib`, `amd64-windows-debug-static-lib` |

The SDK of a bundle is in `third_party/graal-native-sdk-<SDK version>-<variant>`, and CMake takes the variant that the
options select, as it does when it downloads the SDK:

- `DXFCXX_LINK_STATIC_RUNTIME` - the static C runtime: the SDK DLL with the static C runtime (`-static-crt`) and the
  static library of the SDK (`-static-lib`). It is `ON` by default with the static-mt bundle and `OFF` otherwise.
- `DXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK=ON` - the Debug SDK (`-debug`). It does not depend on the build type.

An option that needs the SDK of the other bundle fails the configuration, and the message names that bundle. Without
the SDK in `third_party` (a git checkout), CMake downloads it.

In the x64 Native Tools Command Prompt for VS 2022:

```shell
tar -xf dxFeedGraalCxxApi-<version>-x86_64-windows-Full-Source-Bundle.zip
cd dxFeedGraalCxxApi-<version>-x86_64-windows-Full-Source-Bundle
cmake -B build -A x64 -DFETCHCONTENT_FULLY_DISCONNECTED=ON -DDXFCXX_BUILD_DOC=OFF
cmake --build build --config Release
cmake --install build --config Release --prefix install
```

The static-mt bundle builds the libraries the same way; this installs the content of a `-static-mt` archive (see
"Windows without the Visual C++ Redistributable" in `README.md`):

```shell
tar -xf dxFeedGraalCxxApi-<version>-x86_64-windows-Full-Source-Bundle-static-mt.zip
cd dxFeedGraalCxxApi-<version>-x86_64-windows-Full-Source-Bundle-static-mt
cmake -B build -A x64 -DFETCHCONTENT_FULLY_DISCONNECTED=ON -DDXFCXX_BUILD_DOC=OFF -DDXFCXX_BUILD_UNIT_TESTS=OFF ^
    -DDXFCXX_BUILD_SAMPLES=OFF -DDXFCXX_BUILD_TOOLS=OFF -DDXFCXX_INSTALL_SAMPLES=OFF -DDXFCXX_INSTALL_TOOLS=OFF
cmake --build build --config Release
cmake --install build --config Release --prefix install
```

Add `-DDXFCXX_USE_DEBUG_DXFEED_GRAAL_NATIVE_SDK=ON` and build with `--config Debug` for the Debug SDK and C runtime.

With the static C runtime, `dxFeedGraalCxxApi.dll` is built but not installed: the DLL has its own C runtime, and the
C++ API passes standard library objects (`std::string`, `std::shared_ptr`, etc.) between the DLL and the code that uses
it. Link `dxFeedGraalCxxApi_static.lib` instead. The library of the C API (`include/dxfeed_graal_c_api/api.h`),
`dxFeedGraalCApi.dll`, passes no such objects, so it is built and installed with either C runtime.

## Run Tests

```shell
cd build
ctest -C Release --extra-verbose --parallel 4
```

The unit tests do not need external network: they use a `LOCAL_HUB` endpoint or a loopback TCP server. The tests over
a network connection to a QDS server that sends a test tape (`tests/data/tapes/network.txt`) are built only with
`-DDXFCXX_ENABLE_NETWORK_TESTS=ON` and have the CTest label `network`:

```shell
ctest -C Release -L network
```

On Linux CTest starts the server itself with the Tools (so `-DDXFCXX_BUILD_TOOLS=ON` is required) on
`127.0.0.1:17300` and stops it after the tests; `-DDXFCXX_NETWORK_TEST_PORT=<port>` changes the port. On other systems,
or to run the tests against another server that sends the same tape, set `DXFCXX_NETWORK_TEST_ADDRESS` and exclude the
local server:

```shell
DXFCXX_NETWORK_TEST_ADDRESS=host:port ctest -C Release -L network -LE network_server -FA '.*'
```

With `-DDXFCXX_DYNAMICALLY_LINK_UNIT_TESTS=ON` the tests are linked with the shared library instead of the static one,
as an application that uses the DLL. This finds what works only with the static library: a function that is not
exported (a link error) and state that the public headers keep outside the library (on Windows, the DLL and each
executable have their own copies of it). The rules for the public headers are in `include/dxfeed_graal_cpp_api/detail/Conf.hpp`
next to `DXFCPP_EXPORT`.

The shared library exports only what `DXFCPP_EXPORT` marks (hidden visibility with gcc and clang). The tests and the
Tools also use internal classes of `src/`, marked `DXFCPP_INTERNAL_EXPORT`: the option `DXFCXX_EXPORT_INTERNALS`
exports them too. It is ON when the tests or the Tools are linked dynamically (`DXFCXX_DYNAMICALLY_LINK_UNIT_TESTS`,
`DXFCXX_DYNAMICALLY_LINK_TOOLS`), and the shared variants of the static-init, exit and isolate-args tests are built
only with it. Do not ship a library built with it: its symbols differ from `abi/symbols-<os>.txt`.

## UI Samples

`DXFCXX_BUILD_UI_SAMPLES` controls the UI samples (Dear ImGui, GLFW, OpenGL):

- `AUTO` (default) - build them when their dependencies are found: always on Windows and macOS; on Linux, the OpenGL
  and the X11 or Wayland development packages. Otherwise the configuration prints one line with the missing packages
  and goes on without the UI samples.
- `ON` - build them; the configuration fails when the dependencies are missing.
- `OFF` - do not build them.

On Linux, GLFW is built with every window system backend that is found, X11, Wayland or both, and selects one at run
time: the one of `XDG_SESSION_TYPE` (`x11` or `wayland`), otherwise the first that connects. With
`-DDXFCXX_SAMPLE_GLFW_BUILD_WAYLAND=ON`, the configuration fails when the Wayland backend cannot be built.

On Debian/Ubuntu, install OpenGL and **one** of the backends (or both, then GLFW gets both):

```shell
# Wayland
sudo apt-get install libgl1-mesa-dev libwayland-dev libxkbcommon-dev pkg-config
```

```shell
# X11
sudo apt-get install libgl1-mesa-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev
```

`libgl1-mesa-dev` brings the core X11 headers (`libx11-dev`) with it, but the X11 backend also needs the extension
headers, so the Wayland set builds only the Wayland backend.

## Sanitizers

```shell
cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo -DDXFCXX_ENABLE_ASAN=ON -DDXFCXX_ENABLE_UBSAN=ON ..
```

- `DXFCXX_ENABLE_ASAN` - AddressSanitizer (GCC, Clang, AppleClang, MSVC, MinGW Clang; MinGW GCC has no sanitizer
  runtime, the options are ignored there with a warning).
- `DXFCXX_ENABLE_UBSAN` - UndefinedBehaviorSanitizer, can be combined with ASan (not supported by MSVC).
- `DXFCXX_ENABLE_TSAN` - ThreadSanitizer, cannot be combined with ASan (not supported by MSVC). The unit tests use the
  suppressions from `tests/sanitizers/tsan.supp`.

Both library targets and all their consumers (tests, samples, tools) are instrumented. With MSVC, the ASan runtime DLL
is copied next to the unit tests, so they can be run outside the Visual Studio developer prompt.

Sanitized builds also add the `dxFeedGraalCxxApi_SanitizerCanary_<asan|ubsan|tsan>` tests: they call a deliberately
defective library function and pass only if the sanitizer reports it, so a sanitizer that is silently not applied to the
library makes them fail.

## Hardening

The libraries are built with the hardening options of the compiler and the linker (`DXFCXX_HARDENING`, ON by default):

- GCC and Clang on Linux and macOS: `-D_FORTIFY_SOURCE=3` (glibc before 2.34 takes it as 2),
  `-fstack-protector-strong`, `-fstack-clash-protection` (Linux), `-fcf-protection=full` (x86_64); the shared library
  is linked with `-z relro -z now` (Linux).
- MSVC: `/guard:cf`, `/sdl`, `/CETCOMPAT` (x64). With `/sdl` the DLL also exports the compiler-generated
  `__autoclassinit2` members of its classes, which `abi/symbols-windows.txt` lists. A DLL built with
  `DXFCXX_HARDENING=OFF` lacks them; programs that use the DLL do not call them.

The options are used in the optimized configurations only (Release, RelWithDebInfo, MinSizeRel; not in Debug or a
build without a build type), not in sanitized builds, and are not passed to the projects that use the library. MinGW
builds are not hardened.

```shell
cmake -DDXFCXX_HARDENING=OFF ..
```

## Warnings

This project's own code (the libraries, tests, samples, tools, fuzzers) is compiled with `-Wshadow`,
`-Wsign-conversion`, `-Wfloat-equal` and `-Wextra-semi` (MSVC: C4365) on top of `-Wall -Wextra -pedantic` (`/W4`).
These warnings are not passed to the projects that use the library, and the headers of the dependencies are included
as system headers, so their warnings are not reported. With `-DDXFCXX_WARNINGS_AS_ERRORS=ON` (the CI builds) the
warnings of this project's code are errors (`-Werror`, `/WX`), except the use of deprecated functions, which stays a
warning (MSVC: C4996 is disabled).

```shell
cmake -DDXFCXX_WARNINGS_AS_ERRORS=ON ..
```

## Header Check

```shell
cmake -DDXFCXX_BUILD_HEADER_CHECK=ON -DDXFCXX_USE_PRECOMPILED_HEADERS=OFF ..
cmake --build . --target dxfcxx_header_check
```

`DXFCXX_BUILD_HEADER_CHECK` compiles every public header on its own to check that it includes everything it uses.
Build with `DXFCXX_USE_PRECOMPILED_HEADERS=OFF`, since precompiled headers hide missing includes.

The installed headers are checked separately: each one must compile with the include directory of the installation as
the only include directory (on Windows, also after `<windows.h>`).

```shell
cmake --install . --prefix install
cmake -S ../.github/ci/installed-headers-check -B installed-headers-check -DDXFCXX_INSTALL_PREFIX=$PWD/install
cmake --build installed-headers-check
```
