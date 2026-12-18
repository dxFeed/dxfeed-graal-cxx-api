* **\[MDAPI-813]\[C++]** Build: Boost 1.93.0 instead of 1.84.0.
    * A package built with `DXFCXX_FEATURE_STACKTRACE=ON` (the releases) also has the library
      `boost_stacktrace_dump`, which the Boost.Stacktrace backend needs. A static library linked by hand links it too:
      `lib/libboost_stacktrace_dump.a` (Linux, macOS) or `lib\boost_stacktrace_dump.lib` (Windows). The target
      `dxfcxx::static` of the CMake package links it by itself.
