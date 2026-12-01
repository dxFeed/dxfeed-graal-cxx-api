* **\[MDAPI-463]\[C]** **\[BREAKING]** The C API (`include/dxfeed_graal_c_api/api.h`) is a library of its own,
  `dxFeedGraalCApi`, shared and static, with its own version. The C API stays preliminary
  (see [C API Design](C_API.md)).
    * **\[BREAKING]** `dxFeedGraalCxxApi` no longer exports the `dxfc_` functions: link `dxfcxx::dxfc` (the shared
      library, it exports only the `dxfc_` functions) or `dxfcxx::dxfc_static` (the static library, it links
      `dxfcxx::static`) of the CMake package, or the files `dxFeedGraalCApi` and `dxFeedGraalCApi_static`.
    * A program that uses the shared C API library and the C++ library has two independent instances: two Graal
      isolates with their own system properties and endpoints.
    * `DXFC_API_VERSION` (and `DXFC_API_VERSION_MAJOR`, `_MINOR`, `_PATCH`) is the version of the C API, `0.1.0`; the
      shared library is `libdxFeedGraalCApi.so.0.1` on Linux and `libdxFeedGraalCApi.0.1.dylib` on macOS: while the
      version is `0.y`, its minor version is a part of the name, since a minor release may change the C API.
    * **\[BREAKING]** The functions of the header are marked `DXFC_EXPORT` instead of `DXFCPP_EXPORT`; the header no
      longer defines `DXFCPP_EXPORT`.
    * Windows: `dxFeedGraalCApi.dll` is built and installed with the static C runtime too, and is in the `-static-mt`
      archives.
