cmake_minimum_required(VERSION 3.25)

project(c610_ahci VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(c610_ahci STATIC
    src/C610AhciTypes.cpp
)

target_include_directories(c610_ahci
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/userspace/lib>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(c610_ahci PUBLIC cxx_std_23)
target_compile_options(c610_ahci PRIVATE
    -ffreestanding
    -fno-exceptions
    -fno-rtti
    -Wall -Wextra -Wpedantic -Werror -Werror=switch
)

option(VICTORIOS_DRIVERS_BUILD_TESTS "Build userspace driver GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_DRIVERS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(c610_ahci_tests
        tests/C610AhciTest.cpp
    )
    target_link_libraries(c610_ahci_tests PRIVATE c610_ahci GTest::gtest_main)
    target_compile_options(c610_ahci_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    add_test(NAME c610_ahci_tests COMMAND c610_ahci_tests)
    set_tests_properties(c610_ahci_tests PROPERTIES LABELS "unit")
endif()
