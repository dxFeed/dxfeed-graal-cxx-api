#!/usr/bin/env bash
# Copyright (c) 2025 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

# Prepares the Markdown pages of the repository for Doxygen: the links to the samples and to the pages that are not in
# the documentation point to their sources on GitHub at the given reference (a tag or a commit).
#
# Usage: docs/prepare-markdown.sh <ref>, from the root of the repository. Changes the files in place.

set -euo pipefail

ref="${1:?usage: $0 <ref>}"
base="${GITHUB_SERVER_URL:-https://github.com}/${GITHUB_REPOSITORY:-dxFeed/dxfeed-graal-cxx-api}/blob/${ref}"

sed -i \
  -e "s#](samples/#](${base}/samples/#g" \
  -e "s#](HOW_TO_DEVELOP.md#](${base}/HOW_TO_DEVELOP.md#g" \
  -e "s#](SCRIPTS_AND_CI.md#](${base}/SCRIPTS_AND_CI.md#g" \
  README.md TROUBLESHOOTING.md
