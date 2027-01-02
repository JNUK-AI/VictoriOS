# ---------------------------------------------------------------------------
# CTest Registration, Vanguard Gates, Parallel Scheduling, and macOS Env
# ---------------------------------------------------------------------------

enable_testing()

add_subdirectory(userspace/drivers)
add_subdirectory(userspace/libs)
add_subdirectory(userspace/programs)

add_test(NAME host_unit_tests COMMAND victorios_host_tests)

set(VICTORIOS_Z3_PYTHON "")
if(DEFINED ENV{VANGUARD_TOOLS_DIR} AND EXISTS "$ENV{VANGUARD_TOOLS_DIR}/z3-venv/bin/python")
    set(VICTORIOS_Z3_PYTHON "$ENV{VANGUARD_TOOLS_DIR}/z3-venv/bin/python")
elseif(EXISTS "${CMAKE_SOURCE_DIR}/.cache/verify-tools/z3-venv/bin/python")
    set(VICTORIOS_Z3_PYTHON "${CMAKE_SOURCE_DIR}/.cache/verify-tools/z3-venv/bin/python")
elseif(EXISTS "${CMAKE_SOURCE_DIR}/.cache/verify-tools/venv/bin/python")
    set(VICTORIOS_Z3_PYTHON "${CMAKE_SOURCE_DIR}/.cache/verify-tools/venv/bin/python")
else()
    set(VICTORIOS_Z3_PYTHON "${Python3_EXECUTABLE}")
endif()

add_test(
    NAME posture_os_spec_test
    COMMAND "${VICTORIOS_Z3_PYTHON}" -m unittest
        "${CMAKE_SOURCE_DIR}/tests/ci/test_posture_build.py"
        "${CMAKE_SOURCE_DIR}/tests/ci/test_os_spec.py"
        -v
)
set_tests_properties(posture_os_spec_test PROPERTIES LABELS "unit" WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

add_test(
    NAME cmake_audits_test
    COMMAND "${Python3_EXECUTABLE}" -m unittest
        "${CMAKE_SOURCE_DIR}/tests/ci/test_cmake_audits.py"
        -v
)
set_tests_properties(cmake_audits_test PROPERTIES LABELS "unit" WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

add_test(
    NAME ci_container_test
    COMMAND "${Python3_EXECUTABLE}" -m unittest
        "${CMAKE_SOURCE_DIR}/tests/ci/test_ci_container.py"
        -v
)
set_tests_properties(ci_container_test PROPERTIES LABELS "unit" WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

add_test(
    NAME bosun_dataset_test
    COMMAND "${VICTORIOS_Z3_PYTHON}" -m unittest
        "${CMAKE_SOURCE_DIR}/tests/ci/test_bosun_dataset.py"
        -v
)
set_tests_properties(bosun_dataset_test PROPERTIES LABELS "unit" WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

add_test(
    NAME constant_time_ast_test
    COMMAND "${Python3_EXECUTABLE}" -m unittest
        "${CMAKE_SOURCE_DIR}/tests/ci/test_constant_time_ast.py"
        -v
)
set_tests_properties(constant_time_ast_test PROPERTIES LABELS "unit" WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

if(VICTORIOS_ENABLE_IRONDUKE)
    add_test(
        NAME ironduke_freestanding_headers_smoke
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/ci/test_ironduke_headers_smoke.py"
            "${CMAKE_SOURCE_DIR}" "${CMAKE_CXX_COMPILER}"
    )
    set_tests_properties(ironduke_freestanding_headers_smoke PROPERTIES
        LABELS "unit"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    )
    add_test(
        NAME irondukectl_host_smoke
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/ci/test_irondukectl_host_smoke.py"
            "$<TARGET_FILE:irondukectl-host>"
    )
    set_tests_properties(irondukectl_host_smoke PROPERTIES
        LABELS "unit"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    )
    add_test(
        NAME qemu_ironduke_mount_test
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_qemu_ironduke.py" "${CMAKE_BINARY_DIR}"
    )
    set_tests_properties(qemu_ironduke_mount_test PROPERTIES
        LABELS "integration"
        PROCESSORS 4
        RESOURCE_LOCK qemu
        TIMEOUT 180
    )
    add_test(
        NAME qemu_ironduke_uefi_boot_test
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_qemu_ironduke_boot.py" "${CMAKE_BINARY_DIR}"
    )
    set_tests_properties(qemu_ironduke_uefi_boot_test PROPERTIES
        LABELS "smoke"
        PROCESSORS 2
        RESOURCE_LOCK qemu
        TIMEOUT 180
    )
endif()

add_test(
    NAME qemu_uefi_boot_test
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_boot.py" "${CMAKE_BINARY_DIR}"
)

add_test(
    NAME qemu_smp4_boot_test
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_smp_boot.py" "${CMAKE_BINARY_DIR}"
)

add_test(
    NAME qemu_xcu_utilities_test
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_xcu_utilities.py" "${CMAKE_BINARY_DIR}"
)

add_test(
    NAME qemu_fault_injection_test
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_fault_injection.py" "${CMAKE_BINARY_DIR}"
)

add_test(
    NAME qemu_mce_injection_test
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_mce_injection.py" "${CMAKE_BINARY_DIR}"
)

add_test(
    NAME qemu_i210_net_test
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_i210_net.py" "${CMAKE_BINARY_DIR}"
)

add_test(
    NAME qemu_platform_drivers_test
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_platform_drivers.py" "${CMAKE_BINARY_DIR}"
)

add_test(
    NAME qemu_verified_boot_test
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_verified_boot.py" "${CMAKE_BINARY_DIR}"
)

add_test(
    NAME qemu_sandbox_confinement_test
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_sandbox_confinement.py" "${CMAKE_BINARY_DIR}"
)

add_test(
    NAME qemu_net_firewall_test
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_net_firewall.py" "${CMAKE_BINARY_DIR}"
)

add_test(
    NAME qemu_transport_security_test
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_transport_security.py" "${CMAKE_BINARY_DIR}"
)

add_test(
    NAME qemu_intrusion_tolerance_test
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_intrusion_tolerance.py" "${CMAKE_BINARY_DIR}"
)

add_test(
    NAME offline_installer_test
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/ci/test_offline_installer.py"
)

add_test(
    NAME qemu_airgapped_bosun_test
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_airgapped_bosun.py" "${CMAKE_BINARY_DIR}"
)

if(LIBCXX_INCLUDE_DIR)
    add_test(
        NAME qemu_vsh_vtop_test
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/qemu/test_vsh_vtop.py" "${CMAKE_BINARY_DIR}"
    )
endif()

add_test(
    NAME tier8_reliability_ctmc_check
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/verify_tier8_ctmc.py" --check
)

add_test(
    NAME tier8_ctmc_unit_tests
    COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s "${CMAKE_SOURCE_DIR}/tests/ci" -p test_tier8_ctmc.py -v
)

include("${CMAKE_SOURCE_DIR}/tools/vanguard/cmake/VanguardGates.cmake")
vanguard_register_gates(
    VANGUARD_DIR "${CMAKE_SOURCE_DIR}/tools/vanguard"
    CONFIG "${CMAKE_SOURCE_DIR}/vanguard.toml"
    ENABLE_DAG
    ENABLE_TEST_MATRIX
    ENABLE_CODE_STANDARDS
)

set_tests_properties(host_unit_tests PROPERTIES LABELS "unit")
set_tests_properties(tier8_reliability_ctmc_check PROPERTIES LABELS "unit")
set_tests_properties(tier8_ctmc_unit_tests PROPERTIES LABELS "unit")
set_tests_properties(qemu_uefi_boot_test PROPERTIES LABELS "smoke" PROCESSORS 2)
set_tests_properties(qemu_smp4_boot_test PROPERTIES LABELS "integration" PROCESSORS 4)
set_tests_properties(qemu_xcu_utilities_test PROPERTIES LABELS "system" PROCESSORS 2)
set_tests_properties(qemu_fault_injection_test PROPERTIES LABELS "integration" PROCESSORS 4)
set_tests_properties(qemu_mce_injection_test PROPERTIES LABELS "integration" PROCESSORS 4 RESOURCE_LOCK qemu)
set_tests_properties(qemu_i210_net_test PROPERTIES LABELS "integration" PROCESSORS 2)
set_tests_properties(qemu_platform_drivers_test PROPERTIES LABELS "integration" PROCESSORS 4)
set_tests_properties(qemu_verified_boot_test PROPERTIES LABELS "integration" PROCESSORS 2 RESOURCE_LOCK qemu)
set_tests_properties(qemu_sandbox_confinement_test PROPERTIES LABELS "integration" PROCESSORS 2 RESOURCE_LOCK qemu)
set_tests_properties(qemu_net_firewall_test PROPERTIES LABELS "integration" PROCESSORS 2 RESOURCE_LOCK qemu)
set_tests_properties(qemu_transport_security_test PROPERTIES LABELS "integration" PROCESSORS 2 RESOURCE_LOCK qemu)
set_tests_properties(qemu_intrusion_tolerance_test PROPERTIES LABELS "integration" PROCESSORS 2 RESOURCE_LOCK qemu)
set_tests_properties(offline_installer_test PROPERTIES LABELS "unit")
set_tests_properties(qemu_airgapped_bosun_test PROPERTIES LABELS "integration" PROCESSORS 2 RESOURCE_LOCK qemu)
if(LIBCXX_INCLUDE_DIR)
    set_tests_properties(qemu_vsh_vtop_test PROPERTIES LABELS "integration" PROCESSORS 2 RESOURCE_LOCK qemu)
endif()
set_tests_properties(host_coverage_check PROPERTIES PROCESSORS 4)
set_tests_properties(doxygen_coverage_check PROPERTIES PROCESSORS 4)
set_tests_properties(host_sanitisers_and_fuzz_check PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" PROCESSORS 4)
set_tests_properties(code_standards_check PROPERTIES PROCESSORS 4)
set_tests_properties(ste100_style_check PROPERTIES DEPENDS doxygen_coverage_check)
set_tests_properties(test_matrix_check PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" DEPENDS host_coverage_check PROCESSORS 8)
set_tests_properties(sysml_verify PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" DEPENDS "host_coverage_check;doxygen_coverage_check;test_matrix_check" PROCESSORS 4)

if(APPLE)
    set(_MAC_ENV_MODS
        "PATH=path_list_prepend:/opt/homebrew/opt/e2fsprogs/sbin"
        "PATH=path_list_prepend:/opt/homebrew/opt/dosfstools/sbin"
        "PATH=path_list_prepend:/opt/homebrew/opt/lld/bin"
        "PATH=path_list_prepend:/opt/homebrew/opt/llvm/bin"
        "PATH=path_list_prepend:/opt/homebrew/opt/openjdk/bin"
        "PATH=path_list_prepend:${CMAKE_SOURCE_DIR}/.cache/verify-tools/bin"
    )
    if(IS_DIRECTORY "/opt/homebrew/include")
        list(APPEND _MAC_ENV_MODS "CPLUS_INCLUDE_PATH=path_list_prepend:/opt/homebrew/include")
    endif()
    if(IS_DIRECTORY "/opt/homebrew/lib")
        list(APPEND _MAC_ENV_MODS "LIBRARY_PATH=path_list_prepend:/opt/homebrew/lib")
    endif()
    set(_MAC_ENV_TESTS
        webkit_format_check
        doxygen_coverage_check
        host_coverage_check
        host_sanitisers_and_fuzz_check
        code_standards_check
        sysml_verify
        test_matrix_check
        qemu_uefi_boot_test
        qemu_smp4_boot_test
        qemu_xcu_utilities_test
        qemu_fault_injection_test
        qemu_i210_net_test
        qemu_platform_drivers_test
        qemu_vsh_vtop_test
    )
    foreach(_test_name IN LISTS _MAC_ENV_TESTS)
        if(TEST "${_test_name}")
            set_tests_properties("${_test_name}" PROPERTIES ENVIRONMENT_MODIFICATION "${_MAC_ENV_MODS}")
        endif()
    endforeach()
    if(TEST host_coverage_check AND IS_DIRECTORY "${CMAKE_SOURCE_DIR}/.cache/verify-tools/gtest-gcc/lib")
        set(_MAC_COV_ENV_MODS "${_MAC_ENV_MODS}")
        list(APPEND _MAC_COV_ENV_MODS
            "CPLUS_INCLUDE_PATH=path_list_prepend:${CMAKE_SOURCE_DIR}/.cache/verify-tools/gtest-gcc/include"
            "LIBRARY_PATH=path_list_prepend:${CMAKE_SOURCE_DIR}/.cache/verify-tools/gtest-gcc/lib"
        )
        set_tests_properties(host_coverage_check PROPERTIES ENVIRONMENT_MODIFICATION "${_MAC_COV_ENV_MODS}")
    endif()
endif()
