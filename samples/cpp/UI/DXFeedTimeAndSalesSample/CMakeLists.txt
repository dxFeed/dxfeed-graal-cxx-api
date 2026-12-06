# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

cmake_minimum_required(VERSION 3.21)

if (POLICY CMP0092)
    cmake_policy(SET CMP0092 NEW)
endif ()

if (POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif ()

project(DXFeedTimeAndSalesSample LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The same C runtime as GLFW and ImGui of ../common.
dxfcxx_ui_sample_runtime()

add_executable(${PROJECT_NAME} src/main.cpp src/TimeAndSalesStore.hpp src/UiMailbox.hpp)
target_link_libraries(${PROJECT_NAME} PRIVATE dxfcxx_ui_common fmt::fmt-header-only)

if (DXFCXX_DYNAMICALLY_LINK_SAMPLES)
    target_link_libraries(${PROJECT_NAME} PRIVATE dxfcxx)
else ()
    target_link_libraries(${PROJECT_NAME} PRIVATE dxfcxx::static)
endif ()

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

if (DXFCXX_BUILD_UNIT_TESTS)
    add_executable(DXFeedTimeAndSalesStoreTest tests/TimeAndSalesStoreTest.cpp)
    # The mailbox of the sample is built on the shared one (the headers of ../common).
    target_include_directories(DXFeedTimeAndSalesStoreTest PRIVATE
            src
            ${CMAKE_CURRENT_SOURCE_DIR}/..
            ${CMAKE_SOURCE_DIR}/third_party/doctest-${DOCTEST_VERSION})
    target_compile_options(DXFeedTimeAndSalesStoreTest PRIVATE ${DXFCXX_DOCTEST_COMPILE_OPTIONS})
    add_test(NAME DXFeedTimeAndSalesStoreTest COMMAND DXFeedTimeAndSalesStoreTest)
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
