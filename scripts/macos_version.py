#!/usr/bin/env python3
# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

"""The minimum macOS version of the built libraries and programs against CMAKE_OSX_DEPLOYMENT_TARGET of CMakeLists.txt.

    python3 scripts/macos_version.py <.tar.gz archive, directory or file>...

(On Windows: py -3 instead of python3.)

Reads the minimum version (minos) of every Mach-O file: the shared libraries, the programs and the objects of the static
libraries; no tools of Apple are needed. Fails when a file needs a newer macOS than CMakeLists.txt sets, when a library
or a program has no version, and when there is no Mach-O file at all.
"""

import argparse
import pathlib
import re
import struct
import sys
import tarfile

CMAKE_LISTS = pathlib.Path(__file__).resolve().parent.parent / "CMakeLists.txt"

MACHO_64 = b"\xcf\xfa\xed\xfe"
UNIVERSAL = b"\xca\xfe\xba\xbe"
ARCHIVE = b"!<arch>\n"

LC_VERSION_MIN_MACOSX = 0x24
LC_BUILD_VERSION = 0x32


class MacosVersionError(Exception):
    """A wrong argument, a damaged file or a CMakeLists.txt without the version."""


def deployment_target(text):
    """The default of CMAKE_OSX_DEPLOYMENT_TARGET in the text of CMakeLists.txt, as (major, minor)."""
    match = re.search(r'set\(CMAKE_OSX_DEPLOYMENT_TARGET "(\d+)\.(\d+)" CACHE ', text)

    if not match:
        raise MacosVersionError("no default of CMAKE_OSX_DEPLOYMENT_TARGET in CMakeLists.txt")

    return int(match[1]), int(match[2])


def object_version(data):
    """The minimum version of one Mach-O image, None without a version."""
    commands = struct.unpack_from("<I", data, 16)[0]
    offset = 32

    for _ in range(commands):
        command, size = struct.unpack_from("<2I", data, offset)

        if command in (LC_BUILD_VERSION, LC_VERSION_MIN_MACOSX):
            version = struct.unpack_from("<I", data, offset + (12 if command == LC_BUILD_VERSION else 8))[0]

            return version >> 16, version >> 8 & 255

        offset += size

    return None


def images(data):
    """The Mach-O images of a file: itself, the architectures of a universal file, the members of a static library."""
    if data.startswith(MACHO_64):
        yield data
    elif data.startswith(UNIVERSAL):
        count = struct.unpack_from(">I", data, 4)[0]

        # The class files of Java have the same magic number; the next field is their version, 45 or more.
        for i in range(count if count < 45 else 0):
            offset, size = struct.unpack_from(">2I", data, 8 + i * 20 + 8)
            yield from images(data[offset:offset + size])
    elif data.startswith(ARCHIVE):
        offset = len(ARCHIVE)

        while offset + 60 <= len(data):
            header = data[offset:offset + 60]
            size = int(header[48:58])
            # "#1/N": the name takes the first N bytes of the member.
            name = int(header[3:16]) if header.startswith(b"#1/") else 0
            yield from images(data[offset + 60 + name:offset + 60 + size])
            offset += 60 + size + size % 2


def file_version(data):
    """The highest minimum version of the images of a file, None without a version; (is Mach-O, version)."""
    versions = [object_version(image) for image in images(data)]

    return bool(versions), max((version for version in versions if version), default=None)


def files(path):
    """The names and the contents of the files of an archive, a directory or of one file."""
    if path.is_dir():
        for file in sorted(path.rglob("*")):
            if file.is_file() and not file.is_symlink():
                yield str(file), file.read_bytes()
    elif path.name.endswith(".tar.gz"):
        with tarfile.open(path) as archive:
            for member in archive:
                if member.isfile():
                    yield f"{path.name}: {member.name}", archive.extractfile(member).read()
    elif path.is_file():
        yield str(path), path.read_bytes()
    else:
        raise MacosVersionError(f"no such file or directory: {path}")


def check(paths, limit):
    """Prints the version of every Mach-O file; returns the number of the failures."""
    failures = 0

    for path in paths:
        found = False

        for name, data in files(path):
            try:
                is_macho, version = file_version(data)
            except (struct.error, ValueError) as error:
                raise MacosVersionError(f"{name}: damaged file: {error}") from error

            if not is_macho:
                continue

            found = True
            good = version is not None and version <= limit
            failures += not good
            shown = "no minimum version" if version is None else "macOS {}.{}".format(*version)
            print(f"{'ok' if good else 'FAIL'}: {name}: {shown}")

        if not found:
            print(f"FAIL: {path}: no Mach-O files")
            failures += 1

    return failures


def main(arguments=None):
    parser = argparse.ArgumentParser(description="Checks the minimum macOS version of the libraries and programs.")
    parser.add_argument("paths", nargs="+", type=pathlib.Path, help="a .tar.gz archive, a directory or a file")
    options = parser.parse_args(arguments)

    try:
        limit = deployment_target(CMAKE_LISTS.read_text(encoding="utf-8"))
        failures = check(options.paths, limit)
    except (MacosVersionError, OSError, tarfile.TarError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1

    if failures:
        print("error: {} failed checks; the minimum of CMakeLists.txt is macOS {}.{}".format(failures, *limit),
              file=sys.stderr)
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())
