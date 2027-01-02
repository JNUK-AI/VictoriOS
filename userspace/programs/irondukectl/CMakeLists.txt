cmake_minimum_required(VERSION 3.22)

project(irondukectl VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(IRONDUKE_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../external/fs/ironduke/include")

add_library(irondukectl_core STATIC
    src/IronDukeCtlClient.cpp
)
target_include_directories(irondukectl_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${IRONDUKE_INCLUDE_DIR}"
)
target_compile_features(irondukectl_core PUBLIC cxx_std_23)
target_compile_options(irondukectl_core PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_executable(irondukectl
    src/Main.cpp
)
target_link_libraries(irondukectl PRIVATE irondukectl_core)
target_compile_options(irondukectl PRIVATE -Wall -Wextra -Wpedantic -Werror)

option(VICTORIOS_PROGRAMS_BUILD_TESTS "Build program GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_PROGRAMS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(irondukectl_tests
        src/Main.cpp
        tests/IronDukeCtlTest.cpp
    )
    target_compile_definitions(irondukectl_tests PRIVATE IRONDUKECTL_TESTING=1)
    target_compile_options(irondukectl_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_link_libraries(irondukectl_tests PRIVATE irondukectl_core GTest::gtest_main)
    add_test(NAME irondukectl_tests COMMAND irondukectl_tests)
    set_tests_properties(irondukectl_tests PROPERTIES LABELS "unit")
endif()
