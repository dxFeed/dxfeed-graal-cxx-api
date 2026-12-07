# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

cmake_minimum_required(VERSION 3.21)

if (POLICY CMP0092)
    cmake_policy(SET CMP0092 NEW)
endif ()

if (POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif ()

project(DXFeedCandleChartSample LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The same C runtime as GLFW and ImGui of ../common.
dxfcxx_ui_sample_runtime()

# ImPlot (MIT, like Dear ImGui) for the charts: only this sample needs it, so it is fetched here and not in ../common.
# Built as its own library, without the warning flags of the samples.
set(DXFCXX_SAMPLE_IMPLOT_SOURCE_DIR "${CMAKE_SOURCE_DIR}/third_party/implot-${IMPLOT_VERSION}")
if (NOT EXISTS "${DXFCXX_SAMPLE_IMPLOT_SOURCE_DIR}/implot.cpp")
    FetchContent_Declare(
            dxfcxx_sample_implot
            URL https://github.com/epezent/implot/archive/refs/tags/v${IMPLOT_VERSION}.zip
            URL_HASH SHA256=${IMPLOT_SHA256}
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(dxfcxx_sample_implot)
    set(DXFCXX_SAMPLE_IMPLOT_SOURCE_DIR "${dxfcxx_sample_implot_SOURCE_DIR}")
endif ()

add_library(dxfcxx_ui_implot STATIC
        ${DXFCXX_SAMPLE_IMPLOT_SOURCE_DIR}/implot.cpp
        ${DXFCXX_SAMPLE_IMPLOT_SOURCE_DIR}/implot_items.cpp)
target_include_directories(dxfcxx_ui_implot SYSTEM PUBLIC ${DXFCXX_SAMPLE_IMPLOT_SOURCE_DIR})
target_link_libraries(dxfcxx_ui_implot PUBLIC dxfcxx_ui_imgui)

dxfcxx_ui_add_sample(
        NAME ${PROJECT_NAME}
        SOURCES src/main.cpp src/CandleStore.hpp
        LIBRARIES dxfcxx_ui_implot
        TEST_NAME DXFeedCandleChartStoreTest
        TEST_SOURCES tests/CandleStoreTest.cpp)
