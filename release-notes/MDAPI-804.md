* **\[MDAPI-804]\[C++]** Build: CMake switches let package managers build the library from their own packages and
  build only the libraries they ship. All keep the default build as it was.
    * `DXFCXX_USE_INSTALLED_DXFEED_GRAAL_NATIVE_SDK=ON` takes the Graal Native SDK from its CMake package
      (`dxfeed-graal-native-sdk`) instead of downloading it; an SDK older than the minimum fails the configuration.
      The SDK library is not installed with the C++ API, and its package config finds the SDK package. An SDK package
      whose target has no library file (Conan) builds only the libraries: the tests, samples and tools need the file.
    * `DXFCXX_USE_SYSTEM_DEPENDENCIES=ON` takes `fmt`, `utfcpp`, `date`, `range-v3`, `config` and `bits` from
      `find_package`, without `third_party`, FetchContent or CPM.
    * Process and Console are fetched only with `DXFCXX_BUILD_TOOLS=ON`: the Tools are the only users of them.
    * `DXFCXX_BUILD_SHARED_LIBRARY`, `DXFCXX_BUILD_STATIC_LIBRARY` and `DXFCXX_BUILD_C_API` (all `ON`) choose the
      libraries that are built and installed; the CMake package has the targets of those libraries only.
    * `DXFCXX_INSTALL_DOCDIR` (`.` by default) sets the directory of the installed documents and licenses.
