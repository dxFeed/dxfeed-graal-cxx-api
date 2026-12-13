* **\[MDAPI-804]\[C++]** Build: two CMake switches, both `OFF` by default, let package managers build the library from
  their own packages.
    * `DXFCXX_USE_INSTALLED_DXFEED_GRAAL_NATIVE_SDK=ON` takes the Graal Native SDK from its CMake package
      (`dxfeed-graal-native-sdk`) instead of downloading it; an SDK older than the minimum fails the configuration.
      The SDK library is not installed with the C++ API, and its package config finds the SDK package.
    * `DXFCXX_USE_SYSTEM_DEPENDENCIES=ON` takes `fmt`, `utfcpp`, `date`, `range-v3`, `config` and `bits` from
      `find_package`, without `third_party`, FetchContent or CPM.
    * Process and Console are fetched only with `DXFCXX_BUILD_TOOLS=ON`: the Tools are the only users of them.
