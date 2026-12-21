# SPDX-License-Identifier: BSD-3-Clause

cmake_minimum_required(VERSION 3.22)

project(isle-notch
    VERSION 0.1.0
    DESCRIPTION "A Dynamic Island for Cutefish, after the Isle Notch design"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_INCLUDE_CURRENT_DIR OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

find_package(CutefishToolkit 1.0 REQUIRED)

add_library(isle-core STATIC
    src/core/spring.cpp
    src/core/island_shape.cpp
    src/core/island_layout.cpp
    src/core/notch_config.cpp
    src/core/notch_service.cpp
    src/core/media_watcher.cpp
    src/core/update_checker.cpp)
target_include_directories(isle-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(isle-core PUBLIC Cutefish::Toolkit)
# The island says its own version on the settings page and compares it against
# what is published, so the project's version is the one it was built with.
target_compile_definitions(isle-core PUBLIC ISLE_NOTCH_VERSION="${PROJECT_VERSION}")
target_compile_options(isle-core PRIVATE -Wall -Wextra)

add_executable(isle-notch
    src/main.cpp
    src/island/island_glyphs.cpp
    src/island/island_view.cpp
    src/island/island_window.cpp)
target_link_libraries(isle-notch PRIVATE isle-core Cutefish::Toolkit)
target_compile_options(isle-notch PRIVATE -Wall -Wextra)

# The island drawn to a picture, for reviewing the ink without a session socket.
add_executable(isle-notch-capture
    tools/island_capture.cpp
    src/island/island_glyphs.cpp
    src/island/island_view.cpp)
target_link_libraries(isle-notch-capture PRIVATE isle-core Cutefish::Toolkit)
target_compile_options(isle-notch-capture PRIVATE -Wall -Wextra)

enable_testing()
find_package(GTest REQUIRED)

add_executable(isle-core-tests
    tests/spring_test.cpp
    tests/island_shape_test.cpp
    tests/island_layout_test.cpp
    tests/notch_config_test.cpp
    tests/notch_service_test.cpp
    tests/media_watcher_test.cpp
    tests/update_checker_test.cpp)
target_link_libraries(isle-core-tests PRIVATE isle-core Cutefish::Toolkit GTest::gtest_main)
# The service tests talk to a bus of their own, so they run inside one.
find_program(DBUS_RUN_SESSION_EXECUTABLE dbus-run-session REQUIRED)
add_test(NAME core-tests
    COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
            --config-file=${CMAKE_CURRENT_SOURCE_DIR}/tests/dbus-session.conf
            $<TARGET_FILE:isle-core-tests>)
