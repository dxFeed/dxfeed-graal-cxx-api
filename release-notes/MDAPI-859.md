* **\[MDAPI-859]\[C++]** **\[BREAKING]** Migrated to Graal Native SDK
  [v4.0.0](https://github.com/dxFeed/dxfeed-graal-native-sdk/releases/tag/v4.0.0). It is the minimum version of the SDK
  now.
    * macOS x64 (Intel Macs) is not supported: the SDK has no library for it, and the release has no packages for
      it. A build for this platform stops with a message. The last version for Intel Macs is 9.3.
    * The minimum version of iOS is 15.0.
    * The API and the ABI on the other platforms have not changed.
    * If your program calls the SDK directly: the SDK 4.0.0 has removed the functions without the `dxfg_v4_` prefix, the
      functions `dxfg_v4_tape_*` and `dxfg_v4_DXEndpoint_getInstanceWithRole()`, and the headers `dxfg_qds.h`,
      `dxfg_system.h` and `dxfg_v4_tape.h`. The release notes of the SDK and its page "Migrating to
      4.0.0" name the replacements.
