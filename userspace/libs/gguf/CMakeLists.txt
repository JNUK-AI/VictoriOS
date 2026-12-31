cmake_minimum_required(VERSION 3.22)

# Standalone reusable GGUF v3 binary reader, POSIX mmap wrapper, and Q4_K/Q6_K dequantizer.
# Governed by Herald REQ-007, REQ-009, REQ-010, and REQ-011 (library reqs GGUF-001..GGUF-004).
project(gguf VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(gguf STATIC
    src/Reader.cpp
    src/ReaderMetadata.cpp
    src/MappedFile.cpp
    src/Quant.cpp
    src/QuantIq.cpp
    src/ShardedFile.cpp
)

target_include_directories(gguf
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(gguf PUBLIC cxx_std_23)
target_compile_options(gguf PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)

option(VICTORIOS_LIBS_BUILD_TESTS "Build library GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_LIBS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(gguf_tests
        tests/GgufTest.cpp
    )
    target_link_libraries(gguf_tests PRIVATE gguf GTest::gtest_main)
    target_compile_options(gguf_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    add_test(NAME gguf_tests COMMAND gguf_tests)
    set_tests_properties(gguf_tests PROPERTIES LABELS "unit")
endif()
