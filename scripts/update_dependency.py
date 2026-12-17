#!/usr/bin/env python3
# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

"""Update a dependency to a new version, or list the dependencies that have a newer release.

    python3 scripts/update_dependency.py <dependency> <version> [--dry-run] [--pr-files DIR]
    python3 scripts/update_dependency.py --pending

(On Windows: py -3 instead of python3.)

<dependency> is one of graal-native-sdk, boost, glfw, imgui, implot: the dependencies that CMake downloads by version
and checks by SHA-256. The update sets the version and the hashes in CMakeLists.txt and the version in deps.json,
DEPENDENCIES.md, THIRD_PARTY_LICENSES.md (ImPlot) and the badge of README.md (the SDK):
- graal-native-sdk: every DXFEED_GRAAL_NATIVE_SDK_SHA256_<archive> line from the SHA256SUMS asset of the release, all
  or nothing; DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION stays, it is raised on purpose;
- boost: the digest of the release asset boost-<version>-cmake.tar.xz (boost-<version>.tar.xz before 1.85.0); the URL
  in CMakeLists.txt takes the name of the asset;
- glfw, imgui, implot: the SHA-256 of the archive of the tag, which is downloaded.
The same version again changes nothing; an older version is an error. --dry-run prints the diff and writes nothing.
--pr-files writes title.txt and body.md of the pull request (the checklist of the manual steps) into DIR.

--pending prints JSON: "updates", the dependencies above with a newer latest release on GitHub, and "report", the
other dependencies (copies in third_party/, pinned by tag or commit) with a newer release or an unknown one, for an
update by hand. The latest release is the one of /releases/latest; set GITHUB_TOKEN to raise the API rate limit.
DEPENDENCIES.md, "Updating a dependency", describes the procedure.
"""

import argparse
import dataclasses
import difflib
import hashlib
import json
import os
import pathlib
import re
import sys
import time
import urllib.error
import urllib.request

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import sbom  # noqa: E402

ROOT = sbom.ROOT
USER_AGENT = "dxfeed-graal-cxx-api-update-dependency"
VERSION_PATTERN = re.compile(r"\d+(?:\.\d+)*[a-z]*")
SDK_HASH_LINE = re.compile(r'^set\(DXFEED_GRAAL_NATIVE_SDK_SHA256_(?P<archive>[\w.-]+) "(?P<hash>[0-9a-f]{64})"\)',
                           re.MULTILINE)
FILES = ("CMakeLists.txt", "deps.json", "DEPENDENCIES.md", "THIRD_PARTY_LICENSES.md", "README.md")


class UpdateError(Exception):
    pass


@dataclasses.dataclass(frozen=True)
class Automatic:
    """A dependency that CMake downloads by version and checks by SHA-256."""

    key: str  # the name on the command line and in the branch of the pull request
    name: str  # as in DEPENDENCIES.md
    repository: str
    tag: str  # {v} is the version
    variable: str  # the version in CMakeLists.txt
    hash: str  # how the hash is found: "sdk", "asset" (the digest of the release asset) or "archive" (of the tag)
    hash_variable: str = ""
    deps_json: str = ""  # the key in deps.json, if it has one
    # For "asset": the names of the release asset, {v} is the version. The first one that the release has is taken,
    # and the URL of CMakeLists.txt (the name with ${<variable>}) follows it.
    assets: tuple = ()
    license_link: str = ""  # THIRD_PARTY_LICENSES.md links the license at the tag: blob/<tag>/<path>
    checklist: tuple = ()  # the steps of the pull request besides the common ones


def _sbom_dependency(variable):
    return next(d for d in sbom.DEPENDENCIES if d.variable == variable)


def _from_sbom(key, variable, hash_kind, **kwargs):
    dependency = _sbom_dependency(variable)
    return Automatic(key, dependency.name, dependency.repository, dependency.tag, variable, hash_kind,
                     deps_json=dependency.deps_json, **kwargs)


AUTOMATIC = {
    "graal-native-sdk": Automatic(
        "graal-native-sdk", "dxFeed Graal Native SDK", "dxFeed/dxfeed-graal-native-sdk", "v{v}",
        "DXFEED_GRAAL_NATIVE_SDK_VERSION", "sdk", deps_json="graal-native-sdk",
        checklist=("Decide whether `DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION` in `CMakeLists.txt` follows the new "
                   "version (it is raised when the library needs the new SDK).",
                   "The SDK version in the sample output of `README.md`.")),
    # The CMake archive of Boost is boost-<version>-cmake.tar.xz since 1.85.0, boost-<version>.tar.xz before.
    "boost": _from_sbom("boost", "BOOST_VERSION", "asset", hash_variable="BOOST_SHA256",
                        assets=("boost-{v}-cmake.tar.xz", "boost-{v}.tar.xz")),
    "glfw": _from_sbom("glfw", "GLFW_VERSION", "archive", hash_variable="GLFW_SHA256"),
    "imgui": _from_sbom("imgui", "IMGUI_VERSION", "archive", hash_variable="IMGUI_SHA256"),
    "implot": _from_sbom("implot", "IMPLOT_VERSION", "archive", hash_variable="IMPLOT_SHA256",
                         license_link="epezent/implot/blob/v{v}/LICENSE"),
}


@dataclasses.dataclass(frozen=True)
class Reported:
    """A dependency that is updated by hand: the report only shows its newer release."""

    name: str
    repository: str
    tag: str
    variable: str = ""  # the version in CMakeLists.txt
    deps_json: str = ""  # or the key in deps.json


# CPM.cmake is a build tool, not a dependency of the library.
REPORTED = tuple(Reported(d.name, d.repository, d.tag, d.variable) for d in sbom.DEPENDENCIES
                 if d.variable not in {a.variable for a in AUTOMATIC.values()} and d.name != "CPM.cmake") + (
    Reported("nanobench", "martinus/nanobench", "v{v}", deps_json="nanobench"),
)


def version_key(version):
    """1.92.9 < 1.92.9b < 1.93 = 1.93.0: the numbers first, then the suffix."""
    match = re.fullmatch(r"(?P<numbers>\d+(?:\.\d+)*)(?P<suffix>[a-z]*)", version)
    if not match:
        raise UpdateError(f"version {version} is not N[.N...][suffix]")
    numbers = [int(part) for part in match["numbers"].split(".")]
    while len(numbers) > 1 and numbers[-1] == 0:
        numbers.pop()
    return tuple(numbers), match["suffix"]


def is_major(old, new):
    return version_key(new)[0][0] != version_key(old)[0][0]


def version_of_tag(tag, template):
    """The version in the tag, or None when the tag does not follow the template of the dependency."""
    prefix, _, suffix = template.partition("{v}")
    match = re.fullmatch(re.escape(prefix) + r"(?P<v>.+?)" + re.escape(suffix), tag)
    if not match or not VERSION_PATTERN.fullmatch(match["v"]):
        return None
    return match["v"]


def _request(url, accept=None):
    headers = {"User-Agent": USER_AGENT}
    if accept:
        headers["Accept"] = accept
    if url.startswith("https://api.github.com/") and os.environ.get("GITHUB_TOKEN"):
        headers["Authorization"] = f"Bearer {os.environ['GITHUB_TOKEN']}"
    return urllib.request.Request(url, headers=headers)


RETRIES = 3


def _read(request, timeout):
    """The body of a response; a rate limit, a server error or a network error is retried with a pause."""
    for attempt in range(1, RETRIES + 1):
        try:
            with urllib.request.urlopen(request, timeout=timeout) as response:
                return response.read()
        except urllib.error.HTTPError as e:
            if attempt == RETRIES or not (e.code == 429 or e.code >= 500):
                raise
        except (urllib.error.URLError, TimeoutError, ConnectionError):
            if attempt == RETRIES:
                raise
        print(f"retry {request.full_url}", file=sys.stderr, flush=True)
        time.sleep(10 * attempt)


def latest_release(repository):
    """The tag of the latest release (not a draft or a pre-release), or None without one."""
    try:
        return json.loads(_read(_request(f"https://api.github.com/repos/{repository}/releases/latest",
                                         "application/vnd.github+json"), 60))["tag_name"]
    except urllib.error.HTTPError as e:
        if e.code == 404:
            return None
        raise UpdateError(f"the latest release of {repository}: HTTP {e.code}") from e
    except (urllib.error.URLError, TimeoutError, ConnectionError) as e:
        raise UpdateError(f"the latest release of {repository}: {getattr(e, 'reason', e)}") from e


def release_assets(repository, tag):
    """{name: SHA-256} of the assets of a release; None for an asset without a digest (an older release)."""
    url = f"https://api.github.com/repos/{repository}/releases/tags/{tag}"
    try:
        assets = json.loads(_read(_request(url, "application/vnd.github+json"), 60)).get("assets", [])
    except urllib.error.HTTPError as e:
        raise UpdateError(f"the release {tag} of {repository}: HTTP {e.code}; is the version released?") from e
    except (urllib.error.URLError, TimeoutError, ConnectionError) as e:
        raise UpdateError(f"the release {tag} of {repository}: {getattr(e, 'reason', e)}") from e
    result = {}
    for asset in assets:
        digest = asset.get("digest") or ""
        result[asset["name"]] = digest.removeprefix("sha256:") if digest.startswith("sha256:") else None
    return result


def download(url):
    print(f"download {url}", file=sys.stderr, flush=True)
    try:
        return _read(_request(url), 300)
    except urllib.error.HTTPError as e:
        raise UpdateError(f"{url}: HTTP {e.code}; is the version released?") from e
    except (urllib.error.URLError, TimeoutError, ConnectionError) as e:
        raise UpdateError(f"{url}: {getattr(e, 'reason', e)}") from e


@dataclasses.dataclass
class Network:
    """The calls to GitHub; the tests replace them."""

    latest_release: object = latest_release
    release_assets: object = release_assets
    download: object = download


def parse_sha256sums(text):
    sums = {}
    for line in text.splitlines():
        parts = line.split()
        if len(parts) == 2:
            name = parts[1].lstrip("*")
            sums[name.removeprefix("./")] = parts[0].lower()
    return sums


def read_files(root):
    # newline="" keeps the line endings of the checkout (Path.read_text has no newline before Python 3.13).
    result = {}
    for name in FILES:
        with open(root / name, encoding="utf-8", newline="") as file:
            result[name] = file.read()
    return result


def cmake_value(cmake_text, variable):
    match = re.search(rf'^set\({re.escape(variable)} "(?P<value>[^"]*)"', cmake_text, re.MULTILINE)
    if not match:
        raise UpdateError(f"no set({variable} ...) in CMakeLists.txt")
    return match["value"]


def set_cmake_value(cmake_text, variable, value):
    text, count = re.subn(rf'^(set\({re.escape(variable)} ")[^"]*(")', lambda m: m[1] + value + m[2], cmake_text,
                          count=1, flags=re.MULTILINE)
    if not count:
        raise UpdateError(f"no set({variable} ...) in CMakeLists.txt")
    return text


def replace_all(text, old, new, what):
    if old not in text:
        raise UpdateError(f"{what}: no {old!r}")
    return text.replace(old, new)


def compute_hashes(dependency, cmake_text, version, network):
    """({variable: SHA-256}, the name of the release asset for "asset" or None) of the new version."""
    tag = dependency.tag.format(v=version)
    if dependency.hash == "sdk":
        archives = [m["archive"] for m in SDK_HASH_LINE.finditer(cmake_text)]
        if not archives:
            raise UpdateError("no set(DXFEED_GRAAL_NATIVE_SDK_SHA256_<archive> ...) lines in CMakeLists.txt")
        base = f"https://github.com/{dependency.repository}/releases/download/{tag}/"
        sums = parse_sha256sums(network.download(base + "SHA256SUMS").decode("utf-8"))
        hashes = {}
        for archive in archives:
            name = f"graal-native-sdk-{version}-{archive}.zip"
            if name not in sums:
                raise UpdateError(f"{name} is not in SHA256SUMS of the release {tag}")
            hashes[f"DXFEED_GRAAL_NATIVE_SDK_SHA256_{archive}"] = sums[name]
        return hashes, None
    if dependency.hash == "asset":
        assets = network.release_assets(dependency.repository, tag)
        asset = next((a for a in dependency.assets if a.format(v=version) in assets), None)
        if asset is None:
            names = " or ".join(a.format(v=version) for a in dependency.assets)
            raise UpdateError(f"the release {tag} of {dependency.repository} has no asset {names}")
        name = asset.format(v=version)
        digest = assets[name]
        if digest is None:
            data = network.download(f"https://github.com/{dependency.repository}/releases/download/{tag}/{name}")
            digest = hashlib.sha256(data).hexdigest()
        return {dependency.hash_variable: digest}, asset
    data = network.download(f"https://github.com/{dependency.repository}/archive/refs/tags/{tag}.zip")
    return {dependency.hash_variable: hashlib.sha256(data).hexdigest()}, None


def updated_files(dependency, files, old, new, hashes, asset=None):
    """The new texts of the files (only the changed ones). asset: the release asset that CMake downloads."""
    result = dict(files)
    cmake = set_cmake_value(files["CMakeLists.txt"], dependency.variable, new)
    if dependency.hash == "sdk":
        cmake = set_cmake_value(cmake, "DXFEED_GRAAL_NATIVE_SDK_SHA256_VERSION", new)
    for variable, value in hashes.items():
        cmake = set_cmake_value(cmake, variable, value)
    if asset:
        # The name in the URL of CMakeLists.txt, with ${<variable>} for the version.
        in_cmake = [a.format(v="${" + dependency.variable + "}") for a in dependency.assets]
        current = [name for name in in_cmake if f"/{name}" in cmake]
        if len(current) != 1:
            raise UpdateError(f"CMakeLists.txt must download exactly one of {', '.join(in_cmake)}")
        cmake = cmake.replace(f"/{current[0]}", f"/{asset.format(v='${' + dependency.variable + '}')}")
    result["CMakeLists.txt"] = cmake

    if old != new:
        if dependency.deps_json:
            result["deps.json"] = replace_all(files["deps.json"], f'"{dependency.deps_json}": "{old}"',
                                              f'"{dependency.deps_json}": "{new}"', "deps.json")
        link = re.compile(rf"(\[{re.escape(dependency.name)}\]\([^)\s]*\) v){re.escape(old)}(?![\w.])")
        text, count = link.subn(lambda m: m[1] + new, files["DEPENDENCIES.md"])
        if not count:
            raise UpdateError(f"DEPENDENCIES.md: no [{dependency.name}](...) v{old}")
        result["DEPENDENCIES.md"] = text
        if dependency.license_link:
            result["THIRD_PARTY_LICENSES.md"] = replace_all(
                files["THIRD_PARTY_LICENSES.md"], dependency.license_link.format(v=old),
                dependency.license_link.format(v=new), "THIRD_PARTY_LICENSES.md")
        if dependency.hash == "sdk":
            result["README.md"] = replace_all(files["README.md"], f"Graal%20Native%20SDK-v{old}-",
                                              f"Graal%20Native%20SDK-v{new}-", "README.md")
    return {name: text for name, text in result.items() if text != files[name]}


def pull_request(dependency, old, new, changed, asset=None):
    """(title, body) of the pull request of the update. changed: the changed files; asset: the release asset that
    CMakeLists.txt downloads now instead of another one."""
    major = is_major(old, new)
    title = f"[C++] Update {dependency.name} to {new}" + (" (major version)" if major else "")
    steps = list(dependency.checklist)
    if major:
        steps.insert(0, f"A major version: check the changes of {dependency.name} that break compatibility.")
    steps += ["A release note in `release-notes/` if the update changes the library for its users.",
              "The manual steps of `DEPENDENCIES.md`, \"Updating a dependency\"."]
    lines = [f"Updates {dependency.name} from {old} to {new}: the version and the SHA-256 "
             f"({', '.join(f'`{name}`' for name in sorted(changed))}).",
             "",
             f"Release: https://github.com/{dependency.repository}/releases/tag/{dependency.tag.format(v=new)}",
             ""]
    if asset:
        lines += [f"`CMakeLists.txt` now downloads the release asset `{asset.format(v=new)}`: the release has no "
                  "asset of the name it downloaded before.", ""]
    lines += ["Before merging:", ""]
    lines += [f"- [ ] {step}" for step in steps]
    lines += ["", "Opened by the workflow `update-dependencies.yml` (`scripts/update_dependency.py`)."]
    return title, "\n".join(lines) + "\n"


def update(key, version, root=ROOT, network=None, dry_run=False, pr_files=None):
    """Returns True when the files changed (or would change with dry_run)."""
    network = network or Network()
    if key not in AUTOMATIC:
        raise UpdateError(f"unknown dependency {key}; known: {', '.join(AUTOMATIC)}")
    if not VERSION_PATTERN.fullmatch(version):
        raise UpdateError(f"version {version} is not N[.N...][suffix]")
    dependency = AUTOMATIC[key]
    files = read_files(root)
    old = cmake_value(files["CMakeLists.txt"], dependency.variable)
    if version_key(version) < version_key(old):
        raise UpdateError(f"{dependency.name} {version} is older than the current {old}")

    hashes, asset = compute_hashes(dependency, files["CMakeLists.txt"], version, network)
    changed = updated_files(dependency, files, old, version, hashes, asset)
    if not changed:
        print(f"{dependency.name} {version}: up to date")
        return False

    if pr_files is not None:
        in_cmake = asset.format(v="${" + dependency.variable + "}") if asset else ""
        new_asset = asset if asset and f"/{in_cmake}" not in files["CMakeLists.txt"] else None
        title, body = pull_request(dependency, old, version, changed, new_asset)
        pr_files.mkdir(parents=True, exist_ok=True)
        (pr_files / "title.txt").write_text(title + "\n", encoding="utf-8", newline="\n")
        (pr_files / "body.md").write_text(body, encoding="utf-8", newline="\n")
    if dry_run:
        for name, text in changed.items():
            before, after = (t.replace("\r\n", "\n").splitlines(keepends=True) for t in (files[name], text))
            sys.stdout.writelines(difflib.unified_diff(before, after, f"a/{name}", f"b/{name}"))
    else:
        for name, text in changed.items():
            (root / name).write_text(text, encoding="utf-8", newline="")
    print(f"{dependency.name} {old} -> {version}: {'would change' if dry_run else 'changed'} "
          f"{', '.join(sorted(changed))}")
    return True


def pending(root=ROOT, network=None):
    """{"updates": [{"dependency", "version"}], "report": [{"name", "current", "latest", "tag", "repository"}]}.

    "latest" and "tag" are null when the latest release is unknown: no release, or a tag that does not follow the
    template.
    """
    network = network or Network()
    files = read_files(root)
    deps_json = json.loads(files["deps.json"])
    updates, report = [], []

    def latest_release(dependency):
        tag = network.latest_release(dependency.repository)
        version = version_of_tag(tag, dependency.tag) if tag else None
        return (version, tag) if version else (None, None)

    def row(dependency, current, latest, tag):
        return {"name": dependency.name, "current": current, "latest": latest, "tag": tag,
                "repository": dependency.repository}

    for dependency in AUTOMATIC.values():
        current = cmake_value(files["CMakeLists.txt"], dependency.variable)
        latest, tag = latest_release(dependency)
        if latest is None:
            report.append(row(dependency, current, None, None))
        elif version_key(latest) > version_key(current):
            updates.append({"dependency": dependency.key, "version": latest})
    for dependency in REPORTED:
        current = (cmake_value(files["CMakeLists.txt"], dependency.variable) if dependency.variable
                   else deps_json[dependency.deps_json])
        latest, tag = latest_release(dependency)
        if latest is None or version_key(latest) > version_key(current):
            report.append(row(dependency, current, latest, tag))
    return {"updates": updates, "report": report}


def report_markdown(report):
    """The body of the issue of the dependencies that are updated by hand."""
    lines = ["The dependencies with a newer release that `update-dependencies.yml` does not update by itself "
             "(copies in `third_party/`, pinned by tag or commit), and the dependencies whose latest release it "
             "cannot read. `DEPENDENCIES.md`, \"Updating a dependency\", describes the update. The workflow rewrites "
             "this table on every run and closes the issue when the table is empty.",
             "",
             "| Dependency | Current version | New version |",
             "|------------|-----------------|-------------|"]
    for row in report:
        latest = (f"[{row['latest']}](https://github.com/{row['repository']}/releases/tag/{row['tag']})"
                  if row["latest"] else "unknown: no release, or a tag of another form")
        lines.append(f"| [{row['name']}](https://github.com/{row['repository']}) | {row['current']} | {latest} |")
    return "\n".join(lines) + "\n"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("dependency", nargs="?", choices=list(AUTOMATIC))
    parser.add_argument("version", nargs="?")
    parser.add_argument("--dry-run", action="store_true", help="print the diff, change nothing")
    parser.add_argument("--pr-files", type=pathlib.Path, help="write title.txt and body.md of the pull request here")
    parser.add_argument("--pending", action="store_true", help="print the pending updates as JSON")
    parser.add_argument("--report", type=pathlib.Path,
                        help="with --pending: write the Markdown table of the report into this file")
    parser.add_argument("--root", type=pathlib.Path, default=ROOT, help=argparse.SUPPRESS)
    args = parser.parse_args(argv)
    single = args.dependency or args.version or args.dry_run or args.pr_files
    if args.pending == bool(single) or (not args.pending and not args.version) or (args.report and not args.pending):
        parser.error("give <dependency> <version> [--dry-run] [--pr-files DIR], or --pending [--report FILE]")
    try:
        if args.pending:
            result = pending(args.root)
            print(json.dumps(result, indent=2))
            if args.report:
                args.report.write_text(report_markdown(result["report"]) if result["report"] else "",
                                       encoding="utf-8", newline="\n")
        else:
            update(args.dependency, args.version, args.root, dry_run=args.dry_run, pr_files=args.pr_files)
    except UpdateError as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
