# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

"""Tests of SCRIPTS_AND_CI.md, the inventory of the scripts: python3 -m unittest discover -s scripts/tests

Every script in scripts/, every CI helper in .github/ci/ (a file or a directory), every local action in .github/actions/
and every workflow in .github/workflows/ must be listed in the inventory, and every path the inventory names in
backquotes must exist.
"""

import pathlib
import re
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
INVENTORY = "SCRIPTS_AND_CI.md"

# A path in backquotes, alone (not a command line with arguments).
PATH_PATTERN = re.compile(r"`((?:scripts|\.github|docs|fuzz)/[^`\s]*)`")


def expected_entries(root):
    """The paths the inventory must name; a directory ends with a slash."""
    entries = set()

    for path in (root / "scripts").iterdir():
        if path.is_file():
            entries.add(f"scripts/{path.name}")

    for path in (root / ".github" / "ci").iterdir():
        entries.add(f".github/ci/{path.name}/" if path.is_dir() else f".github/ci/{path.name}")

    for path in (root / ".github" / "actions").iterdir():
        if path.is_dir():
            entries.add(f".github/actions/{path.name}/")

    for path in (root / ".github" / "workflows").iterdir():
        if path.is_file():
            entries.add(f".github/workflows/{path.name}")

    return entries


def named_paths(text):
    return set(PATH_PATTERN.findall(text))


def missing_entries(root, text):
    """The expected paths the inventory does not name."""
    named = named_paths(text)
    return sorted(entry for entry in expected_entries(root) if entry not in named)


def stale_paths(root, text):
    """The paths the inventory names that do not exist."""
    return sorted(path for path in named_paths(text) if not (root / path.rstrip("/")).exists())


class InventoryTest(unittest.TestCase):
    def test_lists_every_script_and_ci_file(self):
        text = (ROOT / INVENTORY).read_text(encoding="utf-8")
        self.assertEqual(missing_entries(ROOT, text), [], f"add these to {INVENTORY}")

    def test_names_only_existing_paths(self):
        text = (ROOT / INVENTORY).read_text(encoding="utf-8")
        self.assertEqual(stale_paths(ROOT, text), [], f"remove or fix these in {INVENTORY}")


class InventoryCheckTest(unittest.TestCase):
    """The checks themselves, on a small tree."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = pathlib.Path(self.temp.name)

        for path in ("scripts/tool.py", "scripts/tests/test_tool.py", ".github/ci/check.sh",
                     ".github/ci/consumer/CMakeLists.txt", ".github/actions/setup/action.yml",
                     ".github/workflows/ci.yml"):
            (self.root / path).parent.mkdir(parents=True, exist_ok=True)
            (self.root / path).write_text("", encoding="utf-8")

        (self.root / "scripts" / "__pycache__").mkdir()
        self.text = ("`scripts/tool.py`, `.github/ci/check.sh`, `.github/ci/consumer/`, `.github/actions/setup/`, "
                     "`.github/workflows/ci.yml`; run `python3 scripts/tool.py --help`.")

    def tearDown(self):
        self.temp.cleanup()

    def test_complete(self):
        self.assertEqual(missing_entries(self.root, self.text), [])
        self.assertEqual(stale_paths(self.root, self.text), [])

    def test_new_script_is_missing(self):
        (self.root / "scripts" / "new_tool.py").write_text("", encoding="utf-8")
        self.assertEqual(missing_entries(self.root, self.text), ["scripts/new_tool.py"])

    def test_new_action_is_missing(self):
        (self.root / ".github" / "actions" / "cache").mkdir()
        self.assertEqual(missing_entries(self.root, self.text), [".github/actions/cache/"])

    def test_removed_helper_is_stale(self):
        text = self.text + " `.github/ci/old-check/`"
        self.assertEqual(stale_paths(self.root, text), [".github/ci/old-check/"])

    def test_tests_and_cache_are_not_required(self):
        self.assertNotIn("scripts/tests", " ".join(expected_entries(self.root)))
        self.assertNotIn("__pycache__", " ".join(expected_entries(self.root)))

    def test_command_lines_are_not_paths(self):
        self.assertNotIn("scripts/tool.py --help", named_paths(self.text))


if __name__ == "__main__":
    unittest.main()
