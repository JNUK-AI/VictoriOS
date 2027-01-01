cmake_minimum_required(VERSION 3.22)

# Standalone reusable zero-dependency C++23 VT100 terminal user interface library.
# Governed by TUI-001 through TUI-004 under userspace/libs/tui/models/sysml/.
project(tui VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(tui STATIC
    src/Canvas.cpp
    src/GraphWidgets.cpp
    src/KeyDecoder.cpp
    src/Layout.cpp
    src/StyleEncoder.cpp
    src/TableWidget.cpp
    src/TerminalSession.cpp
    src/Vt100Emitter.cpp
)

target_include_directories(tui
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(tui PUBLIC cxx_std_23)
target_compile_options(tui PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)

option(VICTORIOS_LIBS_BUILD_TESTS "Build library GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_LIBS_BUILD_TESTS)
    find_package(GTest QUIET)
    add_executable(tui_tests
        tests/TuiTest.cpp
    )
    target_compile_options(tui_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Werror=switch)
    if(GTest_FOUND)
        target_link_libraries(tui_tests PRIVATE tui GTest::gtest_main)
    else()
        target_include_directories(tui_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests/gtest_compat")
        target_link_libraries(tui_tests PRIVATE tui)
    endif()
    add_test(NAME tui_tests COMMAND tui_tests)
    set_tests_properties(tui_tests PROPERTIES LABELS "unit")
endif()
