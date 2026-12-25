# Copyright (c) 2026 ttldtor.
# SPDX-License-Identifier: BSL-1.0

add_library(portals_sixel STATIC src/render/sixel.cpp)
add_library(portals::sixel ALIAS portals_sixel)
set_target_properties(portals_sixel PROPERTIES EXPORT_NAME sixel CXX_EXTENSIONS OFF)
target_link_libraries(portals_sixel PUBLIC portals::core)
portals_enable_warnings(portals_sixel)
install(TARGETS portals_sixel EXPORT PortalsTargets
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}/$<CONFIG>")

if(PORTALS_BUILD_TESTS)
  add_executable(portals_sixel_test tests/sixel.cpp)
  target_link_libraries(portals_sixel_test PRIVATE portals::sixel)
  target_include_directories(portals_sixel_test SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/doctest")
  portals_enable_warnings(portals_sixel_test)
  add_test(NAME portals.sixel COMMAND portals_sixel_test)
  set_tests_properties(portals.sixel PROPERTIES TIMEOUT 60)
endif()
