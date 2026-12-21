cmake_minimum_required(VERSION 3.25)
project(Septone LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(SDL3 3.2 CONFIG REQUIRED)

add_library(window STATIC src/window.cpp)
target_link_libraries(window PUBLIC SDL3::SDL3)
target_include_directories(window PUBLIC src)

add_executable(septone src/main.cpp)
target_link_libraries(septone PRIVATE window)

include(CTest)
if(BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)
    add_executable(window_test tests/window_test.cpp)
    target_link_libraries(window_test PRIVATE window GTest::gtest_main)
    include(GoogleTest)
    gtest_discover_tests(window_test PROPERTIES ENVIRONMENT SDL_VIDEO_DRIVER=dummy TIMEOUT 10)

    add_test(NAME unavailable_driver
        COMMAND ${CMAKE_COMMAND} -DCLIENT=$<TARGET_FILE:septone>
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/unavailable_driver.cmake)
    set_tests_properties(unavailable_driver PROPERTIES ENVIRONMENT SDL_VIDEO_DRIVER=missing TIMEOUT 10)
endif()
