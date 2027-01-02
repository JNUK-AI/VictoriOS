cmake_minimum_required(VERSION 3.22)

# Sovereign hosted C++23 2D and 3D vector graphics library (`TEM-001`..`TEM-010`).
# Zero third-party graphics dependencies; zero core-OS back-dependencies.
project(temeraire VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(TEMERAIRE_CL_KERNEL "${CMAKE_CURRENT_SOURCE_DIR}/kernels/generic/TemeraireTiles.cl")
set(TEMERAIRE_EMBEDDED_HEADER "${CMAKE_CURRENT_BINARY_DIR}/generated/TemeraireEmbeddedKernels.hpp")

add_custom_command(
    OUTPUT "${TEMERAIRE_EMBEDDED_HEADER}"
    COMMAND ${CMAKE_COMMAND}
        "-DINPUT_FILE=${TEMERAIRE_CL_KERNEL}"
        "-DOUTPUT_FILE=${TEMERAIRE_EMBEDDED_HEADER}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedKernels.cmake"
    DEPENDS
        "${TEMERAIRE_CL_KERNEL}"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedKernels.cmake"
    COMMENT "Embedding portable OpenCL C 1.2 tile kernels into TemeraireEmbeddedKernels.hpp"
    VERBATIM
)

add_library(temeraire STATIC
    src/ColourLut.cpp
    src/TargetBlit.cpp
    src/Stroke2D.cpp
    src/GlyphTriangulator.cpp
    src/WindingRaster2D.cpp
    src/TileCompositor2D.cpp
    src/Clipper3D.cpp
    src/TileBinner3D.cpp
    src/Raster3D.cpp
    src/Translucency3D.cpp
    src/EditorOverlay3D.cpp
    src/InspectionPass3D.cpp
    src/MaterialShading.cpp
    src/ShadowPass.cpp
    src/SsaoPass.cpp
    src/LightBake.cpp
    src/EnvironmentPass.cpp
    src/WaterRainShading.cpp
    src/CpuTileBackend.cpp
    src/OpenClTileBackend.cpp
    "${TEMERAIRE_EMBEDDED_HEADER}"
)

add_library(Temeraire::Core ALIAS temeraire)

target_include_directories(temeraire
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/generated"
)

target_link_libraries(temeraire
    PUBLIC
        opencl
    PRIVATE
        ${CMAKE_DL_LIBS}
)

target_compile_features(temeraire PUBLIC cxx_std_23)
target_compile_options(temeraire PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)

option(VICTORIOS_LIBS_BUILD_TESTS "Build library GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_LIBS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_library(temeraire_mock_opencl SHARED
        tests/MockOpenClIcd.cpp
    )
    target_link_libraries(temeraire_mock_opencl PRIVATE opencl)
    target_compile_options(temeraire_mock_opencl PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    add_executable(temeraire_tests
        tests/TemeraireTest.cpp
    )
    add_dependencies(temeraire_tests temeraire_mock_opencl)
    target_link_libraries(temeraire_tests PRIVATE temeraire GTest::gtest_main ${CMAKE_DL_LIBS})
    target_compile_options(temeraire_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    target_compile_definitions(temeraire_tests PRIVATE
        TEMERAIRE_KERNEL_FILE="${TEMERAIRE_CL_KERNEL}"
        TEMERAIRE_MOCK_OPENCL_LIB="$<TARGET_FILE:temeraire_mock_opencl>"
    )
    add_test(NAME temeraire_tests COMMAND temeraire_tests)
    set_tests_properties(temeraire_tests PROPERTIES LABELS "unit")
endif()
