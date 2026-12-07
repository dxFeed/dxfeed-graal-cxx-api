# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

cmake_minimum_required(VERSION 3.21)

if (POLICY CMP0092)
    cmake_policy(SET CMP0092 NEW)
endif ()

if (POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif ()

project(DXFeedPriceLevelBookSample LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The same C runtime as GLFW and ImGui of ../common.
dxfcxx_ui_sample_runtime()

dxfcxx_ui_add_sample(
        NAME ${PROJECT_NAME}
        SOURCES src/main.cpp src/BookMailbox.hpp
        LIBRARIES fmt::fmt-header-only
        TEST_NAME DXFeedPriceLevelBookMailboxTest
        TEST_SOURCES tests/BookMailboxTest.cpp)

# The book itself (PriceLevel, PriceLevelBook) is the one of the console PriceLevelBookSample.
target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../Model/PriceLevelBookSample/src)
