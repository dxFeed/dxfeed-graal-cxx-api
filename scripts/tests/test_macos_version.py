# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

"""Tests of scripts/macos_version.py: python3 -m unittest discover -s scripts/tests"""

import contextlib
import io
import pathlib
import re
import struct
import sys
import tarfile
import tempfile
import unittest

SCRIPTS = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(SCRIPTS))

import macos_version  # noqa: E402
from macos_version import MacosVersionError  # noqa: E402

LIMIT = macos_version.deployment_target(macos_version.CMAKE_LISTS.read_text(encoding="utf-8"))
NEWER = (LIMIT[0] + 1, 0)


def macho(version, command=macos_version.LC_BUILD_VERSION):
    """A Mach-O image with another load command before the one of the version; without a version for None."""
    commands = struct.pack("<2I", 0x1B, 24) + bytes(16)

    if version is not None:
        encoded = version[0] << 16 | version[1] << 8
        fields = (1, encoded, 0, 0) if command == macos_version.LC_BUILD_VERSION else (encoded, 0)
        commands += struct.pack(f"<{2 + len(fields)}I", command, 8 + 4 * len(fields), *fields)

    count = 1 if version is None else 2

    return macos_version.MACHO_64 + struct.pack("<7I", 0, 0, 0, count, len(commands), 0, 0) + commands


def static_library(*members):
    """An archive as ar of macOS writes it: the names are in the data, the members are aligned to 2 bytes."""
    data = macos_version.ARCHIVE

    for name, content in members:
        body = name + content
        data += b"%-16s%-12d%-6d%-6d%-8s%-10d`\n" % (b"#1/%d" % len(name), 0, 0, 0, b"644", len(body)) + body
        data += b"\n" * (len(body) % 2)

    return data


def universal(*contents):
    offset = 8 + 20 * len(contents)
    header = macos_version.UNIVERSAL + struct.pack(">I", len(contents))

    for content in contents:
        header += struct.pack(">5I", 0, 0, offset, len(content), 0)
        offset += len(content)

    return header + b"".join(contents)


class VersionTest(unittest.TestCase):
    def test_deployment_target(self):
        self.assertEqual((14, 0), macos_version.deployment_target(
            '    set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "The minimum macOS")\n'))

        with self.assertRaises(MacosVersionError):
            macos_version.deployment_target("project(x)")

    def test_file_version(self):
        for name, data, expected in (
                ("build version", macho((14, 2)), (True, (14, 2))),
                ("version min", macho((11, 0), macos_version.LC_VERSION_MIN_MACOSX), (True, (11, 0))),
                ("no version", macho(None), (True, None)),
                ("universal", universal(macho((11, 0)), macho((14, 0))), (True, (14, 0))),
                ("a class file of Java", macos_version.UNIVERSAL + struct.pack(">2H", 0, 65) + bytes(100),
                 (False, None)),
                ("static library", static_library((b"__.SYMDEF", bytes(8)), (b"a.o", macho((14, 0))),
                                                  (b"b.o", macho((15, 0))), (b"c.o", macho((13, 0)))), (True, (15, 0))),
                ("text", b"text", (False, None)),
                ("empty", b"", (False, None))):
            with self.subTest(name):
                self.assertEqual(expected, macos_version.file_version(data))


class CheckTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = pathlib.Path(directory.name)

    def run_main(self, *paths):
        output = io.StringIO()

        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            code = macos_version.main([str(path) for path in paths])

        return code, output.getvalue()

    def package(self, **contents):
        path = self.directory / "package.tar.gz"

        with tarfile.open(path, "w:gz") as archive:
            for name, data in {"README": b"text", **contents}.items():
                info = tarfile.TarInfo(f"package/{name}")
                info.size = len(data)
                archive.addfile(info, io.BytesIO(data))

        return path

    def test_good_archive(self):
        code, output = self.run_main(self.package(library=macho(LIMIT), tool=macho((LIMIT[0] - 1, 5))))

        self.assertEqual(0, code, output)
        self.assertEqual(2, output.count("ok: package.tar.gz: package/"))

    def test_newer_version_fails(self):
        path = self.package(library=macho(LIMIT), static=static_library((b"a.o", macho(LIMIT)), (b"b.o", macho(NEWER))))
        code, output = self.run_main(path)

        self.assertEqual(1, code)
        self.assertIn("ok: package.tar.gz: package/library", output)
        self.assertIn(f"FAIL: package.tar.gz: package/static: macOS {NEWER[0]}.0", output)

    def test_no_version_fails(self):
        code, output = self.run_main(self.package(library=macho(None)))

        self.assertEqual(1, code)
        self.assertIn("no minimum version", output)

    def test_every_path_needs_a_library(self):
        (self.directory / "good").mkdir()
        (self.directory / "good" / "library").write_bytes(macho(LIMIT))
        (self.directory / "empty").mkdir()

        self.assertEqual(0, self.run_main(self.directory / "good")[0])
        code, output = self.run_main(self.directory / "good", self.directory / "empty")
        self.assertEqual(1, code)
        self.assertIn("no Mach-O files", output)

    def test_errors(self):
        damaged = self.directory / "damaged"
        damaged.write_bytes(macho(LIMIT)[:40])

        for path in (damaged, self.directory / "missing"):
            with self.subTest(path.name):
                code, output = self.run_main(path)
                self.assertEqual(1, code)
                self.assertIn("error: ", output)


class AgreementTest(unittest.TestCase):
    def test_readme_names_the_version(self):
        text = (SCRIPTS.parent / "README.md").read_text(encoding="utf-8")
        versions = re.findall(r"^\| \[macOS\]\[macOS\] *\| (\S+)", text, re.MULTILINE)
        expected = f"{LIMIT[0]}+" if LIMIT[1] == 0 else f"{LIMIT[0]}.{LIMIT[1]}+"

        self.assertTrue(versions)
        self.assertEqual({expected}, set(versions))


if __name__ == "__main__":
    unittest.main()
