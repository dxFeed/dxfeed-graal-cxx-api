# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

# The code shared by the UI samples: GLFW, Dear ImGui and the header-only scaffold (UiWindow.hpp, UiMailbox.hpp).
# Included by a sample as <common/UiWindow.hpp>; link the target dxfcxx_ui_common.

cmake_minimum_required(VERSION 3.21)

if (POLICY CMP0092)
    cmake_policy(SET CMP0092 NEW)
endif ()

if (POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif ()

project(DXFeedUiCommon LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# GLFW and ImGui are built here with the same C runtime as the samples that link them.
dxfcxx_ui_sample_runtime()

set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)

if (UNIX AND NOT APPLE)
    # The window system backends found by dxfcxx_check_ui_samples() (cmake/UiSamples.cmake): X11, Wayland or both.
    set(GLFW_BUILD_X11 ${DXFCXX_UI_SAMPLES_GLFW_X11} CACHE BOOL "" FORCE)
    set(GLFW_BUILD_WAYLAND ${DXFCXX_UI_SAMPLES_GLFW_WAYLAND} CACHE BOOL "" FORCE)
endif ()

set(DXFCXX_SAMPLE_GLFW_SOURCE_DIR "${CMAKE_SOURCE_DIR}/third_party/glfw-${GLFW_VERSION}")
if (EXISTS "${DXFCXX_SAMPLE_GLFW_SOURCE_DIR}/CMakeLists.txt")
    add_subdirectory("${DXFCXX_SAMPLE_GLFW_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/glfw")
else ()
    FetchContent_Declare(
            dxfcxx_sample_glfw
            URL https://github.com/glfw/glfw/archive/refs/tags/${GLFW_VERSION}.zip
            URL_HASH SHA256=${GLFW_SHA256}
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(dxfcxx_sample_glfw)
    set(DXFCXX_SAMPLE_GLFW_SOURCE_DIR "${dxfcxx_sample_glfw_SOURCE_DIR}")
endif ()

set(DXFCXX_SAMPLE_IMGUI_SOURCE_DIR "${CMAKE_SOURCE_DIR}/third_party/imgui-${IMGUI_VERSION}")
if (NOT EXISTS "${DXFCXX_SAMPLE_IMGUI_SOURCE_DIR}/imgui.cpp")
    FetchContent_Declare(
            dxfcxx_sample_imgui
            URL https://github.com/ocornut/imgui/archive/refs/tags/v${IMGUI_VERSION}.zip
            URL_HASH SHA256=${IMGUI_SHA256}
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(dxfcxx_sample_imgui)
    set(DXFCXX_SAMPLE_IMGUI_SOURCE_DIR "${dxfcxx_sample_imgui_SOURCE_DIR}")
endif ()

find_package(OpenGL REQUIRED)

add_library(dxfcxx_ui_imgui STATIC
        ${DXFCXX_SAMPLE_IMGUI_SOURCE_DIR}/imgui.cpp
        ${DXFCXX_SAMPLE_IMGUI_SOURCE_DIR}/imgui_draw.cpp
        ${DXFCXX_SAMPLE_IMGUI_SOURCE_DIR}/imgui_tables.cpp
        ${DXFCXX_SAMPLE_IMGUI_SOURCE_DIR}/imgui_widgets.cpp
        ${DXFCXX_SAMPLE_IMGUI_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
        ${DXFCXX_SAMPLE_IMGUI_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(dxfcxx_ui_imgui SYSTEM PUBLIC
        ${DXFCXX_SAMPLE_IMGUI_SOURCE_DIR}
        ${DXFCXX_SAMPLE_IMGUI_SOURCE_DIR}/backends)
target_link_libraries(dxfcxx_ui_imgui PUBLIC glfw OpenGL::GL)
# OpenGL is deprecated on macOS (since 10.14) but still works; the samples use it on purpose.
target_compile_definitions(dxfcxx_ui_imgui PUBLIC $<$<PLATFORM_ID:Darwin>:GL_SILENCE_DEPRECATION>)

if (COMMAND dxfcxx_system_includes)
    dxfcxx_system_includes(glfw)
endif ()

# ImPlot (MIT, like Dear ImGui) for the charts; built as its own library, without the warning flags of the samples.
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

# The scaffold of the samples: the headers of this directory (as <common/...>), GLFW and ImGui.
add_library(dxfcxx_ui_common INTERFACE)
target_include_directories(dxfcxx_ui_common INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(dxfcxx_ui_common INTERFACE dxfcxx_ui_imgui)
