cmake_minimum_required(VERSION 3.22)

# Standalone reusable draftless speculative decoding library (REQ-007, REQ-010, REQ-011, REQ-020).
# Depends exclusively on the C++23 standard library (zero Herald back-deps, zero third-party deps).
add_library(speculative STATIC
    src/NgramProposer.cpp
)

target_include_directories(speculative
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_compile_features(speculative PUBLIC cxx_std_23)
target_compile_options(speculative PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)

option(VICTORIOS_LIBS_BUILD_TESTS "Build library GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_LIBS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(speculative_tests
        tests/SpeculativeTest.cpp
    )
    target_link_libraries(speculative_tests PRIVATE speculative GTest::gtest_main)
    target_compile_options(speculative_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    add_test(NAME speculative_tests COMMAND speculative_tests)
    set_tests_properties(speculative_tests PROPERTIES LABELS "unit")
endif()
