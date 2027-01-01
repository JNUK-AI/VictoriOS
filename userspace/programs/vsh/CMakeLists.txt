cmake_minimum_required(VERSION 3.22)
project(vsh VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(vsh_core STATIC
    src/Value.cpp
    src/Lexer.cpp
    src/Parser.cpp
    src/Builtins.cpp
    src/Pipeline.cpp
    src/Evaluator.cpp
    src/Config.cpp
    src/Shell.cpp
)

target_include_directories(vsh_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(vsh_core PUBLIC lineedit json wsbc)
target_compile_features(vsh_core PUBLIC cxx_std_23)
target_compile_options(vsh_core PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_executable(vsh src/Main.cpp)
target_link_libraries(vsh PRIVATE vsh_core)
target_compile_options(vsh PRIVATE -Wall -Wextra -Wpedantic -Werror)

option(VICTORIOS_LIBS_BUILD_TESTS "Build library and program GTest suites" ON)
include(CTest)
if(BUILD_TESTING AND VICTORIOS_LIBS_BUILD_TESTS)
    find_package(GTest REQUIRED)
    add_executable(vsh_tests tests/VshTest.cpp)
    target_compile_definitions(vsh_tests PRIVATE
        WSBC_FIXTURES="${CMAKE_SOURCE_DIR}/userspace/libs/wsbc/tests/"
    )
    target_link_libraries(vsh_tests PRIVATE vsh_core GTest::gtest_main)
    target_compile_options(vsh_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME vsh_tests COMMAND vsh_tests)
    set_tests_properties(vsh_tests PROPERTIES LABELS "unit")
endif()
