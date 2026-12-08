# Dependencies

## Compile-time

- [dxFeed Graal Native SDK](https://github.com/dxFeed/dxfeed-graal-native-sdk) v3.20.0
  - [Bundles](https://dxfeed.jfrog.io/artifactory/maven-open/com/dxfeed/graal-native-sdk/) 
- \[opt] [Boost](https://github.com/boostorg/boost) v1.84.0
  - Boost.Stacktrace 1.0
- [utfcpp](https://github.com/nemtrif/utfcpp) v3.2.3
- [fmt](https://github.com/fmtlib/fmt) v12.1.0
- [GLFW](https://github.com/glfw/glfw) v3.4 (UI Samples)
- [Dear ImGui](https://github.com/ocornut/imgui) v1.92.9b (UI Samples)
- [ImPlot](https://github.com/epezent/implot) v1.1 (UI Samples: DXFeedCandleChartSample)
- [doctest](https://github.com/doctest/doctest) v2.4.11 (Tests)
- [range-v3](https://github.com/ericniebler/range-v3) v0.12
- [date](https://github.com/HowardHinnant/date) v3.0.1
- [Process](https://github.com/ttldtor/Process) v3.0.1 (Tools)
- [Console](https://github.com/ttldtor/Console) v1.0.1 (Tools)
- [CPM.cmake](https://github.com/cpm-cmake/CPM.cmake) v0.40.2
- [bits](https://github.com/ttldtor/bits) v1.0.0 (header-only, private: not installed)
- [Portals](https://github.com/ttldtor/portals) v0.7.0 (the terminal samples: MarketDepthModelSample, DXFeedCandleChartTuiSample and
  DXFeedTimeAndSalesTuiSample; needs Windows or Linux, CMake 3.24 and C++23, the samples are skipped otherwise)
  - utf8proc v2.12.0, Boost.PFR 1.92.0, Lyra 1.8.0 and Monocypher 4.0.3 (bundled with Portals)
- [config](https://github.com/ttldtor/config) v1.0.3
- [nanobench](https://github.com/martinus/nanobench) v4.3.11 (Tests::Benchmarks)


- On Windows:
    - [Visual C++ Redistributable for Visual Studio 2015](https://www.microsoft.com/en-us/download/details.aspx?id=48145)
    - ole32 \[opt] (Diagnostic backtraces)
    - dbgeng \[opt] (Diagnostic backtraces)
- On Linux \ MacOS
    - libbacktrace \[opt] (Diagnostic backtraces)
    - libdl \[opt] (Diagnostic backtraces)
    - addr2line \[opt] (Diagnostic backtraces)
## Documentation

- [Doxygen](https://github.com/doxygen/doxygen) v1.18.0 (the release workflow downloads it and checks its SHA-256)
- [Doxygen Awesome](https://github.com/jothepro/doxygen-awesome-css) v2.5.0, the theme of the documentation: a copy
  of its `doxygen-awesome.css` and `LICENSE` in `docs/doxygen-awesome-css`; to update it, replace both with those of
  the new tag

## Updating a dependency

The archives that CMake downloads are verified with SHA-256 (`URL_HASH`); the hashes are next to the versions at the
top of `CMakeLists.txt`. After changing a version, update its hash as well:

- a GitHub release asset:

  ```sh
  gh api repos/<owner>/<repo>/releases/tags/<tag> --jq '.assets[] | "\(.name) \(.digest)"'
  ```

- any other archive: `sha256sum` (or `certutil -hashfile <file> SHA256` on Windows) of the downloaded file;
- the Graal Native SDK: `DXFEED_GRAAL_NATIVE_SDK_SHA256_VERSION` and the hashes of all platforms and of the
  `-oracle` and `-oracle-g1` variants; with another `DXFEED_GRAAL_NATIVE_SDK_VERSION`, the regular archive is
  downloaded without verification and a warning is printed, and a variant (`DXFCXX_GRAAL_NATIVE_SDK_VARIANT`) fails
  the configuration.

Git dependencies are pinned by tag or commit. GitHub Actions in `.github/workflows` are pinned by commit SHA with the
version in a comment; Dependabot (`.github/dependabot.yml`) proposes their updates weekly: the minor and patch
updates in one pull request, every major update in a pull request of its own.

The SBOMs of the release archives (`scripts/sbom.py`) take the versions from `CMakeLists.txt` (utf8proc from the
sources of Portals, Doxygen Awesome from this file), so a new version needs no change there. A new dependency that goes into an archive (linked into the library, the samples or the tools, or
included in the source bundle) needs a row in `DEPENDENCIES` of `scripts/sbom.py` (its CMake variable, repository,
license and the kinds of archives), besides `deps.json`, this file and `THIRD_PARTY_LICENSES.md`. The tests of the
scripts (`python3 -m unittest discover -s scripts/tests`) check that the versions agree with `deps.json` and the
licenses with `THIRD_PARTY_LICENSES.md`.

## Run-time

- [dxFeed Graal Native SDK](https://github.com/dxFeed/dxfeed-graal-native-sdk) v3.20.0
- [doctest](https://github.com/doctest/doctest) v2.4.11 (Tests)
- [nanobench](https://github.com/martinus/nanobench) v4.3.11 (Tests::Benchmarks)


- On Windows: 
  - [Visual C++ Redistributable for Visual Studio 2015](https://www.microsoft.com/en-us/download/details.aspx?id=48145)
  - ole32 \[opt] (Diagnostic backtraces)
  - dbgeng \[opt] (Diagnostic backtraces)
- On Linux \ MacOS
  - libbacktrace \[opt] (Diagnostic backtraces)
  - libdl \[opt] (Diagnostic backtraces)
  - addr2line \[opt] (Diagnostic backtraces)

