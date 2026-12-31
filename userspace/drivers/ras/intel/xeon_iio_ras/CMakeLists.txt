cmake_minimum_required(VERSION 3.25)

project(xeon_iio_ras VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(xeon_iio_ras STATIC
    src/XeonIioRasTypes.cpp
)

target_include_directories(xeon_iio_ras
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/userspace/lib>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(xeon_iio_ras PUBLIC cxx_std_23)
target_compile_options(xeon_iio_ras PRIVATE
    -ffreestanding
    -fno-exceptions
    -fno-rtti
    -Wall -Wextra -Wpedantic -Werror -Werror=switch
)

option(VICTORIOS_DRIVERS_BUILD_TESTS "Build userspace driver GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_DRIVERS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(xeon_iio_ras_tests
        tests/XeonIioRasTest.cpp
    )
    target_link_libraries(xeon_iio_ras_tests PRIVATE xeon_iio_ras GTest::gtest_main)
    target_compile_options(xeon_iio_ras_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    add_test(NAME xeon_iio_ras_tests COMMAND xeon_iio_ras_tests)
    set_tests_properties(xeon_iio_ras_tests PROPERTIES LABELS "unit")
endif()
