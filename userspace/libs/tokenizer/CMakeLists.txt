cmake_minimum_required(VERSION 3.22)

# Standalone reusable GPT-2 byte-level BPE tokenizer library (REQ-007, REQ-009, REQ-010, REQ-011).
# Links only sibling lib/gguf and the C++23 standard library (zero Herald back-deps).
add_library(tokenizer STATIC
    src/BpeTokenizer.cpp
)

target_include_directories(tokenizer
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(tokenizer
    PUBLIC
        gguf
)

target_compile_features(tokenizer PUBLIC cxx_std_23)
target_compile_options(tokenizer PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)

option(VICTORIOS_LIBS_BUILD_TESTS "Build library GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_LIBS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(tokenizer_tests
        tests/TokenizerTest.cpp
    )
    target_link_libraries(tokenizer_tests PRIVATE tokenizer GTest::gtest_main)
    target_compile_options(tokenizer_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    add_test(NAME tokenizer_tests COMMAND tokenizer_tests)
    set_tests_properties(tokenizer_tests PROPERTIES LABELS "unit")
endif()
