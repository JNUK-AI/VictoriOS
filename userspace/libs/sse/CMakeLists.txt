cmake_minimum_required(VERSION 3.22)

# Standalone reusable Server-Sent Events (SSE) outbound encoder library.
# Governed by Herald REQ-003, REQ-007, REQ-010, and REQ-011 (library reqs SSE-001..SSE-004).
project(sse VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(sse STATIC
    src/SSEEncoder.cpp
)

target_include_directories(sse
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(sse PUBLIC cxx_std_23)
target_compile_options(sse PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)

option(VICTORIOS_LIBS_BUILD_TESTS "Build library GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_LIBS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(sse_tests
        tests/SSEEncoderTest.cpp
    )
    target_link_libraries(sse_tests PRIVATE sse GTest::gtest_main)
    target_compile_options(sse_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    add_test(NAME sse_tests COMMAND sse_tests)
    set_tests_properties(sse_tests PROPERTIES LABELS "unit")
endif()
