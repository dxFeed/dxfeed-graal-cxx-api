# vcpkg overlay check

The `vcpkg-port` job of `build.yml` builds the API the way the vcpkg port of
[dxFeed/vcpkg-registry](https://github.com/dxFeed/vcpkg-registry) does, from the sources of the checkout, so a change
that breaks the port shows up before a release:

1. The ports come from the registry at the commit `VCPKG_REGISTRY_REF` of the job.
2. `use-checkout.cmake` replaces the `vcpkg_from_github()` call of the port `dxfeed-graal-cxx-api` with the checkout.
3. vcpkg installs the dependencies (curated ports of the runner's vcpkg, the SDK, `ttldtor-config`, `ttldtor-bits`)
   with its binary cache, then the port on `x64-linux` without the binary cache, with and without the `c-api` feature;
   `third_party` is out of reach.
4. The consumer check (`../package-consumer-check`, mode `package`) builds and runs programs with the installed port
   and expects exactly its targets: `dxfcxx::static`, and `dxfcxx::dxfc_static` with `c-api`.

Move `VCPKG_REGISTRY_REF` forward when the port changes in the registry. The same steps by hand (without the binary
cache, which would bring back the build of other sources):

```shell
git clone https://github.com/dxFeed/vcpkg-registry ../vcpkg-registry
cp -r ../vcpkg-registry/ports /tmp/ports
cmake -DPORT_DIR=/tmp/ports/dxfeed-graal-cxx-api -DSOURCE_DIR=$PWD -P .github/ci/vcpkg-overlay-check/use-checkout.cmake
vcpkg install --overlay-ports=/tmp/ports --triplet x64-linux --binarysource=clear "dxfeed-graal-cxx-api[c-api]"
```
