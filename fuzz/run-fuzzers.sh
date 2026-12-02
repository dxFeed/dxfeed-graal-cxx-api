#!/usr/bin/env bash
# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

# Runs every fuzz target of a build directory for the given time, in report mode: a failing input does not stop the
# run and does not fail the script (the targets still find known defects that are not fixed yet); the script fails only
# when a target cannot be run or fails on its seed inputs. Writes a Markdown summary to stdout.
#
# Usage: run-fuzzers.sh <directory with fuzz_* executables> <seconds per target> <working corpus dir> <artifacts dir>
#   The working corpus keeps the inputs found by earlier runs (<working corpus dir>/<target>); the seed inputs of
#   fuzz/corpus/<name> are read too. Failing inputs and logs go to <artifacts dir>/<target>/ and <artifacts dir>/<target>.log.
set -u

BIN_DIR=$1
SECONDS_PER_TARGET=$2
CORPUS_DIR=$3
ARTIFACTS_DIR=$4
SEED_DIR=$(cd "$(dirname "$0")" && pwd)/corpus

# Some targets start the Graal isolate, and a fuzzing process exits without tearing it down: LeakSanitizer would report
# the memory of the isolate runtime at every exit. The suppression file of the tests hides it; it also hides a leak
# whose stack has a frame of the SDK library (a listener, a callback, a handle that is never released). It is added to
# the options of the caller, not replaced by them.
LSAN_SUPPRESSIONS=$(cd "$(dirname "$0")/.." && pwd)/tests/sanitizers/lsan.supp

export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=1}
export LSAN_OPTIONS=${LSAN_OPTIONS:+$LSAN_OPTIONS:}suppressions=$LSAN_SUPPRESSIONS
export UBSAN_OPTIONS=${UBSAN_OPTIONS:-print_stacktrace=1:halt_on_error=1}

status=0

echo "### Fuzzing: ${SECONDS_PER_TARGET} s per target"
echo
echo "| Target | Failing inputs | Leaks, timeouts, OOMs | Corpus |"
echo "|---|---:|---:|---:|"

for target in "$BIN_DIR"/fuzz_*; do
    [ -x "$target" ] || continue

    name=$(basename "$target")
    log=$ARTIFACTS_DIR/$name.log

    mkdir -p "$CORPUS_DIR/$name" "$ARTIFACTS_DIR/$name"

    limits=(-max_len=256 -timeout=10 -rss_limit_mb=2048)

    # An input of the scenario fuzzer of the C API creates endpoints, which takes longer and more memory.
    if [ "$name" = fuzz_c_api_scenario ]; then
        limits=(-max_len=1024 -timeout=30 -rss_limit_mb=3072)
    fi

    # The seed inputs run once without fork first: a target that fails on them, or at its start, would only count
    # failures in the fork mode below. Leaks are left to the fork mode, which counts them and goes on.
    if ! ASAN_OPTIONS=$ASAN_OPTIONS:detect_leaks=0 timeout 600 "$target" "$SEED_DIR/${name#fuzz_}" -runs=0 \
        "${limits[@]}" -artifact_prefix="$ARTIFACTS_DIR/$name/" > "$ARTIFACTS_DIR/$name.seeds.log" 2>&1; then
        echo "| \`$name\` | **fails on the seed inputs** (see \`$name.seeds.log\`) | | |"
        status=1
        continue
    fi

    # -fork runs the inputs in child processes, so that a failing input is saved and fuzzing goes on
    # (-ignore_crashes); the time limit of the parent covers the whole run.
    timeout $((SECONDS_PER_TARGET + 300)) "$target" "$CORPUS_DIR/$name" \
        "$SEED_DIR/${name#fuzz_}" -max_total_time="$SECONDS_PER_TARGET" "${limits[@]}" \
        -fork=2 -ignore_crashes=1 -ignore_ooms=1 -ignore_timeouts=1 \
        -artifact_prefix="$ARTIFACTS_DIR/$name/" > "$log" 2>&1

    failing=$(find "$ARTIFACTS_DIR/$name" -maxdepth 1 -name 'crash-*' | wc -l)
    others=$(find "$ARTIFACTS_DIR/$name" -maxdepth 1 \( -name 'leak-*' -o -name 'timeout-*' -o -name 'oom-*' \) | wc -l)
    corpus=$(find "$CORPUS_DIR/$name" -maxdepth 1 -type f | wc -l)

    # The fork mode prints this line when it has started to fuzz; without it the target did not run.
    if grep -q 'starting to fuzz' "$log"; then
        echo "| \`$name\` | $failing | $others | $corpus |"
    else
        echo "| \`$name\` | **did not run** (see \`$name.log\`) | | |"
        status=1
    fi
done

exit $status
