# ---------------------------------------------------------------------------
# Host Packages, Environment Preflight, Doxygen, and Cross-Toolchain Discovery
# ---------------------------------------------------------------------------

find_package(GTest REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

option(VICTORIOS_SKIP_ENV_CHECK "Skip VictoriOS development environment preflight checks" OFF)
if(NOT VICTORIOS_SKIP_ENV_CHECK)
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/check_dev_env.py"
            --repo-root "${CMAKE_SOURCE_DIR}" --cmake
        RESULT_VARIABLE VICTORIOS_ENV_CHECK_RC
        OUTPUT_VARIABLE VICTORIOS_ENV_CHECK_OUT
        ERROR_VARIABLE VICTORIOS_ENV_CHECK_ERR
    )
    if(VICTORIOS_ENV_CHECK_OUT)
        message(STATUS "${VICTORIOS_ENV_CHECK_OUT}")
    endif()
    if(NOT VICTORIOS_ENV_CHECK_RC EQUAL 0)
        message(FATAL_ERROR "VictoriOS environment preflight failed:\n${VICTORIOS_ENV_CHECK_ERR}")
    endif()
endif()

find_program(DOXYGEN_EXECUTABLE doxygen REQUIRED)

configure_file(
    "${CMAKE_SOURCE_DIR}/Doxyfile.in"
    "${CMAKE_BINARY_DIR}/Doxyfile"
    @ONLY
)

add_custom_target(
    doxygen_docs
    COMMAND "${DOXYGEN_EXECUTABLE}" "${CMAKE_BINARY_DIR}/Doxyfile"
    COMMENT "Generating Doxygen HTML and XML documentation"
    VERBATIM
)

if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set(CLANG_CXX "${CMAKE_CXX_COMPILER}")
else()
    find_program(CLANG_CXX NAMES clang++ HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin /usr/bin REQUIRED)
endif()

if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    set(CLANG_C "${CMAKE_C_COMPILER}")
else()
    find_program(CLANG_C NAMES clang HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin /usr/bin REQUIRED)
endif()

find_program(LLVM_AR NAMES llvm-ar ar HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin /usr/bin REQUIRED)
execute_process(
    COMMAND "${CLANG_CXX}" -print-resource-dir
    OUTPUT_VARIABLE CLANG_RESOURCE_DIR
    OUTPUT_STRIP_TRAILING_WHITESPACE
)

find_program(LLD_LINK NAMES lld-link lld-link-22 lld-link-19 HINTS /opt/homebrew/opt/lld/bin /opt/homebrew/opt/llvm/bin /usr/local/opt/lld/bin /usr/local/opt/llvm/bin REQUIRED)
find_program(LD_LLD NAMES ld.lld ld.lld-22 ld.lld-19 HINTS /opt/homebrew/opt/lld/bin /opt/homebrew/opt/llvm/bin /usr/local/opt/lld/bin /usr/local/opt/llvm/bin REQUIRED)
find_program(MKFS_EXT2 NAMES mkfs.ext2 PATHS /usr/sbin /sbin /opt/homebrew/opt/e2fsprogs/sbin /usr/local/opt/e2fsprogs/sbin REQUIRED)
find_program(MKFS_FAT_BIN NAMES mkfs.fat PATHS /usr/sbin /sbin /opt/homebrew/opt/dosfstools/sbin /usr/local/opt/dosfstools/sbin)
if(NOT MKFS_FAT_BIN)
    set(MKFS_FAT_BIN "mkfs.fat")
endif()
