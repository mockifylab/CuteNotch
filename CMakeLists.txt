# SPDX-License-Identifier: BSD-3-Clause

cmake_minimum_required(VERSION 3.22)

project(isle-notch
    VERSION 2.1.0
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
    src/core/program_paths.cpp
    src/core/media_watcher.cpp
    src/core/notification_store.cpp
    src/core/clipboard_store.cpp
    src/core/session_watcher.cpp
    src/core/update_checker.cpp
    src/island/companion_eyes.cpp
    src/island/companion_ink.cpp)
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

# The island's settings, as an application of its own: a window with a sidebar and
# grouped rows, which is what the card's gear and the desktop entry both lead to. It
# speaks to the running notch over the bus and to its file when none is up.
add_executable(isle-notch-settings
    src/settings/main.cpp
    src/settings/notch_settings.cpp
    src/settings/settings_colors.cpp
    src/settings/settings_view.cpp
    src/settings/settings_window.cpp
    src/island/island_glyphs.cpp)
target_link_libraries(isle-notch-settings PRIVATE isle-core Cutefish::Toolkit)
target_compile_options(isle-notch-settings PRIVATE -Wall -Wextra)

# The island drawn to a picture, for reviewing the ink without a session socket.
add_executable(isle-notch-capture
    tools/island_capture.cpp
    src/island/island_glyphs.cpp
    src/island/island_view.cpp)
target_link_libraries(isle-notch-capture PRIVATE isle-core Cutefish::Toolkit)
target_compile_options(isle-notch-capture PRIVATE -Wall -Wextra)

# The settings page drawn to a picture, in both appearances, for judging its ink the
# same way — a page nobody can see until a session hands a socket over is a page nobody
# can review.
add_executable(isle-notch-settings-capture
    tools/settings_capture.cpp
    src/island/island_glyphs.cpp
    src/settings/settings_colors.cpp
    src/settings/settings_view.cpp)
target_link_libraries(isle-notch-settings-capture PRIVATE isle-core Cutefish::Toolkit)
target_compile_options(isle-notch-settings-capture PRIVATE -Wall -Wextra)

enable_testing()
find_package(GTest REQUIRED)

add_executable(isle-core-tests
    tests/main.cpp
    tests/spring_test.cpp
    tests/island_shape_test.cpp
    tests/island_layout_test.cpp
    tests/island_view_test.cpp
    tests/companion_eyes_test.cpp
    tests/notch_config_test.cpp
    tests/notch_service_test.cpp
    tests/media_watcher_test.cpp
    tests/notification_store_test.cpp
    tests/clipboard_store_test.cpp
    tests/update_checker_test.cpp
    tests/settings_view_test.cpp
    src/island/island_glyphs.cpp
    src/island/island_view.cpp
    src/settings/settings_colors.cpp
    src/settings/settings_view.cpp)
# Its own main, which makes the one headless application the page tests need.
target_link_libraries(isle-core-tests PRIVATE isle-core Cutefish::Toolkit GTest::gtest)
# The service tests talk to a bus of their own, so they run inside one.
find_program(DBUS_RUN_SESSION_EXECUTABLE dbus-run-session REQUIRED)
add_test(NAME core-tests
    COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
            --config-file=${CMAKE_CURRENT_SOURCE_DIR}/tests/dbus-session.conf
            $<TARGET_FILE:isle-core-tests>)
