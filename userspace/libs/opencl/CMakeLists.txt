cmake_minimum_required(VERSION 3.22)

# Standalone reusable dlopen OpenCL 1.2/3.0 Compute::Backend library.
# Zero link-time OpenCL SDK dependency; loads libOpenCL.so via POSIX.1-2024 dlopen.
# Organizes OpenCL C 1.2 kernels under kernels/generic/ (+ qwen/qwen35/) and kernels/<manufacturer>/<model>/.
# Governed by Herald REQ-007, REQ-008, REQ-009, REQ-010, and REQ-011 (library reqs OCL-001..OCL-005).
project(opencl VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(OPENCL_CL_COMMON "${CMAKE_CURRENT_SOURCE_DIR}/kernels/generic/Common.cl")
set(OPENCL_CL_CORE "${CMAKE_CURRENT_SOURCE_DIR}/kernels/generic/Core.cl")
set(OPENCL_CL_QUANT "${CMAKE_CURRENT_SOURCE_DIR}/kernels/generic/Quant.cl")
set(OPENCL_CL_QWEN35 "${CMAKE_CURRENT_SOURCE_DIR}/kernels/generic/qwen/qwen35/Qwen35.cl")
set(OPENCL_CL_AMD_GFX1200 "${CMAKE_CURRENT_SOURCE_DIR}/kernels/amd/gfx1200/RDNA4.cl")

set(OPENCL_KERNEL_SPECS
    "genericCommonSource=${OPENCL_CL_COMMON}"
    "genericCoreSource=${OPENCL_CL_CORE}"
    "genericQuantSource=${OPENCL_CL_QUANT}"
    "genericQwen35Source=${OPENCL_CL_QWEN35}"
    "amdGfx1200Source=${OPENCL_CL_AMD_GFX1200}"
)
set(OPENCL_EMBEDDED_HEADER "${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedKernels.hpp")

add_custom_command(
    OUTPUT "${OPENCL_EMBEDDED_HEADER}"
    COMMAND ${CMAKE_COMMAND}
        "-DINPUT_SPECS=${OPENCL_KERNEL_SPECS}"
        "-DOUTPUT_FILE=${OPENCL_EMBEDDED_HEADER}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedKernels.cmake"
    DEPENDS
        "${OPENCL_CL_COMMON}"
        "${OPENCL_CL_CORE}"
        "${OPENCL_CL_QUANT}"
        "${OPENCL_CL_QWEN35}"
        "${OPENCL_CL_AMD_GFX1200}"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedKernels.cmake"
    COMMENT "Embedding modular OpenCL C 1.2 kernels into EmbeddedKernels.hpp"
    VERBATIM
)

add_library(opencl STATIC
    src/Loader.cpp
    src/Kernels.cpp
    src/OpenCLBackend.cpp
    src/OpenCLBackendTransfer.cpp
    src/OpenCLBackendKernels.cpp
    src/OpenCLBackendMatMul.cpp
    src/OpenCLBackendAttention.cpp
    src/OpenCLBackendAttentionBatch.cpp
    src/OpenCLBackendQwen35.cpp
    src/OpenCLBackendMoe.cpp
    src/OpenCLBackendOps.cpp
    src/OpenCLBackendNormRope.cpp
    "${OPENCL_EMBEDDED_HEADER}"
)

set_source_files_properties(
    src/Kernels.cpp
    PROPERTIES COMPILE_OPTIONS "-Wno-overlength-strings"
)

target_include_directories(opencl
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/generated"
)

target_link_libraries(opencl
    PUBLIC
        compute
    PRIVATE
        ${CMAKE_DL_LIBS}
)

target_compile_features(opencl PUBLIC cxx_std_23)
target_compile_options(opencl PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)

option(VICTORIOS_LIBS_BUILD_TESTS "Build library GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_LIBS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(opencl_tests
        tests/OpenCLTest.cpp
    )
    target_link_libraries(opencl_tests PRIVATE opencl GTest::gtest_main)
    target_compile_options(opencl_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    add_test(NAME opencl_tests COMMAND opencl_tests)
    set_tests_properties(opencl_tests PROPERTIES LABELS "unit")
endif()
