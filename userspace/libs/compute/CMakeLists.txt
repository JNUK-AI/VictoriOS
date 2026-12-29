cmake_minimum_required(VERSION 3.22)

# Standalone reusable pluggable compute-backend HAL and C++23 CPU reference backend.
# Separates portable generic/ kernels from hardware/model-specific x86_64/generic/ and amd/zen3/ optimizations.
# Governed by Herald REQ-007, REQ-008, REQ-009, REQ-010, and REQ-011 (library reqs COMP-001..COMP-005).
project(compute VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(compute STATIC
    src/CpuBackend.cpp
    src/CpuBackendMatMul.cpp
    src/CpuBackendMatMulIq.cpp
    src/CpuBackendAttention.cpp
    src/CpuBackendPrefill.cpp
    src/CpuBackendRouting.cpp
    src/CpuBackendMoeOps.cpp
    kernels/generic/CoreKernels.cpp
    kernels/generic/QuantKernels.cpp
    kernels/generic/qwen/qwen35/Qwen35Kernels.cpp
    kernels/x86_64/generic/ThreadPool.cpp
    kernels/x86_64/generic/X8664Kernels.cpp
    kernels/x86_64/generic/X8664QuantKernels.cpp
    kernels/x86_64/generic/qwen/qwen35/X8664Qwen35Kernels.cpp
    kernels/amd/zen3/Zen3Kernels.cpp
    kernels/amd/zen3/Zen3QuantKernels.cpp
    kernels/amd/zen3/Zen3GemmKernels.cpp
    kernels/amd/zen3/qwen/qwen35/Zen3Qwen35Kernels.cpp
)

# Scope AVX2/FMA3/F16C compilation strictly to runtime-CPUID-gated amd/zen3 files so the rest
# of the binary remains portable baseline x86-64 (COMP-005).
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    set_source_files_properties(
        kernels/amd/zen3/Zen3Kernels.cpp
        kernels/amd/zen3/Zen3QuantKernels.cpp
        kernels/amd/zen3/Zen3GemmKernels.cpp
        kernels/amd/zen3/qwen/qwen35/Zen3Qwen35Kernels.cpp
        PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma;-mf16c;-mtune=znver3"
    )
endif()

target_include_directories(compute
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/kernels"
)

target_link_libraries(compute PUBLIC gguf)
target_compile_features(compute PUBLIC cxx_std_23)
target_compile_options(compute PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)

option(VICTORIOS_LIBS_BUILD_TESTS "Build library GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_LIBS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(compute_tests
        tests/ComputeTest.cpp
    )
    target_link_libraries(compute_tests PRIVATE compute GTest::gtest_main)
    target_include_directories(compute_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/kernels")
    target_compile_options(compute_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    add_test(NAME compute_tests COMMAND compute_tests)
    set_tests_properties(compute_tests PROPERTIES LABELS "unit")
endif()
