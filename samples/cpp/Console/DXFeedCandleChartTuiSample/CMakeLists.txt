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

if (${CMAKE_SYSTEM_NAME} MATCHES "Darwin")
    set(CMAKE_MACOSX_RPATH ON)
    set(CMAKE_SKIP_BUILD_RPATH ON)
    set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)
    set(CMAKE_INSTALL_RPATH_USE_LINK_PATH OFF)
    set(CMAKE_BUILD_RPATH_USE_ORIGIN ON)
    set(CMAKE_INSTALL_RPATH "@loader_path/../${CMAKE_INSTALL_LIBDIR};@loader_path;@executable_path;@executable_path/../Frameworks")
elseif (UNIX)
    set(CMAKE_SKIP_BUILD_RPATH ON)
    set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)
    set(CMAKE_INSTALL_RPATH_USE_LINK_PATH OFF)
    set(CMAKE_BUILD_RPATH_USE_ORIGIN ON)
    set(CMAKE_INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}:$ORIGIN/../lib64:$ORIGIN/../lib:$ORIGIN")
endif ()

add_executable(${PROJECT_NAME} src/main.cpp ../tui/TuiSupport.hpp)

# The store and the mailbox of candles of the UI sample (they depend neither on a GUI nor on dxFeed) and the helpers of the
# terminal samples. <common/UiMailbox.hpp> of the UI samples is found through samples/cpp/UI.
target_include_directories(${PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/..
        ${CMAKE_CURRENT_SOURCE_DIR}/../../UI
        ${CMAKE_CURRENT_SOURCE_DIR}/../../UI/DXFeedCandleChartSample/src)

if (DXFCXX_DYNAMICALLY_LINK_SAMPLES)
    target_link_libraries(${PROJECT_NAME} PRIVATE dxfcxx portals::core)
else ()
    target_link_libraries(${PROJECT_NAME} PRIVATE dxfcxx::static portals::core)

    if (MSVC)
        if (DXFCXX_LINK_STATIC_RUNTIME)
            set_target_properties(${PROJECT_NAME} PROPERTIES
                    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
            )
        endif ()
    endif ()
endif ()

# Workaround for mingw + debug
target_link_libraries(${PROJECT_NAME} PRIVATE dxfcxx_mingw_debug_link_options_interface)

if (TARGET dxfcxx_warnings)
    target_link_libraries(${PROJECT_NAME} PRIVATE dxfcxx_warnings)
endif ()

if (DXFCXX_FEATURE_STACKTRACE)
    LinkStacktrace(${PROJECT_NAME})
endif ()

add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:dxfcxx::graal>
        ${CMAKE_CURRENT_SOURCE_DIR}/dxfeed.system.properties
        $<TARGET_FILE_DIR:${PROJECT_NAME}>)

if (DXFCXX_DYNAMICALLY_LINK_SAMPLES)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${DXFCXX_SHARED_LIBRARY_RUNTIME_FILE}
            $<TARGET_FILE_DIR:${PROJECT_NAME}>)
endif ()

if (DXFCXX_INSTALL AND DXFCXX_INSTALL_SAMPLES)
    install(TARGETS ${PROJECT_NAME} DESTINATION ${CMAKE_INSTALL_BINDIR})

    if (WIN32)
        install(FILES $<TARGET_FILE:dxfcxx::graal> DESTINATION ${CMAKE_INSTALL_BINDIR})

        if (DXFCXX_DYNAMICALLY_LINK_SAMPLES)
            install(FILES $<TARGET_FILE:dxfcxx> DESTINATION ${CMAKE_INSTALL_BINDIR})
        endif ()
    endif ()
endif ()
