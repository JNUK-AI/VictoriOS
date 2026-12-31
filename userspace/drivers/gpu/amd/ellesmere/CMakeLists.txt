cmake_minimum_required(VERSION 3.25)

project(ellesmere VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(ellesmere STATIC
    src/EllesmereTypes.cpp
    src/EllesmereMm.cpp
)

target_include_directories(ellesmere
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/userspace/lib>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(ellesmere PUBLIC cxx_std_23)
target_compile_options(ellesmere PRIVATE
    -ffreestanding
    -fno-exceptions
    -fno-rtti
    -Wall -Wextra -Wpedantic -Werror -Werror=switch
)

option(VICTORIOS_DRIVERS_BUILD_TESTS "Build userspace driver GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_DRIVERS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(ellesmere_tests
        tests/EllesmereTest.cpp
    )
    target_link_libraries(ellesmere_tests PRIVATE ellesmere GTest::gtest_main)
    target_compile_options(ellesmere_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    add_test(NAME ellesmere_tests COMMAND ellesmere_tests)
    set_tests_properties(ellesmere_tests PROPERTIES LABELS "unit")
endif()
