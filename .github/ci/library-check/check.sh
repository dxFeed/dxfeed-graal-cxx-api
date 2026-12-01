#!/bin/bash
# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

# Checks the shared libraries of an unpacked Release package: the C++ API (dxFeedGraalCxxApi, the major version of the
# package) and the C API (dxFeedGraalCApi, DXFC_API_VERSION_MAJOR of include/dxfeed_graal_c_api/api.h, and while it is
# 0 also the minor one: 0.y). For each: its ABI version in the name (the SONAME on Linux, the install name on macOS) and
# the hardening of a Release build (DXFCXX_HARDENING).
#   Linux:   the SONAME is lib<name>.so.<ABI version> and lib/lib<name>.so links to it; full RELRO (GNU_RELRO and
#            BIND_NOW), a non-executable stack, the stack protector and the _FORTIFY_SOURCE checks.
#   macOS:   the install name is @rpath/lib<name>.<ABI version>.dylib and lib/lib<name>.dylib links to it.
#   Windows: Control Flow Guard and CET compatibility of bin/<name>.dll (dumpbin of Visual Studio).
# Usage: check.sh <package directory> <version, for example v9.0.0>
set -u

package=${1:?usage: check.sh <package directory> <version>}
version=${2:?usage: check.sh <package directory> <version>}
major=$(printf '%s\n' "$version" | sed -n 's/^v\{0,1\}\([0-9][0-9]*\)\..*/\1/p')
failures=0

fail() {
    echo "FAIL: $*"
    failures=$((failures + 1))
}

ok() {
    echo "ok: $*"
}

if [ -z "$major" ]; then
    echo "FAIL: no major version in '$version'"
    exit 1
fi

header="$package/include/dxfeed_graal_c_api/api.h"
dxfcMajor=$(sed -n 's/^#define DXFC_API_VERSION_MAJOR \([0-9][0-9]*\).*/\1/p' "$header" 2>/dev/null)
dxfcMinor=$(sed -n 's/^#define DXFC_API_VERSION_MINOR \([0-9][0-9]*\).*/\1/p' "$header" 2>/dev/null)

if [ -z "$dxfcMajor" ] || [ -z "$dxfcMinor" ]; then
    echo "FAIL: no DXFC_API_VERSION_MAJOR or DXFC_API_VERSION_MINOR in $header"
    exit 1
fi

# The ABI version of the C API, as DXFC_SOVERSION of CMakeLists.txt.
if [ "$dxfcMajor" = 0 ]; then
    dxfcAbi="0.$dxfcMinor"
else
    dxfcAbi=$dxfcMajor
fi

case "$(uname -s)" in
MINGW* | MSYS* | CYGWIN*)
    vswhere="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
    dumpbin=$("$vswhere" -latest -find 'VC/Tools/MSVC/**/bin/Hostx64/x64/dumpbin.exe' | head -n 1 | tr -d '\r')
    [ -n "$dumpbin" ] || { echo "FAIL: no dumpbin.exe"; exit 1; }
    ;;
esac

# check_library <name> <ABI version>
check_library() {
    local name=$1 abi=$2 library soname actual stack symbols checks headers
    echo "$name:"

    case "$(uname -s)" in
    Linux)
        library="$package/lib/lib$name.so"
        soname="lib$name.so.$abi"
        [ -f "$library" ] || { fail "no $library"; return; }

        actual=$(readelf -d "$library" | sed -n 's/.*(SONAME).*\[\(.*\)\]/\1/p')
        [ "$actual" = "$soname" ] && ok "SONAME $actual" || fail "SONAME '$actual', expected $soname"
        [ "$(readlink "$library")" = "$soname" ] && ok "lib/lib$name.so -> $soname" ||
            fail "lib/lib$name.so -> '$(readlink "$library")', expected $soname"

        readelf -lW "$library" | grep -q 'GNU_RELRO' && ok "GNU_RELRO" || fail "no GNU_RELRO segment"
        readelf -d "$library" | grep -Eq '\(BIND_NOW\)|\(FLAGS\).*BIND_NOW|\(FLAGS_1\).*NOW' && ok "BIND_NOW" ||
            fail "no BIND_NOW (-z now)"
        stack=$(readelf -lW "$library" | grep 'GNU_STACK')
        if [ -z "$stack" ]; then
            fail "no GNU_STACK segment (the stack is executable)"
        elif printf '%s\n' "$stack" | grep -q 'RWE'; then
            fail "executable stack: $stack"
        else
            ok "non-executable stack"
        fi

        symbols=$(readelf --dyn-syms -W "$library")
        printf '%s\n' "$symbols" | grep -q ' UND __stack_chk_fail' && ok "stack protector" ||
            fail "no __stack_chk_fail import (stack protector)"
        checks=$(printf '%s\n' "$symbols" | grep -Eo ' UND __[a-z0-9_]+_chk\b' | sort -u | wc -l)
        [ "$checks" -gt 0 ] && ok "_FORTIFY_SOURCE: $checks __*_chk imports" ||
            fail "no __*_chk import (_FORTIFY_SOURCE)"
        ;;
    Darwin)
        library="$package/lib/lib$name.dylib"
        soname="lib$name.$abi.dylib"
        [ -f "$library" ] || { fail "no $library"; return; }

        actual=$(otool -D "$library" | sed -n '2p')
        [ "$actual" = "@rpath/$soname" ] && ok "install name $actual" ||
            fail "install name '$actual', expected @rpath/$soname"
        [ "$(readlink "$library")" = "$soname" ] && ok "lib/lib$name.dylib -> $soname" ||
            fail "lib/lib$name.dylib -> '$(readlink "$library")', expected $soname"
        ;;
    MINGW* | MSYS* | CYGWIN*)
        library="$package/bin/$name.dll"
        [ -f "$library" ] || { fail "no $library"; return; }

        headers=$("$dumpbin" -nologo -headers "$(cygpath -w "$library")")
        printf '%s\n' "$headers" | grep -q 'Control Flow Guard' && ok "Control Flow Guard" ||
            fail "no Control Flow Guard (/guard:cf)"
        printf '%s\n' "$headers" | grep -q 'CET compatible' && ok "CET compatible" ||
            fail "not CET compatible (/CETCOMPAT)"
        ;;
    *)
        echo "FAIL: unknown system $(uname -s)"
        exit 1
        ;;
    esac
}

check_library dxFeedGraalCxxApi "$major"
check_library dxFeedGraalCApi "$dxfcAbi"

if [ "$failures" -ne 0 ]; then
    echo "failed checks: $failures"
    exit 1
fi
