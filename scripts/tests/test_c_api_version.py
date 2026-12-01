# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

"""Tests of scripts/c_api_version.py: python3 -m unittest discover -s scripts/tests"""

import contextlib
import io
import pathlib
import subprocess
import sys
import tempfile
import unittest

SCRIPTS = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(SCRIPTS))

import c_api_version  # noqa: E402


def api_h(version=(0, 1, 0), functions="int dxfc_a(int x);\n", comment="/** A function. */\n"):
    major, minor, patch = version
    return (f"// Copyright\n#ifndef API_H\n#define API_H\n"
            f"#define DXFC_API_VERSION_MAJOR {major}\n#define DXFC_API_VERSION_MINOR {minor}\n"
            f"#define DXFC_API_VERSION_PATCH {patch}\n"
            f"#define DXFC_API_VERSION (DXFC_API_VERSION_MAJOR * 1000000 + DXFC_API_VERSION_MINOR * 1000)\n"
            f"{comment}{functions}#endif\n")


class ParseVersionTest(unittest.TestCase):
    def test_version(self):
        self.assertEqual(c_api_version.parse_version(api_h((1, 2, 3))), (1, 2, 3))

    def test_no_version(self):
        self.assertIsNone(c_api_version.parse_version("#define DXFC_API_VERSION_MAJOR 0\n"))


class InterfaceTest(unittest.TestCase):
    @staticmethod
    def of(text):
        return c_api_version.interface({"include/dxfeed_graal_c_api/api.h": text})

    def test_comments_version_and_blank_space_are_not_the_interface(self):
        self.assertEqual(self.of(api_h()), self.of(api_h((0, 2, 5), comment="/**\n * Other\n * text.\n */\n// x\n")))
        self.assertEqual(self.of(api_h()), self.of(api_h(functions="int  dxfc_a(\r\n    int x);\r\n")))

    def test_declarations_are(self):
        self.assertNotEqual(self.of(api_h()), self.of(api_h(functions="int dxfc_a(long x);\n")))
        self.assertNotEqual(self.of(api_h()), self.of(api_h(functions="int dxfc_a(int x);\nint dxfc_b(void);\n")))

    def test_the_end_of_a_directive_is(self):
        self.assertNotEqual(self.of("#define DXFC_A\nB\n"), self.of("#define DXFC_A B\n"))
        self.assertNotEqual(self.of("int a;\n#define DXFC_A\n"), self.of("int a;\n#define DXFC_A\nint b;\n"))
        self.assertIn("{\n#else\n", self.of("extern \"C\" {\n#else\n#endif\n"))
        self.assertEqual(self.of("#define DXFC_A(x) \\\n    (x)\n"), self.of("#define DXFC_A(x) (x)\n"))

    def test_comment_marks_in_comments_and_literals(self):
        functions = "int dxfc_a(int x);\n"
        commented = "// see /* here\n" + functions + "/* // there */\n"
        self.assertEqual(self.of(api_h(functions=functions)), self.of(api_h(functions=commented)))
        self.assertNotEqual(self.of(api_h(functions=commented)),
                            self.of(api_h(functions=commented.replace("int x", "long x"))))
        self.assertNotEqual(self.of("#define DXFC_S \"a // b\"\n"), self.of("#define DXFC_S \"a // c\"\n"))
        self.assertEqual(self.of("#define DXFC_C '\"' // \" x\n"), self.of("#define DXFC_C '\"' // \" y\n"))

    def test_macro_with_and_without_parameters(self):
        self.assertNotEqual(self.of("#define DXFC_F (x) x\n"), self.of("#define DXFC_F(x) x\n"))
        self.assertEqual(self.of("#define DXFC_F (x)\n"), self.of("# define  DXFC_F  ( x )\n"))

    def test_another_header_is(self):
        headers = {"include/dxfeed_graal_c_api/api.h": api_h()}
        more = {**headers, "include/dxfeed_graal_c_api/types.h": "typedef int dxfc_t;\n"}
        self.assertNotEqual(c_api_version.interface(headers), c_api_version.interface(more))


class EvaluateTest(unittest.TestCase):
    def test_cases(self):
        same, other = "a", "b"
        cases = [
            # reference version, interface, current version, interface, passed
            (None, same, (0, 1, 0), other, True),
            ((0, 1, 0), same, (0, 1, 0), same, True),
            ((0, 1, 0), same, (0, 1, 0), other, False),
            ((0, 1, 0), same, (0, 2, 0), other, True),
            ((0, 1, 0), same, (0, 1, 1), same, True),
            ((0, 1, 0), same, (0, 1, 1), other, False),
            ((1, 2, 0), same, (1, 3, 0), other, True),
            ((1, 2, 0), same, (2, 0, 0), other, True),
            ((1, 2, 0), same, (1, 2, 1), other, False),
            ((0, 2, 0), same, (0, 1, 9), other, False),
            ((0, 2, 0), same, None, same, False),
        ]

        for reference_version, reference_interface, version, current_interface, passed in cases:
            with self.subTest(reference=reference_version, version=version, changed=reference_interface != current_interface):
                result, message = c_api_version.evaluate("v9.1.0", reference_version, reference_interface, version,
                                                         current_interface)
                self.assertEqual(result, passed, message)


class CheckTest(unittest.TestCase):
    """The check in a git repository with release tags."""

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.root = pathlib.Path(self.directory.name)
        self.git("init", "-q", "-b", "main")
        self.git("config", "user.name", "Test")
        self.git("config", "user.email", "test@example.com")
        self.git("config", "commit.gpgsign", "false")
        self.git("config", "core.autocrlf", "false")

    def tearDown(self):
        self.directory.cleanup()

    def git(self, *args):
        subprocess.run(["git", *args], cwd=self.root, check=True, capture_output=True)

    def commit(self, text, tag=None):
        path = self.root / c_api_version.VERSION_HEADER
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(text.encode())
        self.git("add", ".")
        self.git("commit", "-q", "-m", "change")

        if tag:
            self.git("tag", tag)

    def write(self, text):
        (self.root / c_api_version.VERSION_HEADER).write_bytes(text.encode())

    def run_check(self, *args):
        """(exit code, output) of the script in the repository."""
        output = io.StringIO()

        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            code = c_api_version.main(["--root", str(self.root), *args])

        return code, output.getvalue()

    def test_no_release(self):
        self.commit(api_h())
        self.assertEqual(self.run_check()[0], 0)

    def test_reference_without_version(self):
        self.commit("int dxfc_a(int x);\n", tag="v9.0.0")
        self.write(api_h(functions="int dxfc_a(int x);\nint dxfc_b(void);\n"))
        code, output = self.run_check()
        self.assertEqual(code, 0, output)
        self.assertIn("v9.0.0 has no version", output)

    def test_changes_against_the_latest_release(self):
        self.commit(api_h((0, 1, 0)), tag="v9.1.0")
        self.commit(api_h((0, 2, 0), functions="int dxfc_a(long x);\n"), tag="v9.2.0")
        self.commit(api_h((0, 2, 0), functions="int dxfc_a(long x);\n", comment="/** Changed. */\n"),
                    tag="v9.3.0-rc1")  # not a release: the reference is v9.2.0

        code, output = self.run_check()
        self.assertEqual(code, 0, output)
        self.assertIn("same as in the release v9.2.0", output)

        self.write(api_h((0, 2, 0), functions="int dxfc_a(long x);\nint dxfc_b(void);\n"))
        code, output = self.run_check()
        self.assertEqual(code, 1, output)
        self.assertIn("DXFC_API_VERSION 0.2.0 keeps the major and minor versions", output)

        self.write(api_h((0, 3, 0), functions="int dxfc_a(long x);\nint dxfc_b(void);\n"))
        self.assertEqual(self.run_check()[0], 0)

        self.write(api_h((0, 1, 0), functions="int dxfc_a(long x);\n"))
        code, output = self.run_check()
        self.assertEqual(code, 1, output)
        self.assertIn("lower", output)

    def test_explicit_reference(self):
        self.commit(api_h((0, 1, 0)), tag="v9.1.0")
        self.commit(api_h((0, 2, 0), functions="int dxfc_b(void);\n"), tag="v9.2.0")
        self.assertEqual(self.run_check("--reference", "v9.1.0")[0], 0)
        self.write(api_h((0, 1, 0), functions="int dxfc_b(void);\n"))
        self.assertEqual(self.run_check("--reference", "v9.1.0")[0], 1)

    def test_no_version_fails(self):
        self.commit(api_h(), tag="v9.1.0")
        self.write("int dxfc_a(int x);\n")
        code, output = self.run_check()
        self.assertEqual(code, 1, output)
        self.assertIn("has no DXFC_API_VERSION", output)


if __name__ == "__main__":
    unittest.main()
