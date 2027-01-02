# ---------------------------------------------------------------------------
# On-Demand Reliability Preset Benchmarks
# ---------------------------------------------------------------------------

function(add_reliability_bench_target TARGET_NAME PROFILE)
    cmake_parse_arguments(BENCH "" "" "EXTRA_ARGS" ${ARGN})
    add_custom_target("${TARGET_NAME}"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/bench_core_os.py"
            --build-dir "${CMAKE_BINARY_DIR}"
            --reliability-profile "${PROFILE}"
            ${BENCH_EXTRA_ARGS}
            --smp 1
            --runs 3
            --skip-selftests
            --save "${CMAKE_BINARY_DIR}/benchmarks/${PROFILE}_smp1.json"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/bench_core_os.py"
            --build-dir "${CMAKE_BINARY_DIR}"
            --reliability-profile "${PROFILE}"
            ${BENCH_EXTRA_ARGS}
            --smp 4
            --runs 3
            --skip-selftests
            --save "${CMAKE_BINARY_DIR}/benchmarks/${PROFILE}_smp4.json"
        DEPENDS
            esp_image
            disk_image
            m5_userspace_modules
            victorios_libc
            "${NATIVE_LIBC_PIC_A}"
            "${CRT0_PIC_O}"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Running ${PROFILE} SMP-1 and SMP-4 benchmark suites"
        VERBATIM
    )
endfunction()

add_reliability_bench_target(bench_performance performance
    EXTRA_ARGS --assurance on --host-codecs off
)
add_reliability_bench_target(bench_aging_ram aging_ram)
add_reliability_bench_target(bench_extreme_assurance extreme_assurance)

add_custom_target(bench_reliability_sweep
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/bench_reliability_sweep.py"
        --build-dir "${CMAKE_BINARY_DIR}"
        --smp-list 1,4
        --runs 3
        --skip-selftests
    DEPENDS
        esp_image
        disk_image
        m5_userspace_modules
        victorios_libc
        "${NATIVE_LIBC_PIC_A}"
        "${CRT0_PIC_O}"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    COMMENT "Running performance, aging_ram, and extreme_assurance sweep"
    VERBATIM
)
