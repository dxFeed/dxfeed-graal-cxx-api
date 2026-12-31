# Scripts and CI

The inventory of the scripts, the CI helpers, the local actions and the workflows of the repository: what each one is
for, how to run it locally and what runs it. The details are in the documents each entry points to. A test
(`scripts/tests/test_inventory.py`) fails when a file of `scripts/`, `.github/ci/`, `.github/actions/` or
`.github/workflows/` is not listed here, or when a path listed here no longer exists.

The Python scripts need Python 3 and nothing beyond its standard library; on Windows run them with `py -3` instead of
`python3`. Run the commands from the root of the repository.

- [Scripts](#scripts)
- [CI helpers](#ci-helpers)
- [Local actions](#local-actions)
- [Workflows](#workflows)
- [Other scripts](#other-scripts)
- [Tests of the scripts](#tests-of-the-scripts)
- [Duplicates left in the workflows](#duplicates-left-in-the-workflows)

## Scripts

| Path | What it does | Run locally | Tests | Used by |
|------|--------------|-------------|-------|---------|
| `scripts/release.py` | Prepares a release: the version in `CMakeLists.txt`, `docs/Doxyfile` and `Conf.hpp`, the heading of `ReleaseNotes.md` and the release-notes fragments, the commit and the tag; draft tags; `--notes` prints the text of the GitHub release. See [HOW_TO_RELEASE.md](HOW_TO_RELEASE.md#step-by-step). | `python3 scripts/release.py vX.Y.Z` | `scripts/tests/test_release.py` | `release.yml` (`get_version`: the release notes) |
| `scripts/release.cmake` | The same as `release.py` with CMake only. | `cmake -P scripts/release.cmake vX.Y.Z` | `scripts/tests/test_release.cmake` | by hand |
| `scripts/sbom.py` | Writes a CycloneDX SBOM next to every release archive; the versions of the dependencies come from `CMakeLists.txt` and `deps.json`. See [HOW_TO_RELEASE.md](HOW_TO_RELEASE.md#the-sboms-the-checksums-and-the-attestation) and [DEPENDENCIES.md](DEPENDENCIES.md#updating-a-dependency). | `python3 scripts/sbom.py --artifacts-dir <dir> --version vX.Y.Z --pom <pom.xml> --timestamp <ISO 8601>` | `scripts/tests/test_sbom.py` | `release.yml` (`publish_release`) |
| `scripts/update_dependency.py` | Updates the Graal Native SDK, Boost, GLFW, Dear ImGui or ImPlot to a version: the version and the SHA-256 in `CMakeLists.txt`, `deps.json` and the documents; `--pending` lists the newer releases of all the dependencies. See [DEPENDENCIES.md](DEPENDENCIES.md#updating-a-dependency). | `python3 scripts/update_dependency.py boost 1.93.0 --dry-run`, `python3 scripts/update_dependency.py --pending` | `scripts/tests/test_update_dependency.py` | `update-dependencies.yml` |
| `scripts/symbols.py` | Compares the exported symbols of the shared library with `abi/symbols-<os>.txt`; writes the report of the pull request comment; fetches the lists the CI extracted. See [HOW_TO_DEVELOP.md](HOW_TO_DEVELOP.md#exported-symbols). | `python3 scripts/symbols.py compare <library> abi/symbols-<os>.txt [--update]`, `python3 scripts/symbols.py fetch [--run <id>]` | `scripts/tests/test_symbols.py` | `build.yml` (`symbols`, `symbols-report`), `release.yml` (`check_packages`) |
| `scripts/macos_version.py` | Fails when a macOS library or program of a package needs a newer macOS than `CMAKE_OSX_DEPLOYMENT_TARGET` of `CMakeLists.txt`. | `python3 scripts/macos_version.py <.tar.gz archive, directory or file>...` (on any system) | `scripts/tests/test_macos_version.py` | `build.yml` (`build`), `release.yml` (`build_package_and_upload`) |
| `scripts/abi_check.sh` | Compares the ABI of the Linux x86-64 shared library with the latest release of the same major version (libabigail). See [HOW_TO_RELEASE.md](HOW_TO_RELEASE.md#the-abi-check). | `scripts/abi_check.sh dump <library> <include dir> <out.xml>`; the other subcommands are in the header of the script | `scripts/tests/test_abi_check.py` | `build.yml` (`abi_baseline`, `abi`), `release.yml` (`abi_baseline`, `build_package_and_upload`); its verdict goes into the report of `scripts/symbols.py` |
| `scripts/c_api_version.py` | Fails when the interface of the C API changed and `DXFC_API_VERSION` of `include/dxfeed_graal_c_api/api.h` did not. See [C_API.md](C_API.md). | `python3 scripts/c_api_version.py [--reference <tag>]` (needs the tags) | `scripts/tests/test_c_api_version.py` | `build.yml` (`c-api-version`) |
| `scripts/check_deprecated_sdk_calls.py` | Fails when the sources call a deprecated function of the Graal SDK (a `dxfg_` function that has a `dxfg_v4_` twin); MSVC does not warn about them. | `python3 scripts/check_deprecated_sdk_calls.py <dxfg-api.json> src include tests samples tools` | `scripts/tests/test_check_deprecated_sdk_calls.py` | `build.yml` (`build`, Windows rows) |
| `scripts/make-source-bundle.ps1` | Builds the two Full Source Bundles for Windows x64 (dynamic CRT and `-static-mt`). See [HOW_TO_BUILD.md](HOW_TO_BUILD.md#full-source-bundles-windows-x64-offline). | `pwsh scripts/make-source-bundle.ps1 vX.Y.Z` | none | `release.yml` (`build_full_src_bundle_and_upload`) |
| `scripts/build.sh` | A local Linux or macOS build: Release and Debug packages in `dist/`, named by `git describe --tags`. See [HOW_TO_BUILD.md](HOW_TO_BUILD.md#build). | `scripts/build.sh` | none | by hand |
| `scripts/build.cmd` | A local Windows build: Release and Debug packages, then the samples and the tools. | `scripts\build.cmd` in a Visual Studio x64 developer prompt | none | by hand |
| `scripts/buildWithStub.cmd` | The same as `build.cmd` for 32-bit x86 (`DXFCXX_CUSTOM_CPU=x86_32`), for which there is no Graal SDK: it builds with the stub of the SDK (`DXFCXX_USE_DXFG_STUB`). | `scripts\buildWithStub.cmd` in a Visual Studio x64 developer prompt | none | by hand |

## CI helpers

The helpers of the workflows in `.github/ci/`. Most of them can be run locally on a build or a package.

| Path | What it does | Run locally | Used by |
|------|--------------|-------------|---------|
| `.github/ci/build_matrix.py` | Prints the matrices of `build.yml` (the full one or the subset for a pull request) from `.github/ci/build-matrix.json`. | `python3 .github/ci/build_matrix.py <full\|pr> [--without-macos]` | `build.yml` (`plan`) |
| `.github/ci/build-matrix.json` | The rows of the build matrix: the compilers, the images, the build types, the sanitizers and which of them build with ccache. | | `.github/ci/build_matrix.py` |
| `.github/ci/msvc-dev-env.ps1` | Sets the x64 Visual Studio developer environment for the next steps of a job. | | `build.yml` (`build`, `dynamic-link-tests`, Windows rows) |
| `.github/ci/installed-headers-check/` | Checks that an installation has no internal or third-party headers and that every installed header compiles on its own. See [HOW_TO_BUILD.md](HOW_TO_BUILD.md#header-check). | `cmake -S .github/ci/installed-headers-check -B <dir> -DDXFCXX_INSTALL_PREFIX=<prefix>`, then `cmake --build <dir>` | `build.yml` (`headers`) |
| `.github/ci/package-consumer-check/` | A consumer project that builds and runs programs with the library as a package, a subdirectory or through FetchContent. See its [README](.github/ci/package-consumer-check/README.md). | `cmake -S .github/ci/package-consumer-check -B <dir> -DDXFCXX_CONSUMER_MODE=package -DCMAKE_PREFIX_PATH=<prefix>` | `build.yml` (`headers`, `package-mode`, `vcpkg-port`), `release.yml` (`check_packages`) |
| `.github/ci/vcpkg-overlay-check/` | Points the vcpkg port of dxFeed/vcpkg-registry at the checkout, so that the port is built from these sources. See its [README](.github/ci/vcpkg-overlay-check/README.md). | `cmake -DPORT_DIR=<registry>/ports/dxfeed-graal-cxx-api -DSOURCE_DIR=<checkout> -P .github/ci/vcpkg-overlay-check/use-checkout.cmake` | `build.yml` (`vcpkg-port`) |
| `.github/ci/library-check/` | Checks the shared libraries of an unpacked Release package: the ABI version in the name, the links, the hardening flags. | `bash .github/ci/library-check/check.sh <package dir> vX.Y.Z` | `release.yml` (`check_packages`) |
| `.github/ci/linux-packages-check/` | Checks that the unpacked Linux packages load and run their samples on the oldest supported systems. | `bash .github/ci/linux-packages-check/check.sh <dir with the unpacked packages>` (in a container of that system) | `release.yml` (`check_linux_packages`) |
| `.github/ci/static-mt-check/` | Links a program with an unpacked `-static-mt` archive in two ways and runs it (a quote over the local hub, no network). | `check.cmd <archive dir> <output dir>` in a Visual Studio x64 developer prompt, then `run.ps1 <output dir>` | `release.yml` (`check_static_mt`) |
| `.github/ci/source-bundle-check/` | Configures an unpacked Full Source Bundle offline and checks the result. | `pwsh .github/ci/source-bundle-check/configure.ps1 <source dir> <build dir> [-ExpectFailure] [-Match <regex>]` | `release.yml` (`build_full_src_bundle_and_upload`) |

## Local actions

Composite actions for the steps that several jobs repeat; a fix of such a step goes into one place. Their `uses:` are
pinned by commit SHA, and Dependabot updates them together with the workflows.

| Path | What it does | Used by |
|------|--------------|---------|
| `.github/actions/restore-dependency-sources/` | Restores and saves the CPM source cache of the dependencies; every job uses the same key, keyed by `CMakeLists.txt` and `cmake/Portals.cmake`. | `build.yml` (`build`, `tsan`, `headers`, `dynamic-link-tests`, `sdk-variant`) |
| `.github/actions/setup-ccache/` | Restores and saves the ccache directory of a job, installs ccache (apt on Linux, the release binary with a pinned SHA-256 on macOS and Windows) and zeroes its statistics; the job prints them after the build. | `build.yml` (`build`, `tsan`, `headers`, `dynamic-link-tests`, `sdk-variant`, `package-mode`) |
| `.github/actions/install-llvm/` | Installs packages of one LLVM version from apt.llvm.org. | `build.yml` (`build`, clang rows), `static-analysis.yml` (`clang-tidy`) |
| `.github/actions/setup-vcpkg-dependencies/` | Checks out dxFeed/vcpkg-registry at `VCPKG_REGISTRY_REF`, restores the vcpkg binary cache and installs the dependencies of the library. | `build.yml` (`package-mode`, `vcpkg-port`) |

## Workflows

| Path | Runs on | What it does |
|------|---------|--------------|
| `.github/workflows/build.yml` (CI) | pull requests, pushes to `main`, nightly, by hand | The `plan` job picks the matrix (`.github/ci/build_matrix.py`) and, for a pull request, the job groups its files need; then the builds and tests of the matrix, the sanitizers, the headers, the exported symbols and the ABI, the C API version, the SDK variant, the package mode, the vcpkg port and the tests of the scripts. `ci-success` sums them up and is the required check of `main`. A pull request runs a subset of the matrix; the label `full-ci`, the nightly and the manual runs run all of it. |
| `.github/workflows/static-analysis.yml` | pull requests, pushes to `main`, by hand | clang-tidy and cppcheck. |
| `.github/workflows/docs.yml` | pull requests, pushes to `main`, by hand | Builds the Doxygen documentation (`docs/prepare-markdown.sh` first). |
| `.github/workflows/fuzz.yml` | pull requests that touch the code, nightly, by hand | Builds the fuzz targets and runs them (`fuzz/run-fuzzers.sh`). See [fuzz/README.md](fuzz/README.md). |
| `.github/workflows/release.yml` | a `vX.Y.Z` tag, by hand | Builds, checks and publishes the release: the packages, the documentation, the Full Source Bundles, the SBOMs, GitHub Pages. See [HOW_TO_RELEASE.md](HOW_TO_RELEASE.md). |
| `.github/workflows/update-dependencies.yml` | weekly, by hand (one dependency and version, optionally a dry run) | Opens a pull request per dependency and version (`scripts/update_dependency.py`) and starts `build.yml` on its branch; keeps the issue "Dependency updates" with the dependencies that are updated by hand. See [DEPENDENCIES.md](DEPENDENCIES.md#updating-a-dependency). |
| `.github/workflows/delete-caches.yml` | a closed pull request, the end of a `build.yml` run on `main`, every six hours, by hand (optionally a dry run) | Deletes the caches of closed pull requests, the automatic updates included, and the outdated compilation caches of `main`: the newest one of each job stays. Otherwise they push out the caches that are still needed (10 GB per repository). |

Dependabot (`.github/dependabot.yml`) proposes the updates of the actions weekly.

## Other scripts

| Path | What it does | Run locally | Used by |
|------|--------------|-------------|---------|
| `docs/prepare-markdown.sh` | Points the links of `README.md` and `TROUBLESHOOTING.md` to the samples and to the pages outside the documentation at GitHub, at a given ref. Changes the files in place. | `docs/prepare-markdown.sh <ref>` | `docs.yml`, `release.yml` |
| `fuzz/run-fuzzers.sh` | Runs every fuzz target of a build for the given time and writes a summary. See [fuzz/README.md](fuzz/README.md#run). | `fuzz/run-fuzzers.sh <dir of fuzz_* targets> <seconds per target> <corpus dir> <artifacts dir>` | `fuzz.yml` |

## Tests of the scripts

The tests are in `scripts/tests/`; the `release-script-tests` job of `build.yml` runs them when a pull request touches
the scripts, the CI files or the files they read:

```shell
python3 -m unittest discover -s scripts/tests
cmake -P scripts/tests/test_release.cmake
```

## Duplicates left in the workflows

`release.yml` keeps its own copies of a few steps: the Xcode selection and the ABI baseline of `build.yml`, the Doxygen
installation of `docs.yml`. The release builds differ in details, and they are checked only by a release run.
