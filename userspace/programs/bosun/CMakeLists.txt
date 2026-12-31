cmake_minimum_required(VERSION 3.22)

project(bosun_program VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(bosun
    src/BosunMain.cpp
    src/BosunAskClient.cpp
)

target_include_directories(bosun
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(bosun
    PRIVATE
        json
        http
        sse
)

target_compile_features(bosun PRIVATE cxx_std_23)
target_compile_options(bosun PRIVATE -Wall -Wextra -Wpedantic -Werror)

if(BUILD_TESTING AND TARGET GTest::gtest_main)
    add_executable(bosun_tests
        tests/BosunBriefingTest.cpp
        tests/BosunAskClientTest.cpp
        tests/BosunConfigureGateTest.cpp
        src/BosunAskClient.cpp
    )
    target_include_directories(bosun_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(bosun_tests PRIVATE json http sse GTest::gtest_main)
    target_compile_features(bosun_tests PRIVATE cxx_std_23)
    target_compile_options(bosun_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME bosun_tests COMMAND bosun_tests)
    set_tests_properties(bosun_tests PROPERTIES LABELS "unit")
endif()
