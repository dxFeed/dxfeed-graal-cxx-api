#!/usr/bin/env python3
# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

"""The version of the C API (DXFC_API_VERSION_* of include/dxfeed_graal_c_api/api.h) against the latest release.

    python3 scripts/c_api_version.py [--reference <tag>]

(On Windows: py -3 instead of python3.)

The release scripts do not change the version of the C API: a change of its interface raises it in the same pull
request (C_API.md, "Binary interface and versions"). This check compares the headers of include/dxfeed_graal_c_api/
with the ones of the reference, the latest release tag vX.Y.Z (without a suffix) in the history of HEAD, or
--reference. The interface is the text of the headers without the comments, the lines of DXFC_API_VERSION and the
blank space that does not separate tokens, so a change of the documentation or the layout is not a change of the
interface.

It fails when the version is lower than the one of the reference, or the interface differs while the major and minor
versions are the same: a patch release does not change the interface, and while the major version is 0 the minor one
is a part of the SONAME. Which of them to raise is for the author (from 1.0, the major one for an incompatible
change). A reference without the version (a release before the C API library) or no release in the history passes.
"""

import argparse
import os
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
HEADERS = "include/dxfeed_graal_c_api"
VERSION_HEADER = HEADERS + "/api.h"

TAG = re.compile(r"^v(\d+)\.(\d+)\.(\d+)$")
VERSION_LINE = re.compile(r"^[ \t]*#[ \t]*define[ \t]+DXFC_API_VERSION(_[A-Z]+)?\b.*$", re.MULTILINE)
# A string or character literal (kept as it is) or a comment, from left to right: "//" in a literal or in a block
# comment and "/*" in a line comment are not the start of a comment.
LITERAL_OR_COMMENT = re.compile(r"\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'|/\*.*?\*/|//[^\n]*", re.DOTALL)
DIRECTIVE = re.compile(r"^([ \t]*#.*)$", re.MULTILINE)
# A macro without parameters whose value starts with "(": "#define A (x)" differs from "#define A(x)", so the space
# is kept as a mark that is not a token of C.
OBJECT_MACRO = re.compile(r"^([ \t]*#[ \t]*define[ \t]+\w+)[ \t]+\(", re.MULTILINE)
# The blank space next to punctuation, which does not separate tokens: "f( int *x )" is "f(int*x)".
PUNCTUATION_SPACE = re.compile(r" ?([^\w\s]) ?")


class CheckError(Exception):
    pass


def parse_version(text):
    """(major, minor, patch) of DXFC_API_VERSION_* in the text of api.h, or None without them."""
    parts = []

    for part in ("MAJOR", "MINOR", "PATCH"):
        match = re.search(rf"^[ \t]*#[ \t]*define[ \t]+DXFC_API_VERSION_{part}[ \t]+(\d+)\b", text, re.MULTILINE)

        if not match:
            return None

        parts.append(int(match.group(1)))

    return tuple(parts)


def without_comment(match):
    """A literal as it is, a block comment as a space, a line comment as nothing."""
    text = match.group(0)

    if text.startswith("/*"):
        return " "

    return "" if text.startswith("//") else text


def interface(headers):
    """The interface of the headers {path: text}: their paths and texts without comments, the lines of
    DXFC_API_VERSION and the blank space."""
    result = []

    for path in sorted(headers):
        text = headers[path].replace("\r\n", "\n")
        text = LITERAL_OR_COMMENT.sub(without_comment, text)
        text = text.replace("\\\n", " ")
        text = VERSION_LINE.sub("", text)
        text = OBJECT_MACRO.sub("\\1\1(", text)
        # A directive is a line of its own ("#define A" and "#define A B" differ); other line breaks are blank space.
        text = DIRECTIVE.sub("\0\\1\0", text)
        text = PUNCTUATION_SPACE.sub(r"\1", " ".join(text.split()))
        result.append(path + ":\n" + re.sub("\0+", "\n", text).strip("\n"))

    return "\n".join(result)


def show(version):
    return ".".join(map(str, version))


NO_VERSION = f"{VERSION_HEADER} has no DXFC_API_VERSION_MAJOR, _MINOR and _PATCH"


def evaluate(reference_tag, reference_version, reference_interface, version, current_interface):
    """(passed, message) of the comparison with the reference."""
    if version is None:
        return False, NO_VERSION

    if reference_version is None:
        return True, f"the C API {show(version)}: the release {reference_tag} has no version of the C API"

    if version < reference_version:
        return False, (f"DXFC_API_VERSION {show(version)} is lower than {show(reference_version)} of the release "
                       f"{reference_tag}")

    if current_interface != reference_interface and version[:2] == reference_version[:2]:
        return False, (f"the interface of the C API ({HEADERS}) differs from the release {reference_tag}, but "
                       f"DXFC_API_VERSION {show(version)} keeps the major and minor versions of the "
                       f"release ({show(reference_version)}): raise the minor (or the major) version in {VERSION_HEADER}, a "
                       f"patch release does not change the interface (see C_API.md)")

    if version > reference_version:
        return True, f"the C API {show(version)}, raised from {show(reference_version)} of the release {reference_tag}"

    return True, f"the C API {show(version)}: the interface is the same as in the release {reference_tag}"


def git(root, *args):
    result = subprocess.run(["git", *args], cwd=root, capture_output=True, text=True, encoding="utf-8")

    if result.returncode != 0:
        raise CheckError(f"git {' '.join(args)} failed: {result.stderr.strip()}")

    return result.stdout


def latest_release(root):
    """The latest tag vX.Y.Z in the history of HEAD, or None."""
    tags = [tag for tag in git(root, "tag", "--merged", "HEAD").split() if TAG.match(tag)]

    return max(tags, key=lambda tag: tuple(map(int, TAG.match(tag).groups())), default=None)


def reference_headers(root, tag):
    """{path: text} of the headers of the C API at the tag."""
    paths = git(root, "ls-tree", "-r", "--name-only", tag, "--", HEADERS).split()

    return {path: git(root, "show", f"{tag}:{path}") for path in paths if path.endswith(".h")}


def current_headers(root):
    return {path.relative_to(root).as_posix(): path.read_text(encoding="utf-8")
            for path in sorted((root / HEADERS).rglob("*.h"))}


def check(root, reference=None):
    """(passed, message)."""
    headers = current_headers(root)
    version = parse_version(headers.get(VERSION_HEADER, ""))
    tag = reference or latest_release(root)

    if version is None:
        return False, NO_VERSION

    if tag is None:
        return True, f"the C API {show(version)}: no release in the history of HEAD"

    old = reference_headers(root, tag)

    return evaluate(tag, parse_version(old.get(VERSION_HEADER, "")), interface(old), version, interface(headers))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--reference", help="the release tag to compare with (default: the latest one of HEAD)")
    parser.add_argument("--root", type=pathlib.Path, default=ROOT, help=argparse.SUPPRESS)
    args = parser.parse_args(argv)

    try:
        passed, message = check(args.root, args.reference)
    except CheckError as error:
        passed, message = False, str(error)

    if passed:
        print(f"c_api_version: {message}")
        return 0

    if os.environ.get("GITHUB_ACTIONS") == "true":
        print(f"::error::c_api_version: {message}")

    print(f"c_api_version: FAIL: {message}", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
