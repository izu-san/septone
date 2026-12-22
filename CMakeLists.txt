cmake_minimum_required(VERSION 3.25)
project(Septone LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(SDL3 3.2 CONFIG REQUIRED)

find_package(Lua 5.4 REQUIRED)
find_package(PNG REQUIRED)
find_package(Freetype REQUIRED)
find_package(Fontconfig REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SQLite REQUIRED IMPORTED_TARGET sqlite3>=3.24)
pkg_check_modules(SndFile REQUIRED IMPORTED_TARGET sndfile)
pkg_check_modules(Audio REQUIRED IMPORTED_TARGET libpipewire-0.3 xcb)
pkg_check_modules(Media REQUIRED IMPORTED_TARGET cairo-xcb libavformat libavcodec libavutil libswscale)
pkg_check_modules(HarfBuzz REQUIRED IMPORTED_TARGET harfbuzz)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/preview.lua)
file(READ src/preview.lua PREVIEW)
configure_file(src/preview.hpp.in preview.hpp @ONLY)
find_package(nlohmann_json 3.11 REQUIRED)
add_library(chart STATIC src/play.cpp src/scoring.cpp src/chart.cpp src/bmson.cpp src/audio.cpp)
target_link_libraries(chart PRIVATE PkgConfig::SndFile nlohmann_json::nlohmann_json)
target_include_directories(chart PUBLIC src)
set_source_files_properties(src/scoring.cpp src/chart.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

add_library(window STATIC src/controller.cpp src/settings.cpp src/settings_screen.cpp src/history.cpp src/flow.cpp src/session.cpp src/stage.cpp src/video.cpp src/window.cpp src/selection.cpp src/preview_renderer.cpp src/text.cpp)
target_include_directories(window PRIVATE ${LUA_INCLUDE_DIR} ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(window PRIVATE PkgConfig::SQLite chart PkgConfig::Audio PkgConfig::Media ${LUA_LIBRARIES} PNG::PNG Freetype::Freetype Fontconfig::Fontconfig PkgConfig::HarfBuzz)
target_link_libraries(window PUBLIC SDL3::SDL3)
target_include_directories(window PUBLIC src)

add_executable(septone src/main.cpp src/probe.cpp)
target_link_libraries(septone PRIVATE window chart PkgConfig::Audio)

include(CTest)
if(BUILD_TESTING)
    add_executable(audio_device EXCLUDE_FROM_ALL tests/audio_device.cpp src/probe.cpp)
    target_link_libraries(audio_device PRIVATE chart SDL3::SDL3 PkgConfig::Audio)
    find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
    add_test(NAME audio_preflight COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/audio_check.py $<TARGET_FILE:septone>)
    add_test(NAME tables COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/tables_test.py)
    find_package(GTest CONFIG REQUIRED)
    add_executable(stage_test tests/graphics_environment.cpp tests/prism_test.cpp tests/settings_test.cpp tests/history_test.cpp tests/stage_test.cpp)
    target_link_libraries(stage_test PRIVATE PkgConfig::SQLite window PkgConfig::Media Fontconfig::Fontconfig GTest::gtest_main)
    add_executable(window_test tests/window_test.cpp)
    target_link_libraries(window_test PRIVATE window GTest::gtest_main)
    include(GoogleTest)
    gtest_discover_tests(stage_test PROPERTIES ENVIRONMENT SDL_VIDEO_DRIVER=dummy TIMEOUT 60)
    add_executable(chart_test tests/reference_test.cpp tests/play_test.cpp tests/scoring_test.cpp tests/chart_test.cpp tests/bmson_test.cpp tests/audio_test.cpp)
    target_compile_definitions(chart_test PRIVATE
        REFERENCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/reference"
        BMSON_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/seven.bmson")
    target_link_libraries(chart_test PRIVATE chart PkgConfig::SndFile GTest::gtest_main)
    gtest_discover_tests(chart_test)
    add_test(NAME prepare_chart COMMAND ${CMAKE_COMMAND}
        -DCLIENT=$<TARGET_FILE:septone>
        -DFILE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/seven.bms
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/prepare_chart.cmake)
    set_tests_properties(prepare_chart PROPERTIES ENVIRONMENT SDL_VIDEO_DRIVER=missing)
    add_executable(selection_test tests/graphics_environment.cpp tests/selection_test.cpp)
    target_link_libraries(selection_test PRIVATE window PkgConfig::Media Fontconfig::Fontconfig GTest::gtest_main)
    gtest_discover_tests(selection_test PROPERTIES ENVIRONMENT SDL_VIDEO_DRIVER=dummy TIMEOUT 10)
    gtest_discover_tests(window_test PROPERTIES ENVIRONMENT SDL_VIDEO_DRIVER=dummy TIMEOUT 10)

    add_test(NAME unavailable_driver
        COMMAND ${CMAKE_COMMAND} -DCLIENT=$<TARGET_FILE:septone>
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/unavailable_driver.cmake)
    set_tests_properties(unavailable_driver PROPERTIES ENVIRONMENT SDL_VIDEO_DRIVER=missing TIMEOUT 10)
endif()
