# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

cmake_minimum_required(VERSION 3.24)

if (POLICY CMP0092)
    cmake_policy(SET CMP0092 NEW)
endif ()

if (POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif ()

project(DXFeedCandleChartTuiSample LANGUAGES CXX)

# Portals needs C++23 (std::expected, std::format).
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

dxfcxx_ui_sample_runtime()

dxfcxx_ui_add_sample(
        NAME ${PROJECT_NAME}
        SOURCES src/main.cpp src/Indicators.hpp ../tui/TuiSupport.hpp
        LIBRARIES portals::core
        TERMINAL
        TEST_NAME DXFeedCandleChartTuiIndicatorsTest
        TEST_SOURCES tests/IndicatorsTest.cpp)

# The store and the mailbox of the UI sample (they depend neither on a GUI nor on dxFeed), the helpers of the terminal
# samples and the common headers of the UI samples (<common/UiText.hpp>).
target_include_directories(${PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/..
        ${CMAKE_CURRENT_SOURCE_DIR}/../../UI
        ${CMAKE_CURRENT_SOURCE_DIR}/../../UI/DXFeedCandleChartSample/src)
