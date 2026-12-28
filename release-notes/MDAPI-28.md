* **\[MDAPI-28]\[C++]** The API is available as a [vcpkg](https://github.com/dxFeed/vcpkg-registry) port, with the C API
  as the feature `c-api`. The section "With vcpkg or Conan" of the README tells how to use it.
    * With `DXFCXX_USE_INSTALLED_DXFEED_GRAAL_NATIVE_SDK=ON` or `DXFCXX_USE_SYSTEM_DEPENDENCIES=ON`, a call of a
      deprecated function is a warning of GCC and Clang, not an error: a release builds with a newer Graal Native SDK
      that deprecates functions the release still calls.
