# Fuzz targets

libFuzzer targets for the parts of the library that are written in C++: parsers, string and time utilities, packed
event fields. Each target checks that the code does not crash, has no memory errors or undefined behavior (with ASan and
UBSan) and, where Java defines it, that parsing the result of `toString()` gives the same value. One more target,
`fuzz_c_api_scenario`, runs the C API with the Graal isolate (see below).

Some targets still start the isolate: `fuzz_order_fields` and `fuzz_string_utils` format time stamps through Java
(`TimeFormat`). A fuzzing process exits without tearing the isolate down, and LeakSanitizer reports the memory of the
isolate runtime at every exit (about 10 KB in 4 allocations of `libDxFeedGraalNativeSdk`; see "LeakSanitizer" in the
README of the Graal Native SDK). The targets run with the suppression file of the tests,
`LSAN_OPTIONS=suppressions=tests/sanitizers/lsan.supp`, as `run-fuzzers.sh` does. The file also hides a leak whose stack
has a frame of the SDK library: memory of a listener or a callback, a handle that is never released.

| Target | What it fuzzes |
|---|---|
| `fuzz_candle_symbol` | `CandleSymbol::valueOf`, all getters, `valueOf(toString())` is the same symbol |
| `fuzz_candle_attrs` | `CandlePeriod`, `CandlePriceLevel`, `CandleType`, `CandlePrice`, `CandleAlignment` parsers and their round trips |
| `fuzz_market_event_symbols` | `MarketEventSymbols` (exchange code, base symbol, attributes); input: `[exchange][symbol]\0[key]\0[value]\0[new base]` |
| `fuzz_string_utils` | string, UTF-8/UTF-16 and time formatting utilities |
| `fuzz_cmd_args` | `CmdArgsUtils::parseProperties`, `CmdArgsUtils::parseEventSources` |
| `fuzz_metrics_request` | the request head parser of the `/metrics` server of `Tools NetTest` |
| `fuzz_order_source` | `OrderSource::valueOf(name)`, `OrderSource::valueOf(id)` and the name-id codec |
| `fuzz_order_fields` | packed fields of `Order` (index and source, time and sequence, exchange code) and `day_util` |
| `fuzz_c_api_scenario` | sequences of `dxfc_*` calls, see [The scenario fuzzer of the C API](#the-scenario-fuzzer-of-the-c-api) |

`corpus/<target>/` holds the seed inputs.

## The scenario fuzzer of the C API

`fuzz_c_api_scenario` checks the rules of the C API ([C API Design](../C_API.md)) on random sequences of up to 64
calls: every function, with random and `NULL` arguments (strings of any bytes up to 16 KB, values of the enumerations
out of their range), on live handles, freed handles, handles of another type and made-up ones. It links the shared
`dxfc`, as the users of the C API do. The endpoints are mostly `LOCAL_HUB` and never connect outside the machine: the
addresses are local or rejected, the fuzzed property keys skip the addresses.

After every call the target checks:

- the last error of the thread: empty after a success, the code of the call with a message after a failure;
- `DXFC_EC_INVALID_ARGUMENT` for a `NULL` argument and for a handle that is not live;
- the answers of a closed endpoint and of a closed subscription, by the tables of states;
- the caller buffers: a value that does not fit leaves the buffer unchanged, a value that fits ends with its NUL;
- arrays of random events and symbols (a wrong `struct_size` or type, `NULL` and long strings, invalid UTF-8): an
  invalid element fails the call;
- the last event keeps the header of the caller, writes nothing past the structure of the library, and stays as it was
  without a subscription;
- no listener is called after `dxfc_dxendpoint_free()` or `dxfc_dxfeedsubscription_free()` returns: its `user_data` is
  deleted then, so ASan reports a late call; an event listener gets complete Quotes, one of the listeners adds another
  from the callback; the error handler gets a complete `dxfc_error_info_t`.

A broken rule aborts the target with a message. An input creates endpoints, so the target runs a few hundred inputs a
second. A failing input is reproduced with the options of `run-fuzzers.sh`:

```sh
LSAN_OPTIONS=suppressions=tests/sanitizers/lsan.supp build-fuzz/fuzz/fuzz_c_api_scenario -rss_limit_mb=3072 -timeout=30 crash-<hash>
```

The default endpoints (`dxfc_dxendpoint_get_instance2()`) live as long as the process, so an input that fails only
after the earlier inputs of a fork child closed one may pass alone.

## Build

LLVM Clang only (libFuzzer is not shipped with GCC, MSVC or AppleClang):

```sh
cmake -S . -B build-fuzz -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DDXFCXX_BUILD_FUZZERS=ON -DDXFCXX_ENABLE_ASAN=ON -DDXFCXX_ENABLE_UBSAN=ON \
  -DDXFCXX_BUILD_UNIT_TESTS=OFF -DDXFCXX_BUILD_SAMPLES=OFF -DDXFCXX_BUILD_TOOLS=OFF -DDXFCXX_BUILD_DOC=OFF
cmake --build build-fuzz
```

`DXFCXX_BUILD_FUZZERS` instruments the static library for coverage (`-fsanitize=fuzzer-no-link`) and builds the
targets in `build-fuzz/fuzz/`.

## Run

```sh
mkdir -p corpus-work/fuzz_candle_symbol
export LSAN_OPTIONS=suppressions=tests/sanitizers/lsan.supp
build-fuzz/fuzz/fuzz_candle_symbol corpus-work/fuzz_candle_symbol fuzz/corpus/candle_symbol -max_total_time=60 -max_len=256
```

The first directory is the working corpus (new inputs are added there), the others are read. A failing input is saved
as `crash-<hash>` in the current directory; run the target with that file as the only argument to reproduce it.
`fuzz/run-fuzzers.sh` runs every target of a build directory as the nightly job does.
