cmake_minimum_required(VERSION 3.22)
project(lineedit VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(lineedit STATIC
    src/SafeIo.cpp
    src/Sha256.cpp
    src/Vt100.cpp
    src/History.cpp
    src/Completion.cpp
    src/Frecency.cpp
    src/EnvGuard.cpp
    src/PluginHost.cpp
    src/Editor.cpp
)

target_include_directories(lineedit
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(lineedit PUBLIC json wsbc)
target_compile_features(lineedit PUBLIC cxx_std_23)
target_compile_options(lineedit PRIVATE -Wall -Wextra -Wpedantic -Werror)

option(VICTORIOS_LIBS_BUILD_TESTS "Build library GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_LIBS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(lineedit_tests tests/LineeditTest.cpp)
    target_compile_definitions(lineedit_tests PRIVATE
        WSBC_FIXTURES="${CMAKE_SOURCE_DIR}/userspace/libs/wsbc/tests/"
    )
    target_link_libraries(lineedit_tests PRIVATE lineedit GTest::gtest_main)
    target_compile_options(lineedit_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME lineedit_tests COMMAND lineedit_tests)
    set_tests_properties(lineedit_tests PROPERTIES LABELS "unit")
endif()
