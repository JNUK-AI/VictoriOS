cmake_minimum_required(VERSION 3.22)

project(herald_program VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# CPU-only Herald program: links solely the 7 CPU-only libraries (zero opencl, zero drivers).
add_executable(herald_app
    src/HeraldMain.cpp
)

target_include_directories(herald_app
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(herald_app
    PRIVATE
        gguf
        tokenizer
        compute
        speculative
        json
        http
        sse
)

target_compile_features(herald_app PRIVATE cxx_std_23)
target_compile_options(herald_app PRIVATE -Wall -Wextra -Wpedantic -Werror)

if(BUILD_TESTING AND TARGET GTest::gtest_main)
    add_executable(herald_tests
        tests/CpuHeraldEngineTest.cpp
    )
    target_include_directories(herald_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(herald_tests PRIVATE gguf tokenizer compute speculative json http sse GTest::gtest_main)
    target_compile_features(herald_tests PRIVATE cxx_std_23)
    target_compile_options(herald_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME herald_tests COMMAND herald_tests)
    set_tests_properties(herald_tests PROPERTIES LABELS "unit")
endif()
