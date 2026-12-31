cmake_minimum_required(VERSION 3.22)

# Standalone reusable HTTP/1.1 subset parser, Bearer extractor, and response writer.
# Governed by Herald REQ-001, REQ-003, REQ-004, REQ-007, REQ-010, and REQ-011
# (library reqs HTTP-001..HTTP-004).
project(http VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(http STATIC
    src/Types.cpp
    src/Parser.cpp
    src/ResponseWriter.cpp
)

target_include_directories(http
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(http PUBLIC cxx_std_23)
target_compile_options(http PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)

option(VICTORIOS_LIBS_BUILD_TESTS "Build library GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_LIBS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(http_tests
        tests/HttpTest.cpp
    )
    target_link_libraries(http_tests PRIVATE http GTest::gtest_main)
    target_compile_options(http_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    add_test(NAME http_tests COMMAND http_tests)
    set_tests_properties(http_tests PROPERTIES LABELS "unit")
endif()
