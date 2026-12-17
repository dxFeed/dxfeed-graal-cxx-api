# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

"""Tests of scripts/update_dependency.py: python3 -m unittest discover -s scripts/tests

The network is replaced: the tests run offline. Most tests use small copies of the files with fixed versions, so they
do not depend on the current versions; RealFilesTest runs the update on the files of the repository.
"""

import contextlib
import hashlib
import io
import json
import pathlib
import re
import shutil
import sys
import tempfile
import unittest
import urllib.error
from unittest import mock

SCRIPTS = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(SCRIPTS))

import sbom  # noqa: E402
import update_dependency as ud  # noqa: E402
from update_dependency import UpdateError  # noqa: E402

SDK_ARCHIVES = ("amd64-linux", "aarch64-osx", "amd64-windows-oracle-g1")

CMAKE = """\
set(DXFEED_GRAAL_NATIVE_SDK_VERSION "3.20.0" CACHE STRING "")
set(DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION "3.20.0")
set(BOOST_VERSION "1.84.0")
set(DATE_VERSION "3.0.1")
set(GLFW_VERSION "3.4")
set(IMGUI_VERSION "1.92.9b")
set(IMPLOT_VERSION "1.1")
set(BOOST_SHA256 "{h}")
set(GLFW_SHA256 "{h}")
set(IMGUI_SHA256 "{h}")
set(IMPLOT_SHA256 "{h}")
set(DXFEED_GRAAL_NATIVE_SDK_SHA256_VERSION "3.20.0")
""".format(h="0" * 64) + "".join(f'set(DXFEED_GRAAL_NATIVE_SDK_SHA256_{a} "{"0" * 64}")\n' for a in SDK_ARCHIVES) + \
    "URL https://github.com/boostorg/boost/releases/download/boost-${BOOST_VERSION}/boost-${BOOST_VERSION}.tar.xz\n"
BOOST_URL = "https://github.com/boostorg/boost/releases/download/boost-${{BOOST_VERSION}}/boost-${{BOOST_VERSION}}{}\n"

DEPS_JSON = """\
{
  "date": "3.0.1",
  "glfw": "3.4",
  "graal-native-sdk": "3.20.0",
  "imgui": "1.92.9b",
  "implot": "1.1",
  "nanobench": "4.3.11"
}
"""

DEPENDENCIES_MD = """\
- [dxFeed Graal Native SDK](https://github.com/dxFeed/dxfeed-graal-native-sdk) v3.20.0
- \\[opt] [Boost](https://github.com/boostorg/boost) v1.84.0
- [GLFW](https://github.com/glfw/glfw) v3.4 (UI Samples)
- [Dear ImGui](https://github.com/ocornut/imgui) v1.92.9b (UI Samples)
- [ImPlot](https://github.com/epezent/implot) v1.1 (UI Samples: DXFeedCandleChartSample)
## Run-time
- [dxFeed Graal Native SDK](https://github.com/dxFeed/dxfeed-graal-native-sdk) v3.20.0
"""

LICENSES_MD = "17. ImPlot - https://github.com/epezent/implot/blob/v1.1/LICENSE  \n"
README_MD = "![Graal Native SDK](https://img.shields.io/badge/Graal%20Native%20SDK-v3.20.0-yellow)\n"


def sha(text):
    return hashlib.sha256(text.encode()).hexdigest()


class FakeNetwork:
    """GitHub with the given latest release tags, SHA256SUMS of the SDK and release assets ({name: digest})."""

    def __init__(self, latest=None, sums=None, assets=None):
        self.latest = latest or {}
        self.sums = sums
        self.assets = assets or {}
        self.urls = []

    def latest_release(self, repository):
        return self.latest.get(repository)

    def release_assets(self, repository, tag):
        self.urls.append(f"assets {repository} {tag}")
        return self.assets

    def download(self, url):
        self.urls.append(url)
        if url.endswith("/SHA256SUMS"):
            if self.sums is None:
                raise UpdateError(f"{url}: HTTP 404")
            return self.sums.encode()
        return f"archive {url}".encode()

    def network(self):
        return ud.Network(self.latest_release, self.release_assets, self.download)


def sdk_sums(version, archives=SDK_ARCHIVES):
    return "".join(f"{sha(a)}  graal-native-sdk-{version}-{a}.zip\n" for a in archives) + \
        f"{sha('cdx')}  graal-native-sdk-{version}-amd64-linux.cdx.json\n"


class Fixture(unittest.TestCase):
    def setUp(self):
        self.root = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root)
        for name, text in (("CMakeLists.txt", CMAKE), ("deps.json", DEPS_JSON), ("DEPENDENCIES.md", DEPENDENCIES_MD),
                           ("THIRD_PARTY_LICENSES.md", LICENSES_MD), ("README.md", README_MD)):
            (self.root / name).write_text(text, encoding="utf-8", newline="\n")

    def read(self, name):
        return (self.root / name).read_text(encoding="utf-8")

    def snapshot(self):
        return {name: self.read(name) for name in ud.FILES}

    def update(self, key, version, network, **kwargs):
        with contextlib.redirect_stdout(io.StringIO()) as out, contextlib.redirect_stderr(io.StringIO()):
            changed = ud.update(key, version, self.root, network.network(), **kwargs)
        return changed, out.getvalue()

    def cmake(self, variable):
        return ud.cmake_value(self.read("CMakeLists.txt"), variable)


class SdkTest(Fixture):
    def test_versions_and_every_hash(self):
        changed, _ = self.update("graal-native-sdk", "3.21.0", FakeNetwork(sums=sdk_sums("3.21.0")))
        self.assertTrue(changed)
        self.assertEqual(self.cmake("DXFEED_GRAAL_NATIVE_SDK_VERSION"), "3.21.0")
        self.assertEqual(self.cmake("DXFEED_GRAAL_NATIVE_SDK_SHA256_VERSION"), "3.21.0")
        self.assertEqual(self.cmake("DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION"), "3.20.0")
        for archive in SDK_ARCHIVES:
            self.assertEqual(self.cmake(f"DXFEED_GRAAL_NATIVE_SDK_SHA256_{archive}"), sha(archive))
        self.assertIn('set(DXFEED_GRAAL_NATIVE_SDK_VERSION "3.21.0" CACHE STRING "")', self.read("CMakeLists.txt"))
        self.assertEqual(json.loads(self.read("deps.json"))["graal-native-sdk"], "3.21.0")
        self.assertEqual(self.read("DEPENDENCIES.md").count("dxfeed-graal-native-sdk) v3.21.0"), 2)
        self.assertIn("Graal%20Native%20SDK-v3.21.0-yellow", self.read("README.md"))

    def test_an_archive_missing_from_sha256sums_changes_nothing(self):
        before = self.snapshot()
        with self.assertRaisesRegex(UpdateError, "graal-native-sdk-3.21.0-aarch64-osx.zip"):
            self.update("graal-native-sdk", "3.21.0",
                        FakeNetwork(sums=sdk_sums("3.21.0", ("amd64-linux", "amd64-windows-oracle-g1"))))
        self.assertEqual(self.snapshot(), before)

    def test_no_release_changes_nothing(self):
        before = self.snapshot()
        with self.assertRaisesRegex(UpdateError, "404"):
            self.update("graal-native-sdk", "3.21.0", FakeNetwork())
        self.assertEqual(self.snapshot(), before)

    def test_pull_request_asks_about_the_minimum_version(self):
        pr = self.root / "pr"
        self.update("graal-native-sdk", "3.21.0", FakeNetwork(sums=sdk_sums("3.21.0")), pr_files=pr)
        self.assertEqual((pr / "title.txt").read_text(encoding="utf-8"),
                         "[C++] Update dxFeed Graal Native SDK to 3.21.0\n")
        body = (pr / "body.md").read_text(encoding="utf-8")
        self.assertIn("DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION", body)
        self.assertIn("releases/tag/v3.21.0", body)
        self.assertIn("release-notes/", body)


class BoostTest(Fixture):
    def test_hash_from_the_digest_of_the_cmake_asset(self):
        network = FakeNetwork(assets={"boost-1.93.0-b2-nodocs.tar.xz": sha("b2"),
                                      "boost-1.93.0-cmake.tar.xz": sha("boost")})
        self.update("boost", "1.93.0", network)
        self.assertEqual(network.urls, ["assets boostorg/boost boost-1.93.0"])
        self.assertEqual(self.cmake("BOOST_VERSION"), "1.93.0")
        self.assertEqual(self.cmake("BOOST_SHA256"), sha("boost"))
        self.assertIn(BOOST_URL.format("-cmake.tar.xz"), self.read("CMakeLists.txt"))
        self.assertIn("[Boost](https://github.com/boostorg/boost) v1.93.0\n", self.read("DEPENDENCIES.md"))
        self.assertEqual(self.read("deps.json"), DEPS_JSON)

    def test_an_older_release_keeps_its_asset_and_is_downloaded_without_a_digest(self):
        network = FakeNetwork(assets={"boost-1.84.1.tar.xz": None})
        self.update("boost", "1.84.1", network)
        url = "https://github.com/boostorg/boost/releases/download/boost-1.84.1/boost-1.84.1.tar.xz"
        self.assertEqual(network.urls[-1], url)
        self.assertEqual(self.cmake("BOOST_SHA256"), hashlib.sha256(f"archive {url}".encode()).hexdigest())
        self.assertIn(BOOST_URL.format(".tar.xz"), self.read("CMakeLists.txt"))

    def test_no_asset_changes_nothing(self):
        before = self.snapshot()
        with self.assertRaisesRegex(UpdateError, "boost-1.93.0-cmake.tar.xz or boost-1.93.0.tar.xz"):
            self.update("boost", "1.93.0", FakeNetwork(assets={"boost-1.93.0.zip": sha("z")}))
        self.assertEqual(self.snapshot(), before)

    def test_pull_request_names_the_new_asset(self):
        pr = self.root / "pr"
        self.update("boost", "1.93.0", FakeNetwork(assets={"boost-1.93.0-cmake.tar.xz": sha("b")}), pr_files=pr)
        body = (pr / "body.md").read_text(encoding="utf-8")
        self.assertIn("(`CMakeLists.txt`, `DEPENDENCIES.md`)", body)
        self.assertIn("now downloads the release asset `boost-1.93.0-cmake.tar.xz`", body)
        self.update("boost", "1.94.0", FakeNetwork(assets={"boost-1.94.0-cmake.tar.xz": sha("c")}), pr_files=pr)
        self.assertNotIn("now downloads", (pr / "body.md").read_text(encoding="utf-8"))

    def test_a_major_version_is_marked(self):
        pr = self.root / "pr"
        self.update("boost", "2.0.0", FakeNetwork(assets={"boost-2.0.0-cmake.tar.xz": sha("b")}), pr_files=pr)
        self.assertEqual((pr / "title.txt").read_text(encoding="utf-8"),
                         "[C++] Update Boost to 2.0.0 (major version)\n")
        self.assertIn("A major version", (pr / "body.md").read_text(encoding="utf-8"))
        self.assertNotIn("MINIMUM_VERSION", (pr / "body.md").read_text(encoding="utf-8"))


class TagArchiveTest(Fixture):
    def archive_hash(self, url):
        return hashlib.sha256(f"archive {url}".encode()).hexdigest()

    def test_imgui_tag_with_v(self):
        network = FakeNetwork()
        self.update("imgui", "1.93.0", network)
        url = "https://github.com/ocornut/imgui/archive/refs/tags/v1.93.0.zip"
        self.assertEqual(network.urls, [url])
        self.assertEqual(self.cmake("IMGUI_VERSION"), "1.93.0")
        self.assertEqual(self.cmake("IMGUI_SHA256"), self.archive_hash(url))
        self.assertEqual(json.loads(self.read("deps.json"))["imgui"], "1.93.0")
        self.assertIn("[Dear ImGui](https://github.com/ocornut/imgui) v1.93.0 (UI Samples)",
                      self.read("DEPENDENCIES.md"))

    def test_glfw_tag_without_v(self):
        network = FakeNetwork()
        self.update("glfw", "3.5", network)
        self.assertEqual(network.urls, ["https://github.com/glfw/glfw/archive/refs/tags/3.5.zip"])
        self.assertIn("[GLFW](https://github.com/glfw/glfw) v3.5 (UI Samples)", self.read("DEPENDENCIES.md"))

    def test_implot_license_link(self):
        self.update("implot", "1.2", FakeNetwork())
        self.assertIn("implot/blob/v1.2/LICENSE", self.read("THIRD_PARTY_LICENSES.md"))
        self.assertIn("[ImPlot](https://github.com/epezent/implot) v1.2 (UI Samples", self.read("DEPENDENCIES.md"))
        self.assertEqual(json.loads(self.read("deps.json"))["implot"], "1.2")


class VersionTest(Fixture):
    def test_order(self):
        self.assertLess(ud.version_key("1.92.9"), ud.version_key("1.92.9b"))
        self.assertLess(ud.version_key("1.92.9b"), ud.version_key("1.93.0"))
        self.assertLess(ud.version_key("1.84.0"), ud.version_key("1.93.0"))
        self.assertLess(ud.version_key("3.4"), ud.version_key("3.10"))
        self.assertEqual(ud.version_key("1.93"), ud.version_key("1.93.0"))
        self.assertTrue(ud.is_major("1.84.0", "2.0.0"))
        self.assertFalse(ud.is_major("0.12", "0.13"))

    def test_tags(self):
        self.assertEqual(ud.version_of_tag("boost-1.93.0", "boost-{v}"), "1.93.0")
        self.assertEqual(ud.version_of_tag("v1.92.9b", "v{v}"), "1.92.9b")
        self.assertEqual(ud.version_of_tag("0.13.0", "{v}.0"), "0.13")
        self.assertIsNone(ud.version_of_tag("1.93.0", "v{v}"))
        self.assertIsNone(ud.version_of_tag("v2.0-rc1", "v{v}"))

    def test_the_same_version_again_changes_nothing(self):
        pr = self.root / "pr"
        network = FakeNetwork()
        url = "https://github.com/ocornut/imgui/archive/refs/tags/v1.92.9b.zip"
        cmake = self.read("CMakeLists.txt").replace(f'IMGUI_SHA256 "{"0" * 64}"', f'IMGUI_SHA256 "{self.hash(url)}"')
        (self.root / "CMakeLists.txt").write_text(cmake, encoding="utf-8", newline="\n")
        before = self.snapshot()
        changed, out = self.update("imgui", "1.92.9b", network, pr_files=pr)
        self.assertFalse(changed)
        self.assertIn("up to date", out)
        self.assertEqual(self.snapshot(), before)
        self.assertFalse(pr.exists())

    def hash(self, url):
        return hashlib.sha256(f"archive {url}".encode()).hexdigest()

    def test_an_older_version_is_an_error(self):
        before = self.snapshot()
        with self.assertRaisesRegex(UpdateError, "older than the current 1.92.9b"):
            self.update("imgui", "1.92.9", FakeNetwork())
        self.assertEqual(self.snapshot(), before)

    def test_dry_run_prints_the_diff_and_writes_nothing(self):
        before = self.snapshot()
        changed, out = self.update("glfw", "3.5", FakeNetwork(), dry_run=True)
        self.assertTrue(changed)
        self.assertEqual(self.snapshot(), before)
        self.assertIn('+set(GLFW_VERSION "3.5")', out)
        self.assertIn("+  \"glfw\": \"3.5\",", out)

    def test_crlf_files_keep_their_line_endings(self):
        for name in ud.FILES:
            path = self.root / name
            path.write_bytes(path.read_bytes().replace(b"\n", b"\r\n"))
        self.update("glfw", "3.5", FakeNetwork())
        for name in ("CMakeLists.txt", "deps.json", "DEPENDENCIES.md"):
            data = (self.root / name).read_bytes()
            self.assertEqual(data.count(b"\n"), data.count(b"\r\n"), name)


class PendingTest(Fixture):
    LATEST = {"dxFeed/dxfeed-graal-native-sdk": "v3.20.0", "boostorg/boost": "boost-1.93.0", "glfw/glfw": "3.4",
              "ocornut/imgui": "v1.92.9b", "epezent/implot": "v1.1", "HowardHinnant/date": "v3.0.6",
              "martinus/nanobench": "v4.3.11"}

    def setUp(self):
        super().setUp()
        # The other reported dependencies at version 1, which is their latest release.
        others = [d for d in ud.REPORTED if d.variable and d.variable != "DATE_VERSION"]
        with open(self.root / "CMakeLists.txt", "a", encoding="utf-8", newline="\n") as cmake:
            cmake.writelines(f'set({d.variable} "1")\n' for d in others)
        self.latest = dict(self.LATEST, **{d.repository: d.tag.format(v="1") for d in others})

    def pending(self, latest):
        return ud.pending(self.root, FakeNetwork(latest=latest).network())

    def test_updates_and_report(self):
        result = self.pending(self.latest)
        self.assertEqual(result["updates"], [{"dependency": "boost", "version": "1.93.0"}])
        self.assertEqual(result["report"], [{"name": "date", "current": "3.0.1", "latest": "3.0.6", "tag": "v3.0.6",
                                             "repository": "HowardHinnant/date"}])

    def test_unknown_latest_release(self):
        latest = dict(self.latest, **{"glfw/glfw": "latest", "HowardHinnant/date": "v3.0.1"})
        del latest["epezent/implot"]
        result = self.pending(latest)
        self.assertEqual(result["updates"], [{"dependency": "boost", "version": "1.93.0"}])
        self.assertEqual([(r["name"], r["latest"]) for r in result["report"]], [("GLFW", None), ("ImPlot", None)])

    def test_report_markdown(self):
        text = ud.report_markdown([{"name": "date", "current": "3.0.1", "latest": "3.0.6", "tag": "v3.0.6",
                                    "repository": "HowardHinnant/date"},
                                   {"name": "ImPlot", "current": "1.1", "latest": None, "tag": None,
                                    "repository": "epezent/implot"}])
        self.assertIn("| [date](https://github.com/HowardHinnant/date) | 3.0.1 | "
                      "[3.0.6](https://github.com/HowardHinnant/date/releases/tag/v3.0.6) |", text)
        self.assertIn("| [ImPlot](https://github.com/epezent/implot) | 1.1 | unknown", text)


class MainTest(Fixture):
    def run_main(self, *args):
        with contextlib.redirect_stdout(io.StringIO()) as out, contextlib.redirect_stderr(io.StringIO()) as err:
            try:
                code = ud.main([*args, "--root", str(self.root)])
            except SystemExit as e:
                code = e.code
        return code, out.getvalue(), err.getvalue()

    def test_usage_errors(self):
        self.assertEqual(self.run_main()[0], 2)
        self.assertEqual(self.run_main("boost")[0], 2)
        self.assertEqual(self.run_main("--pending", "boost", "1.93.0")[0], 2)
        self.assertEqual(self.run_main("boost", "1.93.0", "--report", "r.md")[0], 2)
        self.assertEqual(self.run_main("fmt", "12.2.0")[0], 2)

    def test_update_error_is_printed(self):
        code, _, err = self.run_main("imgui", "1.0")
        self.assertEqual(code, 1)
        self.assertIn("error: Dear ImGui 1.0 is older than the current 1.92.9b", err)


class NetworkTest(unittest.TestCase):
    """The real calls with urlopen replaced: retries, a missing release, the digests."""

    def setUp(self):
        self.responses = []
        self.urls = []
        patches = [mock.patch("urllib.request.urlopen", self.urlopen), mock.patch("time.sleep"),
                   mock.patch("sys.stderr", io.StringIO())]
        for patch in patches:
            patch.start()
            self.addCleanup(patch.stop)

    def urlopen(self, request, timeout):
        self.urls.append(request.full_url)
        response = self.responses.pop(0)
        if isinstance(response, Exception):
            raise response
        return io.BytesIO(json.dumps(response).encode())

    @staticmethod
    def http_error(code):
        return urllib.error.HTTPError("https://api.github.com/x", code, "error", {}, None)

    def test_server_error_and_timeout_are_retried(self):
        self.responses = [self.http_error(503), TimeoutError("timed out"), {"tag_name": "v1.2"}]
        self.assertEqual(ud.latest_release("o/r"), "v1.2")
        self.assertEqual(len(self.urls), 3)

    def test_retries_give_up(self):
        self.responses = [self.http_error(502)] * ud.RETRIES
        with self.assertRaisesRegex(UpdateError, "the latest release of o/r: HTTP 502"):
            ud.latest_release("o/r")

    def test_missing_release_is_not_retried(self):
        self.responses = [self.http_error(404)]
        self.assertIsNone(ud.latest_release("o/r"))
        self.responses = [self.http_error(404)]
        with self.assertRaisesRegex(UpdateError, "is the version released"):
            ud.release_assets("o/r", "v9")
        self.assertEqual(len(self.urls), 2)

    def test_asset_digests(self):
        self.responses = [{"assets": [{"name": "a.zip", "digest": "sha256:" + "a" * 64},
                                      {"name": "b.zip", "digest": None}]}]
        self.assertEqual(ud.release_assets("o/r", "v1"), {"a.zip": "a" * 64, "b.zip": None})


class RealFilesTest(unittest.TestCase):
    """The update and --pending on the files of the repository: their formats, whatever the current versions are."""

    def setUp(self):
        self.root = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root)
        for name in ud.FILES:
            shutil.copyfile(ud.ROOT / name, self.root / name)

    def test_every_dependency_updates_consistently(self):
        cmake = sbom.cmake_variables((self.root / "CMakeLists.txt").read_text(encoding="utf-8"))
        sdk_archives = [m["archive"] for m in ud.SDK_HASH_LINE.finditer((ud.ROOT / "CMakeLists.txt")
                                                                         .read_text(encoding="utf-8"))]
        self.assertGreaterEqual(len(sdk_archives), 20)
        for dependency in ud.AUTOMATIC.values():
            with self.subTest(dependency.key):
                current = cmake[dependency.variable]
                new = f"{ud.version_key(current)[0][0] + 1}.0"
                network = FakeNetwork(sums=sdk_sums(new, sdk_archives), assets={f"boost-{new}-cmake.tar.xz": None})
                with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                    self.assertTrue(ud.update(dependency.key, new, self.root, network.network()))
                text = (self.root / "CMakeLists.txt").read_text(encoding="utf-8")
                self.assertEqual(ud.cmake_value(text, dependency.variable), new)
                if dependency.deps_json:
                    deps = json.loads((self.root / "deps.json").read_text(encoding="utf-8"))
                    self.assertEqual(deps[dependency.deps_json], new)
                self.assertRegex((self.root / "DEPENDENCIES.md").read_text(encoding="utf-8"),
                                 rf"\[{re.escape(dependency.name)}\]\([^)]*\) v{re.escape(new)}\b")
        text = (self.root / "CMakeLists.txt").read_text(encoding="utf-8")
        for archive in sdk_archives:
            self.assertEqual(ud.cmake_value(text, f"DXFEED_GRAAL_NATIVE_SDK_SHA256_{archive}"), sha(archive))
        self.assertEqual(ud.cmake_value(text, "DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION"),
                         cmake["DXFEED_GRAAL_NATIVE_SDK_MINIMUM_VERSION"])
        self.assertIn("/boost-${BOOST_VERSION}-cmake.tar.xz", text)

    def test_pending_with_the_current_releases_is_empty(self):
        """Every tag template reads the tag of the current version back."""
        files = ud.read_files(self.root)
        deps = json.loads(files["deps.json"])
        latest = {}
        for dependency in (*ud.AUTOMATIC.values(), *ud.REPORTED):
            current = (ud.cmake_value(files["CMakeLists.txt"], dependency.variable) if dependency.variable
                       else deps[dependency.deps_json])
            latest[dependency.repository] = dependency.tag.format(v=current)
        self.assertEqual(ud.pending(self.root, FakeNetwork(latest=latest).network()), {"updates": [], "report": []})


if __name__ == "__main__":
    unittest.main()
