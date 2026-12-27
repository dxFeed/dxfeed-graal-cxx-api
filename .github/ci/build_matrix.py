#!/usr/bin/env python3
# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

"""Prints the matrices of build.yml as one JSON object.

Usage: build_matrix.py <full|pr> [--without-macos] [matrix file]

`build` is the `include` list of the `build` job: `full` is every config x build type x sanitizer combination without
the excluded ones, `pr` is the `pullRequest` subset of it. Every `pullRequest` row must name a combination of the full
matrix by all of its keys. The field `ccache` of a row says if its job builds with ccache: the `pullRequest` rows do,
and those of `ccache.also`, but not those of `ccache.never`. The other rows run only in the full matrix, and their
caches would push those of the pull requests out of the 10 GB that GitHub gives a repository.

`symbols`, `headers` and `dynamicLinkTests` are the `config` lists of those jobs (`jobs` of the matrix file), the same
for both modes. `--without-macos` drops the macOS rows of all four matrices.
"""

import json
import pathlib
import sys

KEYS = ("name", "buildType", "sanitizers")
JOBS = ("symbols", "headers", "dynamicLinkTests")


def matches(row, combination):
    return all(row[key] == combination[key] for key in KEYS if key in row)


def build(matrix, full):
    combinations = [
        {"name": config["name"], "buildType": build_type, "sanitizers": sanitizers}
        for config in matrix["configs"]
        for build_type in matrix["buildTypes"]
        for sanitizers in matrix["sanitizers"]
    ]
    combinations = [c for c in combinations if not any(matches(e, c) for e in matrix["exclude"])]
    ccache = matrix["ccache"]
    unknown = [row for row in ccache["also"] + ccache["never"] if not any(matches(row, c) for c in combinations)]

    if unknown:
        raise SystemExit(f"ccache rows not in the full matrix: {unknown}")

    if not full:
        unknown = [row for row in matrix["pullRequest"] if set(row) != set(KEYS)]

        if unknown:
            raise SystemExit(f"pullRequest rows must have exactly the keys {KEYS}: {unknown}")

        missing = [row for row in matrix["pullRequest"] if not any(matches(row, c) for c in combinations)]

        if missing:
            raise SystemExit(f"pullRequest rows not in the full matrix: {missing}")

        combinations = [c for c in combinations if any(matches(row, c) for row in matrix["pullRequest"])]

    def uses_ccache(combination):
        cached = any(matches(row, combination) for row in matrix["pullRequest"] + ccache["also"])

        return cached and not any(matches(row, combination) for row in ccache["never"])

    configs = {config["name"]: config for config in matrix["configs"]}

    return [
        {
            "config": configs[c["name"]],
            "buildType": c["buildType"],
            "sanitizers": c["sanitizers"],
            "ccache": uses_ccache(c),
        }
        for c in combinations
    ]


def matrices(matrix, full, without_macos):
    result = {"build": build(matrix, full)} | {job: matrix["jobs"][job] for job in JOBS}

    if without_macos:
        result["build"] = [row for row in result["build"] if row["config"]["os"] != "macos"]
        result |= {job: [config for config in result[job] if config["os"] != "macos"] for job in JOBS}

    # An empty matrix fails its job, and with it ci-success.
    empty = [name for name, rows in result.items() if not rows]

    if empty:
        raise SystemExit(f"empty matrices: {empty}")

    return result


def main():
    args = sys.argv[1:]
    without_macos = "--without-macos" in args
    args = [arg for arg in args if arg != "--without-macos"]

    if len(args) not in (1, 2) or args[0] not in ("full", "pr"):
        raise SystemExit(__doc__)

    path = pathlib.Path(args[1]) if len(args) == 2 else pathlib.Path(__file__).with_name("build-matrix.json")
    print(json.dumps(matrices(json.loads(path.read_text(encoding="utf-8")), args[0] == "full", without_macos)))


if __name__ == "__main__":
    main()
