# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

# libFuzzer targets for the pure C++ parts of the library (no Graal isolate calls on the fuzzed paths) and the scenario
# fuzzer of the C API (with the isolate).
# Built with -DDXFCXX_BUILD_FUZZERS=ON (Clang only), together with -DDXFCXX_ENABLE_ASAN=ON -DDXFCXX_ENABLE_UBSAN=ON so
# that memory errors and undefined behavior are found; the library is instrumented for coverage by the root
# CMakeLists.txt. See README.md for running the targets.

if (NOT DXFCXX_ASAN_ACTIVE OR NOT DXFCXX_UBSAN_ACTIVE)
    message(WARNING "DXFCXX_BUILD_FUZZERS: enable DXFCXX_ENABLE_ASAN and DXFCXX_ENABLE_UBSAN, otherwise the fuzzers "
            "find only crashes and failed checks, not memory errors and undefined behavior")
endif ()

set(DXFCXX_FUZZ_TARGETS
        candle_attrs
        candle_symbol
        cmd_args
        market_event_symbols
        metrics_request
        order_fields
        order_source
        string_utils
)

foreach (DXFCXX_FUZZ_TARGET ${DXFCXX_FUZZ_TARGETS})
    set(DXFCXX_FUZZ_EXECUTABLE fuzz_${DXFCXX_FUZZ_TARGET})

    add_executable(${DXFCXX_FUZZ_EXECUTABLE} ${DXFCXX_FUZZ_EXECUTABLE}.cpp)
    list(APPEND DXFCXX_FUZZ_EXECUTABLES ${DXFCXX_FUZZ_EXECUTABLE})
    target_link_libraries(${DXFCXX_FUZZ_EXECUTABLE} PRIVATE dxfcxx::static bits::bits dxfcxx_warnings)
    target_compile_options(${DXFCXX_FUZZ_EXECUTABLE} PRIVATE -fsanitize=fuzzer)
    target_link_options(${DXFCXX_FUZZ_EXECUTABLE} PRIVATE -fsanitize=fuzzer)
    set_target_properties(${DXFCXX_FUZZ_EXECUTABLE} PROPERTIES CXX_STANDARD 20 CXX_EXTENSIONS OFF)
endforeach ()

# The parser of the requests of the /metrics server of Tools NetTest: its source is compiled into the target, the tool
# is not a library.
target_sources(fuzz_metrics_request PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../tools/Tools/src/NetTest/MetricsRequest.cpp)

# The scenario fuzzer of the C API calls the Graal isolate and links the shared dxfc, as the users of the C API do; its
# C layer and the core inside it are instrumented with the static library. The run options are in run-fuzzers.sh.
add_executable(fuzz_c_api_scenario fuzz_c_api_scenario.cpp)
list(APPEND DXFCXX_FUZZ_EXECUTABLES fuzz_c_api_scenario)
target_link_libraries(fuzz_c_api_scenario PRIVATE dxfc dxfcxx_sanitizers dxfcxx_warnings)
target_compile_options(fuzz_c_api_scenario PRIVATE -fsanitize=fuzzer)
target_link_options(fuzz_c_api_scenario PRIVATE -fsanitize=fuzzer)
set_target_properties(fuzz_c_api_scenario PROPERTIES CXX_STANDARD 20 CXX_EXTENSIONS OFF)

dxfcxx_copy_runtime(dxfcxx_fuzz_runtime FILES $<TARGET_FILE:dxfcxx::graal> ${DXFC_SHARED_LIBRARY_RUNTIME_FILE}
        TARGETS ${DXFCXX_FUZZ_EXECUTABLES})
