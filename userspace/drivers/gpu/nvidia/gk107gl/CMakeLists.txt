cmake_minimum_required(VERSION 3.25)

project(gk107gl VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(gk107gl STATIC
    src/Gk107glTypes.cpp
    src/Gk107glMm.cpp
)

target_include_directories(gk107gl
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/userspace/lib>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(gk107gl PUBLIC cxx_std_23)
target_compile_options(gk107gl PRIVATE
    -ffreestanding
    -fno-exceptions
    -fno-rtti
    -Wall -Wextra -Wpedantic -Werror -Werror=switch
)

option(VICTORIOS_DRIVERS_BUILD_TESTS "Build userspace driver GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_DRIVERS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(gk107gl_tests
        tests/Gk107glTest.cpp
    )
    target_link_libraries(gk107gl_tests PRIVATE gk107gl GTest::gtest_main)
    target_compile_options(gk107gl_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    add_test(NAME gk107gl_tests COMMAND gk107gl_tests)
    set_tests_properties(gk107gl_tests PROPERTIES LABELS "unit")
endif()
