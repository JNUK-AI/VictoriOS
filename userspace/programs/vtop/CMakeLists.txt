cmake_minimum_required(VERSION 3.22)

# VictoriOS unified visual host telemetry inspection CLI program.
# Governed by VTOP-001 through VTOP-011 under userspace/programs/vtop/models/sysml/.
project(vtop VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT TARGET tui)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../libs/tui" "${CMAKE_CURRENT_BINARY_DIR}/tui_build")
endif()

add_library(vtop_core STATIC
    src/AlertFormatter.cpp
    src/CliOptions.cpp
    src/ComputePanel.cpp
    src/CoreTelemetryParser.cpp
    src/CpuMemoryMetrics.cpp
    src/DashboardView.cpp
    src/DevicePanels.cpp
    src/DeviceRateMetrics.cpp
    src/GpuMetrics.cpp
    src/GpuParser.cpp
    src/InteractionController.cpp
    src/MetricHistory.cpp
    src/NetworkParser.cpp
    src/ProcessModel.cpp
    src/ProcessReliabilityPanel.cpp
    src/ProcessScanner.cpp
    src/ProcessSignaller.cpp
    src/RasParser.cpp
    src/ReliabilityParser.cpp
    src/SnapshotWriter.cpp
    src/StorageParser.cpp
    src/TelemetryReader.cpp
    src/VtopApp.cpp
)

target_include_directories(vtop_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(vtop_core PUBLIC tui)
target_compile_features(vtop_core PUBLIC cxx_std_23)
target_compile_options(vtop_core PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)

add_executable(vtop
    src/main.cpp
)
target_link_libraries(vtop PRIVATE vtop_core)
target_compile_options(vtop PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)

option(VICTORIOS_PROGRAMS_BUILD_TESTS "Build program GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_PROGRAMS_BUILD_TESTS)
    find_package(GTest QUIET)
    add_executable(vtop_tests
        tests/VtopTest.cpp
    )
    target_compile_options(vtop_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    if(GTest_FOUND)
        target_link_libraries(vtop_tests PRIVATE vtop_core GTest::gtest_main)
    else()
        target_include_directories(vtop_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../libs/tui/tests/gtest_compat")
        target_link_libraries(vtop_tests PRIVATE vtop_core)
    endif()
    add_test(NAME vtop_tests COMMAND vtop_tests)
    set_tests_properties(vtop_tests PROPERTIES LABELS "unit")
endif()
