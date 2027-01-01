* **\[MDAPI-867]\[C++]** macOS: the libraries, samples and tools of the release are built for macOS 14.0 and later. They
  were built for macOS 15.0, while the README promised 10.15 (x64) and 11 (Arm64).
  * A build from the sources is made for macOS 14.0 too; `CMAKE_OSX_DEPLOYMENT_TARGET` changes the version.
