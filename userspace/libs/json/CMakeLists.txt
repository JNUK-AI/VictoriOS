cmake_minimum_required(VERSION 3.22)

# Standalone reusable RFC 8259 JSON codec and Draft-07 subset validator library.
# Governed by Herald REQ-001, REQ-002, REQ-004, REQ-005, REQ-006, REQ-007, REQ-010, and REQ-011
# (library reqs JSON-001..JSON-004).
project(json VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(json STATIC
    src/Value.cpp
    src/Parser.cpp
    src/Serializer.cpp
    src/Schema.cpp
    src/Constraint.cpp
    src/ConstraintSchema.cpp
    src/ConstraintMask.cpp
)

target_include_directories(json
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(json PUBLIC cxx_std_23)
target_compile_options(json PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)

option(VICTORIOS_LIBS_BUILD_TESTS "Build library GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_LIBS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(json_tests
        tests/JsonTest.cpp
    )
    target_link_libraries(json_tests PRIVATE json GTest::gtest_main)
    target_compile_options(json_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    add_test(NAME json_tests COMMAND json_tests)
    set_tests_properties(json_tests PROPERTIES LABELS "unit")
endif()
