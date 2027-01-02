cmake_minimum_required(VERSION 3.25)
project(victorios VERSION 1.1.0 LANGUAGES CXX ASM)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(VICTORIOS_POSTURE "custom" CACHE STRING
    "Unified deployment posture: custom | workstation | aging_homelab | internet_service | critical_infrastructure")
set_property(CACHE VICTORIOS_POSTURE PROPERTY STRINGS
    custom workstation aging_homelab internet_service critical_infrastructure)

set(VICTORIOS_SECURITY_PROFILE "baseline" CACHE STRING
    "Security profile tier: baseline | hardened | internet | high_assurance")
set_property(CACHE VICTORIOS_SECURITY_PROFILE PROPERTY STRINGS
    baseline hardened internet high_assurance)

set(VICTORIOS_RELIABILITY_PROFILE "custom" CACHE STRING
    "Unified reliability preset: custom | performance | aging_ram | extreme_assurance")
set_property(CACHE VICTORIOS_RELIABILITY_PROFILE PROPERTY STRINGS
    custom performance aging_ram extreme_assurance)

if(VICTORIOS_POSTURE STREQUAL "custom")
    set(_EFF_VICTORIOS_POSTURE_ID 0)
    set(_EFF_VICTORIOS_RELIABILITY_PROFILE "${VICTORIOS_RELIABILITY_PROFILE}")
    set(_EFF_VICTORIOS_SECURITY_PROFILE "${VICTORIOS_SECURITY_PROFILE}")
elseif(VICTORIOS_POSTURE STREQUAL "workstation")
    set(_EFF_VICTORIOS_POSTURE_ID 1)
    set(_EFF_VICTORIOS_RELIABILITY_PROFILE "performance")
    set(_EFF_VICTORIOS_SECURITY_PROFILE "baseline")
elseif(VICTORIOS_POSTURE STREQUAL "aging_homelab")
    set(_EFF_VICTORIOS_POSTURE_ID 2)
    set(_EFF_VICTORIOS_RELIABILITY_PROFILE "aging_ram")
    set(_EFF_VICTORIOS_SECURITY_PROFILE "hardened")
elseif(VICTORIOS_POSTURE STREQUAL "internet_service")
    set(_EFF_VICTORIOS_POSTURE_ID 3)
    set(_EFF_VICTORIOS_RELIABILITY_PROFILE "aging_ram")
    set(_EFF_VICTORIOS_SECURITY_PROFILE "internet")
elseif(VICTORIOS_POSTURE STREQUAL "critical_infrastructure")
    set(_EFF_VICTORIOS_POSTURE_ID 4)
    set(_EFF_VICTORIOS_RELIABILITY_PROFILE "extreme_assurance")
    set(_EFF_VICTORIOS_SECURITY_PROFILE "high_assurance")
else()
    message(FATAL_ERROR
        "Unknown VICTORIOS_POSTURE='${VICTORIOS_POSTURE}'. "
        "Expected one of: custom, workstation, aging_homelab, internet_service, critical_infrastructure.")
endif()

if(_EFF_VICTORIOS_SECURITY_PROFILE STREQUAL "baseline")
    set(_EFF_VICTORIOS_SECURITY_PROFILE_ID 0)
elseif(_EFF_VICTORIOS_SECURITY_PROFILE STREQUAL "hardened")
    set(_EFF_VICTORIOS_SECURITY_PROFILE_ID 1)
elseif(_EFF_VICTORIOS_SECURITY_PROFILE STREQUAL "internet")
    set(_EFF_VICTORIOS_SECURITY_PROFILE_ID 2)
elseif(_EFF_VICTORIOS_SECURITY_PROFILE STREQUAL "high_assurance")
    set(_EFF_VICTORIOS_SECURITY_PROFILE_ID 3)
else()
    message(FATAL_ERROR
        "Unknown VICTORIOS_SECURITY_PROFILE='${_EFF_VICTORIOS_SECURITY_PROFILE}'. "
        "Expected one of: baseline, hardened, internet, high_assurance.")
endif()

set(POSTURE_COMPILE_DEFS
    "-DVICTORIOS_POSTURE_ID=${_EFF_VICTORIOS_POSTURE_ID}"
    "-DVICTORIOS_SECURITY_PROFILE_ID=${_EFF_VICTORIOS_SECURITY_PROFILE_ID}"
)

option(VICTORIOS_EDAC_ENABLE "Enable configurable software RAM EDAC subsystem" ON)
option(VICTORIOS_EDAC_ALLOW_STRICT_TRAP "Allow per-instruction strict_trap EDAC enforcement" ON)
option(VICTORIOS_EDAC_ALLOW_REPLICA "Allow dual-frame replica_crc EDAC tier" ON)
option(VICTORIOS_EDAC_ALLOW_BOOT_SCREEN "Allow boot-time CLFLUSH DRAM pattern screening" ON)
option(VICTORIOS_EDAC_FAULT_INJECT "Allow boot-time EDAC fault-injection self-test" ON)
set(VICTORIOS_EDAC_CONFIG_FILE "" CACHE FILEPATH "Optional custom /etc/edac.conf bundled into ramdisk.tar")

option(VICTORIOS_REDUNDANCY_ENABLE "Enable configurable (V, K, S) redundancy groups" ON)
option(VICTORIOS_REDUNDANCY_ALLOW_LOCKSTEP "Allow dual-core lockstep redundancy groups" ON)
option(VICTORIOS_REDUNDANCY_ALLOW_TMR "Allow TMR majority-voting redundancy groups" ON)
option(VICTORIOS_REDUNDANCY_ALLOW_SIMPLEX "Allow Simplex safe fallback mode" ON)
set(VICTORIOS_REDUNDANCY_CONFIG_FILE "" CACHE FILEPATH "Optional custom /etc/redundancy.conf bundled into ramdisk.tar")

option(VICTORIOS_ENABLE_IRONDUKE "Enable Iron Duke CoW filesystem submodule integration" ON)
set(VICTORIOS_IRONDUKE_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/external/fs/ironduke/include")
if(VICTORIOS_ENABLE_IRONDUKE)
    if(NOT EXISTS "${VICTORIOS_IRONDUKE_INCLUDE_DIR}/ironduke/disk/DiskGeometry.hpp")
        message(FATAL_ERROR
            "VICTORIOS_ENABLE_IRONDUKE is ON, but external/fs/ironduke is not initialised. "
            "Run: git submodule update --init external/fs/ironduke")
    endif()
    add_library(ironduke_headers INTERFACE)
    target_include_directories(ironduke_headers INTERFACE "${VICTORIOS_IRONDUKE_INCLUDE_DIR}")
endif()

if(_EFF_VICTORIOS_RELIABILITY_PROFILE STREQUAL "custom")
    set(_EFF_VICTORIOS_EDAC_ENABLE ${VICTORIOS_EDAC_ENABLE})
    set(_EFF_VICTORIOS_EDAC_ALLOW_STRICT_TRAP ${VICTORIOS_EDAC_ALLOW_STRICT_TRAP})
    set(_EFF_VICTORIOS_EDAC_ALLOW_REPLICA ${VICTORIOS_EDAC_ALLOW_REPLICA})
    set(_EFF_VICTORIOS_EDAC_ALLOW_BOOT_SCREEN ${VICTORIOS_EDAC_ALLOW_BOOT_SCREEN})
    set(_EFF_VICTORIOS_EDAC_FAULT_INJECT ${VICTORIOS_EDAC_FAULT_INJECT})
    set(_EFF_VICTORIOS_REDUNDANCY_ENABLE ${VICTORIOS_REDUNDANCY_ENABLE})
    set(_EFF_VICTORIOS_REDUNDANCY_ALLOW_LOCKSTEP ${VICTORIOS_REDUNDANCY_ALLOW_LOCKSTEP})
    set(_EFF_VICTORIOS_REDUNDANCY_ALLOW_TMR ${VICTORIOS_REDUNDANCY_ALLOW_TMR})
    set(_EFF_VICTORIOS_REDUNDANCY_ALLOW_SIMPLEX ${VICTORIOS_REDUNDANCY_ALLOW_SIMPLEX})
elseif(_EFF_VICTORIOS_RELIABILITY_PROFILE STREQUAL "performance")
    set(_EFF_VICTORIOS_EDAC_ENABLE OFF)
    set(_EFF_VICTORIOS_EDAC_ALLOW_STRICT_TRAP OFF)
    set(_EFF_VICTORIOS_EDAC_ALLOW_REPLICA OFF)
    set(_EFF_VICTORIOS_EDAC_ALLOW_BOOT_SCREEN OFF)
    set(_EFF_VICTORIOS_EDAC_FAULT_INJECT OFF)
    set(_EFF_VICTORIOS_REDUNDANCY_ENABLE OFF)
    set(_EFF_VICTORIOS_REDUNDANCY_ALLOW_LOCKSTEP OFF)
    set(_EFF_VICTORIOS_REDUNDANCY_ALLOW_TMR OFF)
    set(_EFF_VICTORIOS_REDUNDANCY_ALLOW_SIMPLEX OFF)
elseif(_EFF_VICTORIOS_RELIABILITY_PROFILE STREQUAL "aging_ram")
    set(_EFF_VICTORIOS_EDAC_ENABLE ON)
    set(_EFF_VICTORIOS_EDAC_ALLOW_STRICT_TRAP OFF)
    set(_EFF_VICTORIOS_EDAC_ALLOW_REPLICA ON)
    set(_EFF_VICTORIOS_EDAC_ALLOW_BOOT_SCREEN ON)
    set(_EFF_VICTORIOS_EDAC_FAULT_INJECT ON)
    set(_EFF_VICTORIOS_REDUNDANCY_ENABLE ON)
    set(_EFF_VICTORIOS_REDUNDANCY_ALLOW_LOCKSTEP ON)
    set(_EFF_VICTORIOS_REDUNDANCY_ALLOW_TMR OFF)
    set(_EFF_VICTORIOS_REDUNDANCY_ALLOW_SIMPLEX ON)
elseif(_EFF_VICTORIOS_RELIABILITY_PROFILE STREQUAL "extreme_assurance")
    set(_EFF_VICTORIOS_EDAC_ENABLE ON)
    set(_EFF_VICTORIOS_EDAC_ALLOW_STRICT_TRAP ON)
    set(_EFF_VICTORIOS_EDAC_ALLOW_REPLICA ON)
    set(_EFF_VICTORIOS_EDAC_ALLOW_BOOT_SCREEN ON)
    set(_EFF_VICTORIOS_EDAC_FAULT_INJECT ON)
    set(_EFF_VICTORIOS_REDUNDANCY_ENABLE ON)
    set(_EFF_VICTORIOS_REDUNDANCY_ALLOW_LOCKSTEP ON)
    set(_EFF_VICTORIOS_REDUNDANCY_ALLOW_TMR ON)
    set(_EFF_VICTORIOS_REDUNDANCY_ALLOW_SIMPLEX ON)
else()
    message(FATAL_ERROR
        "Unknown VICTORIOS_RELIABILITY_PROFILE='${VICTORIOS_RELIABILITY_PROFILE}'. "
        "Expected one of: custom, performance, aging_ram, extreme_assurance.")
endif()

set(EDAC_COMPILE_DEFS "")
foreach(_edac_opt
    VICTORIOS_EDAC_ENABLE
    VICTORIOS_EDAC_ALLOW_STRICT_TRAP
    VICTORIOS_EDAC_ALLOW_REPLICA
    VICTORIOS_EDAC_ALLOW_BOOT_SCREEN
    VICTORIOS_EDAC_FAULT_INJECT
)
    if(_EFF_${_edac_opt})
        list(APPEND EDAC_COMPILE_DEFS "-D${_edac_opt}=1")
    else()
        list(APPEND EDAC_COMPILE_DEFS "-D${_edac_opt}=0")
    endif()
endforeach()

set(REDUNDANCY_COMPILE_DEFS "")
foreach(_red_opt
    VICTORIOS_REDUNDANCY_ENABLE
    VICTORIOS_REDUNDANCY_ALLOW_LOCKSTEP
    VICTORIOS_REDUNDANCY_ALLOW_TMR
    VICTORIOS_REDUNDANCY_ALLOW_SIMPLEX
)
    if(_EFF_${_red_opt})
        list(APPEND REDUNDANCY_COMPILE_DEFS "-D${_red_opt}=1")
    else()
        list(APPEND REDUNDANCY_COMPILE_DEFS "-D${_red_opt}=0")
    endif()
endforeach()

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
find_program(LLD_LINK NAMES lld-link lld-link-22 lld-link-19 HINTS /opt/homebrew/opt/lld/bin /opt/homebrew/opt/llvm/bin /usr/local/opt/lld/bin /usr/local/opt/llvm/bin REQUIRED)
find_program(LD_LLD NAMES ld.lld ld.lld-22 ld.lld-19 HINTS /opt/homebrew/opt/lld/bin /opt/homebrew/opt/llvm/bin /usr/local/opt/lld/bin /usr/local/opt/llvm/bin REQUIRED)
find_program(MKFS_EXT2 NAMES mkfs.ext2 PATHS /usr/sbin /sbin /opt/homebrew/opt/e2fsprogs/sbin /usr/local/opt/e2fsprogs/sbin REQUIRED)
find_program(MKFS_FAT_BIN NAMES mkfs.fat PATHS /usr/sbin /sbin /opt/homebrew/opt/dosfstools/sbin /usr/local/opt/dosfstools/sbin)
if(NOT MKFS_FAT_BIN)
    set(MKFS_FAT_BIN "mkfs.fat")
endif()

# ---------------------------------------------------------------------------
# Host Unit Tests (Tier 1 TDD)
# ---------------------------------------------------------------------------
add_executable(victorios_host_tests
    tests/host/AcpiIoApicTest.cpp
    tests/host/AhciBlockTest.cpp
    tests/host/BootBadRamTest.cpp
    tests/host/BootInfoTest.cpp
    tests/host/CapabilityTest.cpp
    tests/host/CmosRtcTest.cpp
    tests/host/CoreReadinessTest.cpp
    tests/host/CredentialsTest.cpp
    tests/host/CryptoAsymmetricTest.cpp
    tests/host/CryptoPqTest.cpp
    tests/host/CryptoSymmetricTest.cpp
    tests/host/CxxAbiLandingTest.cpp
    tests/host/DescriptorsTest.cpp
    tests/host/DynamicLinkTest.cpp
    tests/host/E1000NicTest.cpp
    tests/host/EdacTest.cpp
    tests/host/EntropyTest.cpp
    tests/host/AppManifestTest.cpp
    tests/host/AllocatorHardeningTest.cpp
    tests/host/BlkCryptoVolumeTest.cpp
    tests/host/CetPkuTest.cpp
    tests/host/CoreDomainSchedTest.cpp
    tests/host/DnssecResolverTest.cpp
    tests/host/ForwardSecureAuditTest.cpp
    tests/host/KaslrLayoutTest.cpp
    tests/host/ManifestConfineTest.cpp
    tests/host/MerkleVerityTest.cpp
    tests/host/NetFilterTest.cpp
    tests/host/NetSynCookieTest.cpp
    tests/host/NicShmRingTest.cpp
    tests/host/NtsClientTest.cpp
    tests/host/PledgePolicyTest.cpp
    tests/host/RedundancyTest.cpp
    tests/host/SecurityPostureTest.cpp
    tests/host/SimplexWorkerSupervisorTest.cpp
    tests/host/SshTransportAuthTest.cpp
    tests/host/Tls13EngineTest.cpp
    tests/host/VotedSecurityGateTest.cpp
    tests/host/WireGuardNoiseTest.cpp
    tests/host/X509DerVerifierTest.cpp
    tests/host/SocketCapPolicyTest.cpp
    tests/host/UnveilTableTest.cpp
    tests/host/VerifiedBootPolicyTest.cpp
    tests/host/VotedIpcProxyTest.cpp
    tests/host/VotedPosixProxyTest.cpp
    tests/host/VotedVfsProxyTest.cpp
    tests/host/Elf64Test.cpp
    tests/host/EndpointTest.cpp
    tests/host/ExecOpsTest.cpp
    tests/host/Ext2FsTest.cpp
    tests/host/FileLockTableTest.cpp
    tests/host/FtwOpsTest.cpp
    tests/host/IconvFenvTest.cpp
    tests/host/IommuVtdTest.cpp
    tests/host/PosixMqTableTest.cpp
    tests/host/SearchOpsTest.cpp
    tests/host/SpawnOpsTest.cpp
    tests/host/FreestandingTypesTest.cpp
    tests/host/KernelHeapTest.cpp
    tests/host/KernelRoScrubberTest.cpp
    tests/host/LibcAllocatorStdlibTest.cpp
    tests/host/LibcPhase1Test.cpp
    tests/host/LibcPhase4Test.cpp
    tests/host/LibcPhase5Test.cpp
    tests/host/LibcPosixTest.cpp
    tests/host/LibcStdioTest.cpp
    tests/host/LibcStringTest.cpp
    tests/host/XcuCoreTest.cpp
    tests/host/XcuParsersTest.cpp
    tests/host/LinkMapTest.cpp
    tests/host/LoaderOpsTest.cpp
    tests/host/LocalApicTest.cpp
    tests/host/MachineCheckTest.cpp
    tests/host/LoopbackSocketTest.cpp
    tests/host/NetProtocolsTest.cpp
    tests/host/NetStackTest.cpp
    tests/host/ObjectTableTest.cpp
    tests/host/OwnershipTest.cpp
    tests/host/PageTableTest.cpp
    tests/host/PciTest.cpp
    tests/host/PcieEcamTest.cpp
    tests/host/PhysicalAllocatorTest.cpp
    tests/host/IpcSyscallOpsTest.cpp
    tests/host/PipeTest.cpp
    tests/host/PosixCoreTest.cpp
    tests/host/ProcFsTest.cpp
    tests/host/PtyTest.cpp
    tests/host/SchedulerTest.cpp
    tests/host/FramebufferConsoleTest.cpp
    tests/host/Ps2KeyboardTest.cpp
    tests/host/SerialConsoleTest.cpp
    tests/host/Vt100TerminalTest.cpp
    tests/host/ServerLockTest.cpp
    tests/host/SignalSyscallOpsTest.cpp
    tests/host/SignalTest.cpp
    tests/host/SmpPrimitivesTest.cpp
    tests/host/SyscallTest.cpp
    tests/host/SyslogOpsTest.cpp
    tests/host/SysvIpcTest.cpp
    tests/host/TarArchiveTest.cpp
    tests/host/UserSpaceTest.cpp
    tests/host/UserStackTest.cpp
    tests/host/UsbHidBootTest.cpp
    tests/host/VdsoTest.cpp
    tests/host/VfsTest.cpp
    tests/host/IronDukeIpcAbiTest.cpp
    tests/host/IronDukeBridgeTest.cpp
    tests/host/MemoryPrimitivesTest.cpp
    tests/host/VmSyscallOpsTest.cpp
)
target_include_directories(victorios_host_tests PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_compile_options(victorios_host_tests PRIVATE -Wall -Wextra -Werror -Wpedantic)
target_link_libraries(victorios_host_tests PRIVATE GTest::gtest_main)

# ---------------------------------------------------------------------------
# Custom UEFI x86_64 Bootloader (BOOTX64.EFI)
# ---------------------------------------------------------------------------
set(UEFI_OBJ "${CMAKE_BINARY_DIR}/uefi_main.obj")
set(UEFI_PAGING_OBJ "${CMAKE_BINARY_DIR}/uefi_paging.obj")
set(UEFI_PRESCAN_OBJ "${CMAKE_BINARY_DIR}/uefi_prescan.obj")
set(UEFI_IRONDUKE_OBJ "${CMAKE_BINARY_DIR}/uefi_ironduke.obj")
set(UEFI_VERIFIED_BOOT_OBJ "${CMAKE_BINARY_DIR}/uefi_verified_boot.obj")
set(BOOTX64_EFI "${CMAKE_BINARY_DIR}/BOOTX64.EFI")
set(_UEFI_IRONDUKE_FLAGS "")
if(VICTORIOS_ENABLE_IRONDUKE)
    set(_UEFI_IRONDUKE_FLAGS -DVICTORIOS_ENABLE_IRONDUKE=1 -I "${VICTORIOS_IRONDUKE_INCLUDE_DIR}")
endif()

add_custom_command(
    OUTPUT "${UEFI_OBJ}"
    COMMAND "${CLANG_CXX}"
        --target=x86_64-unknown-windows
        -std=c++23
        -O2
        -ffreestanding
        -fno-exceptions
        -fno-rtti
        -fno-stack-protector
        -mno-stack-arg-probe
        -fshort-wchar
        -mno-red-zone
        -Wall -Wextra -Werror -Wpedantic -Wthread-safety
        -I "${CMAKE_SOURCE_DIR}/include"
        -I "${CMAKE_SOURCE_DIR}/boot/uefi"
        -c "${CMAKE_SOURCE_DIR}/boot/uefi/EfiMain.cpp"
        -o "${UEFI_OBJ}"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/boot/uefi/EfiMain.cpp"
        "${CMAKE_SOURCE_DIR}/boot/uefi/UefiTypes.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/boot/BootBadRam.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/boot/BootInfo.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/elf/Elf64.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/mm/PageTable.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/types/Freestanding.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/types/Ownership.hpp"
    COMMENT "Compiling x86_64 UEFI bootloader EfiMain.cpp"
    VERBATIM
)

add_custom_command(
    OUTPUT "${UEFI_PAGING_OBJ}"
    COMMAND "${CLANG_CXX}"
        --target=x86_64-unknown-windows
        -std=c++23
        -O2
        -ffreestanding
        -fno-exceptions
        -fno-rtti
        -fno-stack-protector
        -mno-stack-arg-probe
        -fshort-wchar
        -mno-red-zone
        -Wall -Wextra -Werror -Wpedantic -Wthread-safety
        -I "${CMAKE_SOURCE_DIR}/include"
        -I "${CMAKE_SOURCE_DIR}/boot/uefi"
        -c "${CMAKE_SOURCE_DIR}/boot/uefi/EfiPaging.cpp"
        -o "${UEFI_PAGING_OBJ}"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/boot/uefi/EfiPaging.cpp"
        "${CMAKE_SOURCE_DIR}/boot/uefi/UefiTypes.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/boot/BootBadRam.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/boot/BootInfo.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/elf/Elf64.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/mm/PageTable.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/types/Freestanding.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/types/Ownership.hpp"
    COMMENT "Compiling x86_64 UEFI bootloader EfiPaging.cpp"
    VERBATIM
)

add_custom_command(
    OUTPUT "${UEFI_PRESCAN_OBJ}"
    COMMAND "${CLANG_CXX}"
        --target=x86_64-unknown-windows
        -std=c++23
        -O2
        -ffreestanding
        -fno-exceptions
        -fno-rtti
        -fno-stack-protector
        -mno-stack-arg-probe
        -fshort-wchar
        -mno-red-zone
        -Wall -Wextra -Werror -Wpedantic -Wthread-safety
        ${EDAC_COMPILE_DEFS}
        -I "${CMAKE_SOURCE_DIR}/include"
        -I "${CMAKE_SOURCE_DIR}/boot/uefi"
        -c "${CMAKE_SOURCE_DIR}/boot/uefi/EfiPreScan.cpp"
        -o "${UEFI_PRESCAN_OBJ}"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/boot/uefi/EfiPreScan.cpp"
        "${CMAKE_SOURCE_DIR}/boot/uefi/UefiTypes.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/boot/BootBadRam.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/boot/BootInfo.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/types/Freestanding.hpp"
    COMMENT "Compiling x86_64 UEFI bootloader EfiPreScan.cpp"
    VERBATIM
)

add_custom_command(
    OUTPUT "${UEFI_IRONDUKE_OBJ}"
    COMMAND "${CLANG_CXX}"
        --target=x86_64-unknown-windows
        -std=c++23
        -O2
        -ffreestanding
        -fno-exceptions
        -fno-rtti
        -fno-stack-protector
        -mno-stack-arg-probe
        -fshort-wchar
        -mno-red-zone
        -Wall -Wextra -Werror -Wpedantic -Wthread-safety
        ${_UEFI_IRONDUKE_FLAGS}
        -I "${CMAKE_SOURCE_DIR}/include"
        -I "${CMAKE_SOURCE_DIR}/boot/uefi"
        -c "${CMAKE_SOURCE_DIR}/boot/uefi/EfiIronDukeBoot.cpp"
        -o "${UEFI_IRONDUKE_OBJ}"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/boot/uefi/EfiIronDukeBoot.cpp"
        "${CMAKE_SOURCE_DIR}/boot/uefi/UefiTypes.hpp"
    COMMENT "Compiling x86_64 UEFI bootloader EfiIronDukeBoot.cpp"
    VERBATIM
)

add_custom_command(
    OUTPUT "${UEFI_VERIFIED_BOOT_OBJ}"
    COMMAND "${CLANG_CXX}"
        --target=x86_64-unknown-windows
        -std=c++23
        -O2
        -ffreestanding
        -fno-exceptions
        -fno-rtti
        -fno-stack-protector
        -mno-stack-arg-probe
        -fshort-wchar
        -mno-red-zone
        -Wall -Wextra -Werror -Wpedantic -Wthread-safety
        ${POSTURE_COMPILE_DEFS}
        ${_UEFI_IRONDUKE_FLAGS}
        -I "${CMAKE_SOURCE_DIR}/include"
        -I "${CMAKE_SOURCE_DIR}/boot/uefi"
        -c "${CMAKE_SOURCE_DIR}/boot/uefi/EfiVerifiedBoot.cpp"
        -o "${UEFI_VERIFIED_BOOT_OBJ}"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/boot/uefi/EfiVerifiedBoot.cpp"
        "${CMAKE_SOURCE_DIR}/boot/uefi/UefiTypes.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/boot/VerifiedBootPolicy.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/sys/SecurityPosture.hpp"
    COMMENT "Compiling x86_64 UEFI bootloader EfiVerifiedBoot.cpp"
    VERBATIM
)

add_custom_command(
    OUTPUT "${BOOTX64_EFI}"
    COMMAND "${LLD_LINK}"
        /subsystem:efi_application
        /entry:efiMain
        /nodefaultlib
        /out:${BOOTX64_EFI}
        "${UEFI_OBJ}"
        "${UEFI_PAGING_OBJ}"
        "${UEFI_PRESCAN_OBJ}"
        "${UEFI_IRONDUKE_OBJ}"
        "${UEFI_VERIFIED_BOOT_OBJ}"
    DEPENDS "${UEFI_OBJ}" "${UEFI_PAGING_OBJ}" "${UEFI_PRESCAN_OBJ}" "${UEFI_IRONDUKE_OBJ}" "${UEFI_VERIFIED_BOOT_OBJ}"
    COMMENT "Linking BOOTX64.EFI"
    VERBATIM
)

add_custom_target(uefi_bootloader ALL DEPENDS "${BOOTX64_EFI}")

# ---------------------------------------------------------------------------
# Freestanding x86_64 Microkernel (kernel.elf)
# ---------------------------------------------------------------------------
set(KERNEL_START_OBJ "${CMAKE_BINARY_DIR}/kernel_start.o")
set(KERNEL_INT_OBJ "${CMAKE_BINARY_DIR}/kernel_interrupts.o")
set(KERNEL_CTX_OBJ "${CMAKE_BINARY_DIR}/kernel_context.o")
set(KERNEL_USER_OBJ "${CMAKE_BINARY_DIR}/kernel_userentry.o")
set(KERNEL_SYS_OBJ "${CMAKE_BINARY_DIR}/kernel_syscall.o")
set(KERNEL_SMOKE_OBJ "${CMAKE_BINARY_DIR}/kernel_usersmoke.o")
set(KERNEL_AP_TRAMP_OBJ "${CMAKE_BINARY_DIR}/kernel_ap_trampoline.o")
set(KERNEL_MEMOPS_OBJ "${CMAKE_BINARY_DIR}/kernel_memops.o")
set(KERNEL_CPP_UNITS
    KernelMain
    KernelBootServers
    KernelPlatformDevices
    KernelPlatformIrqRas
    KernelMm
    KernelMmSyscalls
    KernelEdac
    KernelEdacScrub
    KernelEdacBootRo
    KernelRedundancy
    KernelStandby
    KernelBlkStandby
    KernelVotedIpc
    KernelVotedIpcLifecycle
    KernelVotedVfs
    KernelVotedVfsOutbound
    KernelVotedVfsLifecycle
    KernelVotedPosix
    KernelVotedPosixReplay
    KernelVotedPosixLifecycle
    KernelFaultInject
    KernelSharedMm
    KernelSmp
    KernelSched
    KernelThreadLifecycle
    KernelIpc
    KernelFutex
    KernelSignal
    KernelTimerSignal
    KernelExec
    KernelSecureExec
    KernelPledge
    KernelSecurityAudit
    KernelFork
    KernelM6
    KernelM6Setup
    KernelSyscall
    KernelDeviceSyscall
    KernelIrq
)
set(KERNEL_CPP_OBJS "")
foreach(_unit ${KERNEL_CPP_UNITS})
    list(APPEND KERNEL_CPP_OBJS "${CMAKE_BINARY_DIR}/kernel_${_unit}.o")
endforeach()
set(KERNEL_ELF "${CMAKE_BINARY_DIR}/kernel.elf")

set(KERNEL_COMMON_FLAGS
    --target=x86_64-unknown-none-elf
    -O2
    -ffreestanding
    -nostdinc++
    -fno-exceptions
    -fno-rtti
    -fno-threadsafe-statics
    -fstack-protector-strong
    -mstack-protector-guard=global
    -mno-red-zone
    -mno-mmx
    -mno-sse
    -mno-sse2
    -mcmodel=kernel
    -Wall -Wextra -Werror -Wpedantic -Wthread-safety
    ${EDAC_COMPILE_DEFS}
    ${REDUNDANCY_COMPILE_DEFS}
    ${POSTURE_COMPILE_DEFS}
    -I "${CMAKE_SOURCE_DIR}/include"
)

add_custom_command(
    OUTPUT "${KERNEL_START_OBJ}"
    COMMAND "${CLANG_CXX}"
        --target=x86_64-unknown-none-elf
        -c "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/Start.S"
        -o "${KERNEL_START_OBJ}"
    DEPENDS "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/Start.S"
    COMMENT "Assembling kernel Start.S"
    VERBATIM
)

add_custom_command(
    OUTPUT "${KERNEL_INT_OBJ}"
    COMMAND "${CLANG_CXX}"
        --target=x86_64-unknown-none-elf
        -c "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/Interrupts.S"
        -o "${KERNEL_INT_OBJ}"
    DEPENDS "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/Interrupts.S"
    COMMENT "Assembling kernel Interrupts.S"
    VERBATIM
)

add_custom_command(
    OUTPUT "${KERNEL_CTX_OBJ}"
    COMMAND "${CLANG_CXX}"
        --target=x86_64-unknown-none-elf
        -c "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/ContextSwitch.S"
        -o "${KERNEL_CTX_OBJ}"
    DEPENDS "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/ContextSwitch.S"
    COMMENT "Assembling kernel ContextSwitch.S"
    VERBATIM
)

add_custom_command(
    OUTPUT "${KERNEL_USER_OBJ}"
    COMMAND "${CLANG_CXX}"
        --target=x86_64-unknown-none-elf
        -c "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/UserEntry.S"
        -o "${KERNEL_USER_OBJ}"
    DEPENDS "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/UserEntry.S"
    COMMENT "Assembling kernel UserEntry.S"
    VERBATIM
)

add_custom_command(
    OUTPUT "${KERNEL_SYS_OBJ}"
    COMMAND "${CLANG_CXX}"
        --target=x86_64-unknown-none-elf
        -c "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/Syscall.S"
        -o "${KERNEL_SYS_OBJ}"
    DEPENDS "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/Syscall.S"
    COMMENT "Assembling kernel Syscall.S"
    VERBATIM
)

add_custom_command(
    OUTPUT "${KERNEL_SMOKE_OBJ}"
    COMMAND "${CLANG_CXX}"
        --target=x86_64-unknown-none-elf
        -c "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/UserSmokeTest.S"
        -o "${KERNEL_SMOKE_OBJ}"
    DEPENDS "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/UserSmokeTest.S"
    COMMENT "Assembling kernel UserSmokeTest.S"
    VERBATIM
)

add_custom_command(
    OUTPUT "${KERNEL_AP_TRAMP_OBJ}"
    COMMAND "${CLANG_CXX}"
        --target=x86_64-unknown-none-elf
        -c "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/ApTrampoline.S"
        -o "${KERNEL_AP_TRAMP_OBJ}"
    DEPENDS "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/ApTrampoline.S"
    COMMENT "Assembling kernel ApTrampoline.S"
    VERBATIM
)

add_custom_command(
    OUTPUT "${KERNEL_MEMOPS_OBJ}"
    COMMAND "${CLANG_CXX}"
        -std=c++23
        ${KERNEL_COMMON_FLAGS}
        -fno-builtin
        -c "${CMAKE_SOURCE_DIR}/kernel/MemoryOps.cpp"
        -o "${KERNEL_MEMOPS_OBJ}"
    DEPENDS "${CMAKE_SOURCE_DIR}/kernel/MemoryOps.cpp"
    COMMENT "Compiling kernel MemoryOps.cpp"
    VERBATIM
)

set(KERNEL_HEADER_DEPENDS
    "${CMAKE_SOURCE_DIR}/kernel/KernelBackends.hpp"
    "${CMAKE_SOURCE_DIR}/kernel/KernelInternal.hpp"
    "${CMAKE_SOURCE_DIR}/kernel/KernelDeclarations.hpp"
    "${CMAKE_SOURCE_DIR}/kernel/KernelPlatformDevices.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/abi/Syscall.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/abi/Vdso.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/arch/x86_64/Descriptors.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/arch/x86_64/MachineCheck.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/boot/BootBadRam.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/boot/BootInfo.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/AuxVector.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/DynamicSection.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/Elf64.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/ExecOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/RelocateOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/UserStack.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/fs/TarArchive.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/hal/AcpiMadt.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/hal/AhciBlock.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/hal/CmosRtc.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/hal/E1000Nic.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/hal/IoApic.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/hal/IommuVtd.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/hal/LocalApic.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/hal/Pci.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/hal/PcieEcam.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/hal/PortIo.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/hal/SerialConsole.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/hal/UsbHidBoot.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/ipc/CNode.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/ipc/Capability.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/ipc/Endpoint.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/ipc/ObjectTable.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/ipc/PlatformProtocol.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/ipc/ServiceProtocol.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/ipc/SyscallOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/EdacCodecs.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/EdacConfig.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/EdacPageTracker.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/EdacStepState.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/KernelHeap.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/KernelRoScrubber.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/Layout.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/PageTable.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/PhysicalAllocator.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/SharedRegion.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/UserSpace.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/VmSyscallOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/Zeroize.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sched/Scheduler.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sched/Thread.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/smp/SpinLock.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/smp/TlbShootdown.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/Credentials.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/PollBatchOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/DispatchGuards.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/Entropy.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/InitSupervision.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/RedundancyConfig.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/RedundancyGroup.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/RedundancyVoter.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/SignalState.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/SignalSyscallOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/StandbyFailover.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/VotedIpcProxy.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/VotedPosixProxy.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/VotedVfsProxy.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/types/Freestanding.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/types/Ownership.hpp"
)

foreach(_unit ${KERNEL_CPP_UNITS})
    add_custom_command(
        OUTPUT "${CMAKE_BINARY_DIR}/kernel_${_unit}.o"
        COMMAND "${CLANG_CXX}"
            -std=c++23
            ${KERNEL_COMMON_FLAGS}
            -flto
            -c "${CMAKE_SOURCE_DIR}/kernel/${_unit}.cpp"
            -o "${CMAKE_BINARY_DIR}/kernel_${_unit}.o"
        DEPENDS
            "${CMAKE_SOURCE_DIR}/kernel/${_unit}.cpp"
            ${KERNEL_HEADER_DEPENDS}
        COMMENT "Compiling kernel ${_unit}.cpp"
        VERBATIM
    )
endforeach()

add_custom_command(
    OUTPUT "${KERNEL_ELF}"
    COMMAND "${LD_LLD}"
        -nostdlib
        --lto-O2
        -z max-page-size=0x1000
        -T "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/linker.ld"
        -o "${KERNEL_ELF}"
        "${KERNEL_START_OBJ}"
        "${KERNEL_INT_OBJ}"
        "${KERNEL_CTX_OBJ}"
        "${KERNEL_USER_OBJ}"
        "${KERNEL_SYS_OBJ}"
        "${KERNEL_SMOKE_OBJ}"
        "${KERNEL_AP_TRAMP_OBJ}"
        "${KERNEL_MEMOPS_OBJ}"
        ${KERNEL_CPP_OBJS}
    DEPENDS
        "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/linker.ld"
        "${KERNEL_START_OBJ}"
        "${KERNEL_INT_OBJ}"
        "${KERNEL_CTX_OBJ}"
        "${KERNEL_USER_OBJ}"
        "${KERNEL_SYS_OBJ}"
        "${KERNEL_SMOKE_OBJ}"
        "${KERNEL_AP_TRAMP_OBJ}"
        "${KERNEL_MEMOPS_OBJ}"
        ${KERNEL_CPP_OBJS}
    COMMENT "Linking microkernel kernel.elf"
    VERBATIM
)

add_custom_target(microkernel ALL DEPENDS "${KERNEL_ELF}")

# ---------------------------------------------------------------------------
# Freestanding Ring-3 Userspace ELFs (init.elf, client.elf)
# ---------------------------------------------------------------------------
set(USER_INIT_OBJ "${CMAKE_BINARY_DIR}/user_init.o")
set(USER_CLIENT_OBJ "${CMAKE_BINARY_DIR}/user_client.o")
set(INIT_ELF "${CMAKE_BINARY_DIR}/init.elf")
set(CLIENT_ELF "${CMAKE_BINARY_DIR}/client.elf")

set(USER_COMMON_FLAGS
    --target=x86_64-unknown-none-elf
    -std=c++23
    -O2
    -ffreestanding
    -nostdinc++
    -fno-exceptions
    -fno-rtti
    -fstack-protector-strong
    -mno-red-zone
    -mno-mmx
    -mno-sse
    -mno-sse2
    -fPIE
    -Wall -Wextra -Werror -Wpedantic -Wthread-safety
    -I "${CMAKE_SOURCE_DIR}/include"
    -I "${CMAKE_SOURCE_DIR}/userspace/lib"
    -I "${CMAKE_SOURCE_DIR}/userspace/drivers/storage/intel/c610_ahci/include"
    -I "${CMAKE_SOURCE_DIR}/userspace/drivers/net/intel/i210/include"
    -I "${CMAKE_SOURCE_DIR}/userspace/drivers/smbus/intel/i801/include"
    -I "${CMAKE_SOURCE_DIR}/userspace/drivers/usb/generic/xhci/include"
    -I "${CMAKE_SOURCE_DIR}/userspace/drivers/usb/generic/ehci/include"
    -I "${CMAKE_SOURCE_DIR}/userspace/drivers/audio/generic/hda/include"
    -I "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/nvidia/gk107gl/include"
    -I "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/amd/ellesmere/include"
    -I "${CMAKE_SOURCE_DIR}/userspace/drivers/ras/intel/xeon_iio_ras/include"
    -I "${CMAKE_SOURCE_DIR}/userspace/drivers/ras/intel/xeon_imc_edac/include"
    -I "${CMAKE_SOURCE_DIR}/userspace/drivers/ras/intel/xeon_pcu_ras/include"
)
if(VICTORIOS_ENABLE_IRONDUKE)
    list(APPEND USER_COMMON_FLAGS
        -DVICTORIOS_ENABLE_IRONDUKE=1
        -I "${VICTORIOS_IRONDUKE_INCLUDE_DIR}"
    )
endif()

add_custom_command(
    OUTPUT "${USER_INIT_OBJ}"
    COMMAND "${CLANG_CXX}"
        ${USER_COMMON_FLAGS}
        -c "${CMAKE_SOURCE_DIR}/userspace/init/InitMain.cpp"
        -o "${USER_INIT_OBJ}"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/userspace/init/InitMain.cpp"
        "${CMAKE_SOURCE_DIR}/userspace/lib/SyscallStubs.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/abi/Syscall.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/elf/DynamicSection.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/elf/Elf64.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/elf/RelocateOps.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/ipc/CNode.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/ipc/Capability.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/ipc/Endpoint.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/mm/Layout.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/mm/PageTable.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/mm/UserSpace.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/sched/Scheduler.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/sched/Thread.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/sys/DispatchGuards.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/sys/InitSupervision.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/types/Freestanding.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/types/Ownership.hpp"
    COMMENT "Compiling Ring-3 init server InitMain.cpp"
    VERBATIM
)

add_custom_command(
    OUTPUT "${INIT_ELF}"
    COMMAND "${LD_LLD}"
        -nostdlib
        -pie
        --no-dynamic-linker
        -Bsymbolic
        -z max-page-size=0x1000
        -z separate-code
        -z relro -z now
        -e initServerEntry
        -o "${INIT_ELF}"
        "${USER_INIT_OBJ}"
    DEPENDS "${USER_INIT_OBJ}"
    COMMENT "Linking Ring-3 init.elf"
    VERBATIM
)

add_custom_command(
    OUTPUT "${USER_CLIENT_OBJ}"
    COMMAND "${CLANG_CXX}"
        ${USER_COMMON_FLAGS}
        -c "${CMAKE_SOURCE_DIR}/tests/userland/ClientMain.cpp"
        -o "${USER_CLIENT_OBJ}"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/tests/userland/ClientMain.cpp"
        "${CMAKE_SOURCE_DIR}/userspace/lib/SyscallStubs.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/abi/Syscall.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/elf/DynamicSection.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/elf/Elf64.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/elf/RelocateOps.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/ipc/CNode.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/ipc/Capability.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/ipc/Endpoint.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/mm/Layout.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/mm/PageTable.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/mm/UserSpace.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/sched/Scheduler.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/sched/Thread.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/sys/DispatchGuards.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/types/Freestanding.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/types/Ownership.hpp"
    COMMENT "Compiling Ring-3 client test ClientMain.cpp"
    VERBATIM
)

add_custom_command(
    OUTPUT "${CLIENT_ELF}"
    COMMAND "${LD_LLD}"
        -nostdlib
        -pie
        --no-dynamic-linker
        -Bsymbolic
        -z max-page-size=0x1000
        -z separate-code
        -z relro -z now
        -e ipcClientEntry
        -o "${CLIENT_ELF}"
        "${USER_CLIENT_OBJ}"
    DEPENDS "${USER_CLIENT_OBJ}"
    COMMENT "Linking Ring-3 client.elf"
    VERBATIM
)

add_custom_target(userspace_modules ALL DEPENDS "${INIT_ELF}" "${CLIENT_ELF}")

# ---------------------------------------------------------------------------
# Milestone 5 Userspace ELFs (drv.elf, vfs.elf, posix.elf, m5client.elf) and ramdisk.tar
# ---------------------------------------------------------------------------
set(USER_MEMOPS_OBJ "${CMAKE_BINARY_DIR}/user_memops.o")

add_custom_command(
    OUTPUT "${USER_MEMOPS_OBJ}"
    COMMAND "${CLANG_CXX}"
        ${USER_COMMON_FLAGS}
        -fno-builtin
        -c "${CMAKE_SOURCE_DIR}/userspace/lib/MemoryOps.cpp"
        -o "${USER_MEMOPS_OBJ}"
    DEPENDS "${CMAKE_SOURCE_DIR}/userspace/lib/MemoryOps.cpp"
    COMMENT "Compiling Ring-3 MemoryOps.cpp"
    VERBATIM
)

function(add_user_elf TARGET_VAR OUT_PATH ENTRY_SYM SRC_PATH)
    set(ALL_ITEMS "${SRC_PATH}" ${ARGN})
    set(EXTRA_HDRS "")
    set(CPP_SRCS "")
    foreach(ITEM IN LISTS ALL_ITEMS)
        if(ITEM MATCHES "\\.hpp$")
            list(APPEND EXTRA_HDRS "${ITEM}")
        else()
            list(APPEND CPP_SRCS "${ITEM}")
        endif()
    endforeach()
    set(ALL_OBJS "")
    set(SRC_IDX 0)
    foreach(CUR_SRC IN LISTS CPP_SRCS)
        if(SRC_IDX EQUAL 0)
            set(OBJ_PATH "${CMAKE_BINARY_DIR}/user_${TARGET_VAR}.o")
        else()
            get_filename_component(SRC_STEM "${CUR_SRC}" NAME_WE)
            set(OBJ_PATH "${CMAKE_BINARY_DIR}/user_${TARGET_VAR}_${SRC_STEM}.o")
        endif()
        math(EXPR SRC_IDX "${SRC_IDX} + 1")
        add_custom_command(
            OUTPUT "${OBJ_PATH}"
            COMMAND "${CLANG_CXX}"
                ${USER_COMMON_FLAGS}
                -flto
                -c "${CUR_SRC}"
                -o "${OBJ_PATH}"
            DEPENDS
                "${CUR_SRC}"
                ${EXTRA_HDRS}
                "${CMAKE_SOURCE_DIR}/userspace/lib/SyscallStubs.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/abi/Syscall.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/abi/Vdso.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/elf/DynamicSection.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/elf/Elf64.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/elf/RelocateOps.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/fs/Ext2Fs.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/fs/Pipe.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/fs/TarArchive.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/fs/VfsCore.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/hal/AhciBlock.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/hal/CmosRtc.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/hal/E1000Nic.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/hal/LocalApic.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/hal/PortIo.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/hal/UsbHidBoot.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/ipc/CNode.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/ipc/Capability.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/ipc/Endpoint.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/ipc/PlatformProtocol.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/ipc/ServiceProtocol.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/mm/Layout.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/mm/PageTable.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/mm/UserSpace.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/net/NetProtocols.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/net/NetStack.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/net/ScmRightsOps.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/sched/Scheduler.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/sched/Thread.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/sys/Credentials.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/PollBatchOps.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/sys/DispatchGuards.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/sys/Entropy.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/sys/FdTable.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/sys/FileLockTable.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/sys/LoopbackSocket.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/sys/PosixMqTable.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/sys/ProcFs.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/sys/ProcessTable.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/sys/Pty.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/sys/ServerLock.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/sys/SysvIpc.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/types/Freestanding.hpp"
                "${CMAKE_SOURCE_DIR}/include/victorios/types/Ownership.hpp"
            COMMENT "Compiling Ring-3 ${TARGET_VAR} (${CUR_SRC})"
            VERBATIM
        )
        list(APPEND ALL_OBJS "${OBJ_PATH}")
    endforeach()
    add_custom_command(
        OUTPUT "${OUT_PATH}"
        COMMAND "${LD_LLD}"
            -nostdlib
            -pie
            --no-dynamic-linker
            -Bsymbolic
            --lto-O2
            -z max-page-size=0x1000
            -z separate-code
            -z relro -z now
            -e "${ENTRY_SYM}"
            -o "${OUT_PATH}"
            ${ALL_OBJS}
            "${USER_MEMOPS_OBJ}"
        DEPENDS ${ALL_OBJS} "${USER_MEMOPS_OBJ}"
        COMMENT "Linking Ring-3 ${OUT_PATH}"
        VERBATIM
    )
endfunction()

set(DRV_ELF "${CMAKE_BINARY_DIR}/drv.elf")
set(BLK_ELF "${CMAKE_BINARY_DIR}/blk.elf")
set(VFS_ELF "${CMAKE_BINARY_DIR}/vfs.elf")
set(NET_ELF "${CMAKE_BINARY_DIR}/net.elf")
set(NICDRV_ELF "${CMAKE_BINARY_DIR}/nicdrv.elf")
set(TLSD_ELF "${CMAKE_BINARY_DIR}/tlsd.elf")
set(SSHD_ELF "${CMAKE_BINARY_DIR}/sshd.elf")
set(WG_ELF "${CMAKE_BINARY_DIR}/wg.elf")
set(POSIX_ELF "${CMAKE_BINARY_DIR}/posix.elf")
set(M5CLIENT_ELF "${CMAKE_BINARY_DIR}/m5client.elf")
set(RAMDISK_TAR "${CMAKE_BINARY_DIR}/ramdisk.tar")

add_user_elf(drv "${DRV_ELF}" driverServerEntry
    "${CMAKE_SOURCE_DIR}/userspace/drv/DriverMain.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drv/DriverFbInput.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drv/DriverPlatformDevices.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drv/DriverPlatformRuntime.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drv/DriverRasUsbAudioGpu.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drv/DriverBosunOverlay.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drv/DriverInternal.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drv/DriverPlatformRuntime.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/smbus/intel/i801/src/I801Types.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Types.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Driver.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/usb/generic/xhci/src/XhciTypes.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciTypes.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciDriver.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/usb/generic/ehci/src/EhciTypes.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciTypes.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciDriver.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/audio/generic/hda/src/HdaTypes.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaTypes.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaDriver.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaPcm.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/ras/intel/xeon_iio_ras/src/XeonIioRasTypes.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/ras/intel/xeon_iio_ras/include/ras/intel/xeon_iio_ras/XeonIioRasTypes.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/ras/intel/xeon_iio_ras/include/ras/intel/xeon_iio_ras/XeonIioRasDriver.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/ras/intel/xeon_imc_edac/src/XeonImcEdacTypes.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/ras/intel/xeon_imc_edac/include/ras/intel/xeon_imc_edac/XeonImcEdacTypes.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/ras/intel/xeon_imc_edac/include/ras/intel/xeon_imc_edac/XeonImcEdacDriver.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/ras/intel/xeon_pcu_ras/src/XeonPcuRasTypes.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/ras/intel/xeon_pcu_ras/include/ras/intel/xeon_pcu_ras/XeonPcuRasTypes.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/ras/intel/xeon_pcu_ras/include/ras/intel/xeon_pcu_ras/XeonPcuRasDriver.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/nvidia/gk107gl/src/Gk107glTypes.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/nvidia/gk107gl/src/Gk107glMm.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glTypes.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glVbios.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glMm.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glChannels.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glFifo.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glDisplay.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glOpenClBridge.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glDriver.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/amd/ellesmere/src/EllesmereTypes.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/amd/ellesmere/src/EllesmereMm.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereTypes.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereVbios.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereMm.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereRings.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereDisplay.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereOpenClBridge.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereDriver.hpp"
)
add_user_elf(blk "${BLK_ELF}" blkServerEntry
    "${CMAKE_SOURCE_DIR}/userspace/blk/BlkMain.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/storage/intel/c610_ahci/src/C610AhciTypes.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciTypes.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciDriver.hpp"
)
add_user_elf(vfs "${VFS_ELF}" vfsServerEntry
    "${CMAKE_SOURCE_DIR}/userspace/vfs/VfsMain.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/vfs/VfsIpcBlockDevice.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/vfs/VfsIpcHandlers.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/vfs/VfsDevFbInput.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/vfs/VfsMountProvider.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/vfs/VfsUnveilOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/vfs/VfsIronDukeMount.cpp"
)
set(IRONDUKE_ELF "${CMAKE_BINARY_DIR}/ironduke.elf")
if(VICTORIOS_ENABLE_IRONDUKE)
    add_user_elf(ironduke "${IRONDUKE_ELF}" ironDukeServerEntry
        "${CMAKE_SOURCE_DIR}/userspace/ironduke/IronDukeMain.cpp"
        "${CMAKE_SOURCE_DIR}/userspace/ironduke/IronDukeBlkTransport.cpp"
        "${CMAKE_SOURCE_DIR}/userspace/ironduke/IronDukeDispatch.cpp"
        "${CMAKE_SOURCE_DIR}/userspace/ironduke/IronDukeBlkTransport.hpp"
        "${CMAKE_SOURCE_DIR}/userspace/ironduke/IronDukeDispatch.hpp"
    )
endif()
add_user_elf(net "${NET_ELF}" netServerEntry
    "${CMAKE_SOURCE_DIR}/userspace/net/NetMain.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/net/NetSocketCapOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/net/intel/i210/src/I210Types.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/net/intel/i210/include/net/intel/i210/I210Types.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/drivers/net/intel/i210/include/net/intel/i210/I210Driver.hpp"
)
add_user_elf(nicdrv "${NICDRV_ELF}" nicDrvServerEntry
    "${CMAKE_SOURCE_DIR}/userspace/nicdrv/NicDrvMain.cpp"
)
add_user_elf(tlsd "${TLSD_ELF}" tlsdServerEntry
    "${CMAKE_SOURCE_DIR}/userspace/tlsd/TlsKeyBrokerMain.cpp"
)
add_user_elf(sshd "${SSHD_ELF}" sshdServerEntry
    "${CMAKE_SOURCE_DIR}/userspace/sshd/SshdMain.cpp"
)
add_user_elf(wg "${WG_ELF}" wgServerEntry
    "${CMAKE_SOURCE_DIR}/userspace/wg/WgMain.cpp"
)
add_user_elf(posix "${POSIX_ELF}" posixServerEntry
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixMain.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixHelpers.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixFdOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixFsOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixProcOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixPipePtyOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixNetOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixScmOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixDevFbInput.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixMountOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixIpcOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixProcFsOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixPollLockOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixPollBatchOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixPathStatOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixSandboxSpawnOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixWaitSignalOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixInternal.hpp"
)
add_user_elf(m5client "${M5CLIENT_ELF}" m5ClientEntry "${CMAKE_SOURCE_DIR}/tests/userland/M5ClientMain.cpp")

set(HELLO_LIBC_ELF "${CMAKE_BINARY_DIR}/hello_libc.elf")
set(XCU_ELF "${CMAKE_BINARY_DIR}/xcu.elf")

# ---------------------------------------------------------------------------
# In-Tree Freestanding C++23 libc
# ---------------------------------------------------------------------------
find_program(LLVM_AR NAMES llvm-ar ar HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin /usr/bin REQUIRED)
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    set(CLANG_C "${CMAKE_C_COMPILER}")
else()
    find_program(CLANG_C NAMES clang HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin /usr/bin REQUIRED)
endif()
execute_process(
    COMMAND "${CLANG_CXX}" -print-resource-dir
    OUTPUT_VARIABLE CLANG_RESOURCE_DIR
    OUTPUT_STRIP_TRAILING_WHITESPACE
)

set(LIBC_OUT_DIR "${CMAKE_BINARY_DIR}/libc")
file(MAKE_DIRECTORY "${LIBC_OUT_DIR}")

set(NATIVE_CRT0_O "${LIBC_OUT_DIR}/crt0.o")
set(NATIVE_CRTI_O "${LIBC_OUT_DIR}/crti.o")
set(NATIVE_CRTN_O "${LIBC_OUT_DIR}/crtn.o")
set(NATIVE_SIGRESTORER_O "${LIBC_OUT_DIR}/sigrestorer.o")
set(NATIVE_THREAD_ENTRY_O "${LIBC_OUT_DIR}/thread_entry.o")
set(NATIVE_SETJMP_O "${LIBC_OUT_DIR}/setjmp.o")
set(NATIVE_IPC_CLIENT_O "${LIBC_OUT_DIR}/ipc_client.o")
set(NATIVE_CRT_ENTRY_O "${LIBC_OUT_DIR}/crt_entry.o")
set(NATIVE_CRT_RUNTIME_O "${LIBC_OUT_DIR}/crt_runtime.o")
set(NATIVE_STRING_O "${LIBC_OUT_DIR}/string.o")
set(NATIVE_MALLOC_O "${LIBC_OUT_DIR}/malloc.o")
set(NATIVE_STDLIB_O "${LIBC_OUT_DIR}/stdlib.o")
set(NATIVE_STDIO_O "${LIBC_OUT_DIR}/stdio.o")
set(NATIVE_STDIO_FMT_O "${LIBC_OUT_DIR}/stdio_fmt.o")
set(NATIVE_POSIX_FS_O "${LIBC_OUT_DIR}/posix_fs.o")
set(NATIVE_POSIX_FS_STAT_O "${LIBC_OUT_DIR}/posix_fs_stat.o")
set(NATIVE_POSIX_FS_DIR_O "${LIBC_OUT_DIR}/posix_fs_dir.o")
set(NATIVE_POSIX_FS_POLL_O "${LIBC_OUT_DIR}/posix_fs_poll.o")
set(NATIVE_POSIX_FS_GLOB_O "${LIBC_OUT_DIR}/posix_fs_glob.o")
set(NATIVE_POSIX_POLL_SELECT_O "${LIBC_OUT_DIR}/posix_poll_select.o")
set(NATIVE_POSIX_PROCESS_O "${LIBC_OUT_DIR}/posix_process.o")
set(NATIVE_POSIX_PROCESS_IDS_O "${LIBC_OUT_DIR}/posix_process_ids.o")
set(NATIVE_POSIX_PROCESS_SYS_O "${LIBC_OUT_DIR}/posix_process_sys.o")
set(NATIVE_POSIX_SIGNAL_O "${LIBC_OUT_DIR}/posix_signal.o")
set(NATIVE_POSIX_SIGNAL_SET_O "${LIBC_OUT_DIR}/posix_signal_set.o")
set(NATIVE_POSIX_TTYPTY_O "${LIBC_OUT_DIR}/posix_ttypty.o")
set(NATIVE_POSIX_TIMESYSV_O "${LIBC_OUT_DIR}/posix_timesysv.o")
set(NATIVE_POSIX_CALTIME_O "${LIBC_OUT_DIR}/posix_caltime.o")
set(NATIVE_POSIX_SYSVIPC_O "${LIBC_OUT_DIR}/posix_sysvipc.o")
set(NATIVE_POSIX_UTILS_O "${LIBC_OUT_DIR}/posix_utils.o")
set(NATIVE_POSIX_PASSWD_O "${LIBC_OUT_DIR}/posix_passwd.o")
set(NATIVE_NET_SOCKET_O "${LIBC_OUT_DIR}/net_socket.o")
set(NATIVE_NET_SOCKET_IO_O "${LIBC_OUT_DIR}/net_socket_io.o")
set(NATIVE_NET_RESOLVER_O "${LIBC_OUT_DIR}/net_resolver.o")
set(NATIVE_NET_HOSTDB_O "${LIBC_OUT_DIR}/net_hostdb.o")
set(NATIVE_THREAD_PTHREAD_O "${LIBC_OUT_DIR}/thread_pthread.o")
set(NATIVE_THREAD_MUTEX_O "${LIBC_OUT_DIR}/thread_mutex.o")
set(NATIVE_THREAD_RW_O "${LIBC_OUT_DIR}/thread_rw.o")
set(NATIVE_THREAD_SEM_O "${LIBC_OUT_DIR}/thread_sem.o")
set(NATIVE_THREAD_AIO_O "${LIBC_OUT_DIR}/thread_aio.o")
set(NATIVE_LOCALE_O "${LIBC_OUT_DIR}/locale.o")
set(NATIVE_LOCALE_CAT_O "${LIBC_OUT_DIR}/locale_cat.o")
set(NATIVE_LOCALE_WCHAR_O "${LIBC_OUT_DIR}/locale_wchar.o")
set(NATIVE_LOCALE_ICONV_O "${LIBC_OUT_DIR}/locale_iconv.o")
set(NATIVE_MATH_O "${LIBC_OUT_DIR}/math.o")
set(NATIVE_MATH_EXPLOG_O "${LIBC_OUT_DIR}/math_explog.o")
set(NATIVE_MATH_TRIG_O "${LIBC_OUT_DIR}/math_trig.o")
set(NATIVE_MATH_HYP_O "${LIBC_OUT_DIR}/math_hyp.o")
set(NATIVE_MATH_FLT_O "${LIBC_OUT_DIR}/math_flt.o")
set(NATIVE_MATH_LDBL_O "${LIBC_OUT_DIR}/math_ldbl.o")
set(NATIVE_MATH_CMPLX_O "${LIBC_OUT_DIR}/math_cmplx.o")
set(NATIVE_MATH_FENV_O "${LIBC_OUT_DIR}/math_fenv.o")
set(NATIVE_POSIX_MQ_O "${LIBC_OUT_DIR}/posix_mq.o")
set(NATIVE_POSIX_MQ_TIMED_O "${LIBC_OUT_DIR}/posix_mq_timed.o")
set(NATIVE_POSIX_MNTENT_O "${LIBC_OUT_DIR}/posix_mntent.o")
set(NATIVE_POSIX_SPAWN_O "${LIBC_OUT_DIR}/posix_spawn.o")
set(NATIVE_POSIX_SEARCH_O "${LIBC_OUT_DIR}/posix_search.o")
set(NATIVE_POSIX_FTW_O "${LIBC_OUT_DIR}/posix_ftw.o")
set(NATIVE_POSIX_WORDEXP_O "${LIBC_OUT_DIR}/posix_wordexp.o")
set(NATIVE_POSIX_MISC_O "${LIBC_OUT_DIR}/posix_misc.o")
set(NATIVE_POSIX_SYSLOG_O "${LIBC_OUT_DIR}/posix_syslog.o")
set(NATIVE_LOADER_PHDR_O "${LIBC_OUT_DIR}/loader_phdr.o")
set(NATIVE_LIBC_A "${LIBC_OUT_DIR}/libc.a")
set(NATIVE_LIBM_A "${LIBC_OUT_DIR}/libm.a")
set(NATIVE_LIBC_SMOKE_O "${LIBC_OUT_DIR}/native_libc_smoke.o")
set(NATIVE_LIBC_SMOKE_ELF "${CMAKE_BINARY_DIR}/native_libc_smoke.elf")

set(LIBC_ASM_FLAGS
    --target=x86_64-unknown-none-elf
    -c
)

set(LIBC_CXX_FLAGS
    --target=x86_64-unknown-none-elf
    -std=c++23
    -O2
    -ffreestanding
    -nostdinc++
    -fno-exceptions
    -fno-rtti
    -fstack-protector-strong
    -mno-red-zone
    -fno-pie
    -fno-pic
    -ffunction-sections
    -fdata-sections
    -nostdlibinc
    -Wall -Wextra -Werror -Wpedantic -Wthread-safety
    -I "${CMAKE_SOURCE_DIR}/libc/include"
    -I "${CMAKE_SOURCE_DIR}/include"
    -isystem "${CLANG_RESOURCE_DIR}/include"
)

function(add_libc_asm OUT_OBJ SRC_FILE)
    add_custom_command(
        OUTPUT "${OUT_OBJ}"
        COMMAND "${CLANG_C}" ${LIBC_ASM_FLAGS} "${SRC_FILE}" -o "${OUT_OBJ}"
        DEPENDS "${SRC_FILE}"
        COMMENT "Assembling in-tree libc ${SRC_FILE}"
        VERBATIM
    )
endfunction()

set(LIBC_PUBLIC_HEADERS
    "${CMAKE_SOURCE_DIR}/include/victorios/abi/Syscall.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/abi/Vdso.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/AuxVector.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/DynamicSection.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/Elf64.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/LinkMap.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/LoaderOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/PhdrWalkOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/RelocateOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/SymbolHash.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/TlsOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/ipc/CNode.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/ipc/Capability.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/ipc/Endpoint.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/ipc/ServiceProtocol.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/Allocator.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/FenvOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/FtwOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/IconvOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/LocaleOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/MadviseOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/MathOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/PatternOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/PrintfScanf.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/Runtime.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/SearchOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/SignalOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/SpawnOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/StdioCore.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/StdlibOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/StringOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/SyncOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/SyslogOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/ThreadAtExit.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/TimeAndPath.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/libc/WordexpOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/Layout.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/PageTable.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/UserSpace.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/net/NetProtocols.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/net/NetStack.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/net/ScmRightsOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sched/Scheduler.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sched/Thread.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/Credentials.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/PollBatchOps.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/DispatchGuards.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/Entropy.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/PosixMqTable.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/SignalState.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/types/Freestanding.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/types/Ownership.hpp"
    "${CMAKE_SOURCE_DIR}/libc/include/stdlib.h"
    "${CMAKE_SOURCE_DIR}/libc/include/unistd.h"
    "${CMAKE_SOURCE_DIR}/libc/include/bits/confname.h"
    "${CMAKE_SOURCE_DIR}/libc/include/dlfcn.h"
    "${CMAKE_SOURCE_DIR}/libc/include/elf.h"
    "${CMAKE_SOURCE_DIR}/libc/include/link.h"
    "${CMAKE_SOURCE_DIR}/libc/include/sys/socket.h"
    "${CMAKE_SOURCE_DIR}/libc/include/sys/fb.h"
    "${CMAKE_SOURCE_DIR}/libc/include/sys/input.h"
    "${CMAKE_SOURCE_DIR}/libc/include/sys/mount.h"
    "${CMAKE_SOURCE_DIR}/libc/src/ipc/IpcClient.hpp"
)

function(add_libc_cxx OUT_OBJ SRC_FILE)
    add_custom_command(
        OUTPUT "${OUT_OBJ}"
        COMMAND "${CLANG_CXX}" ${LIBC_CXX_FLAGS} -c "${SRC_FILE}" -o "${OUT_OBJ}"
        DEPENDS
            "${SRC_FILE}"
            ${LIBC_PUBLIC_HEADERS}
        COMMENT "Compiling in-tree libc ${SRC_FILE}"
        VERBATIM
    )
endfunction()

add_libc_asm("${NATIVE_CRT0_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/crt0.S")
add_libc_asm("${NATIVE_CRTI_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/crti.S")
add_libc_asm("${NATIVE_CRTN_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/crtn.S")
add_libc_asm("${NATIVE_SIGRESTORER_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/sigrestorer.S")
add_libc_asm("${NATIVE_THREAD_ENTRY_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/thread_entry.S")
add_libc_asm("${NATIVE_SETJMP_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/setjmp.S")

add_libc_cxx("${NATIVE_IPC_CLIENT_O}" "${CMAKE_SOURCE_DIR}/libc/src/ipc/IpcClient.cpp")
add_libc_cxx("${NATIVE_CRT_ENTRY_O}" "${CMAKE_SOURCE_DIR}/libc/src/crt/Entry.cpp")
add_libc_cxx("${NATIVE_CRT_RUNTIME_O}" "${CMAKE_SOURCE_DIR}/libc/src/crt/Runtime.cpp")
add_custom_command(
    OUTPUT "${NATIVE_STRING_O}"
    COMMAND "${CLANG_CXX}" ${LIBC_CXX_FLAGS} -fno-builtin -c "${CMAKE_SOURCE_DIR}/libc/src/string/String.cpp" -o "${NATIVE_STRING_O}"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/libc/src/string/String.cpp"
        ${LIBC_PUBLIC_HEADERS}
    COMMENT "Compiling in-tree libc ${CMAKE_SOURCE_DIR}/libc/src/string/String.cpp"
    VERBATIM
)
add_libc_cxx("${NATIVE_MALLOC_O}" "${CMAKE_SOURCE_DIR}/libc/src/stdlib/Malloc.cpp")
add_libc_cxx("${NATIVE_STDLIB_O}" "${CMAKE_SOURCE_DIR}/libc/src/stdlib/Stdlib.cpp")
add_libc_cxx("${NATIVE_STDIO_O}" "${CMAKE_SOURCE_DIR}/libc/src/stdio/Stdio.cpp")
add_libc_cxx("${NATIVE_STDIO_FMT_O}" "${CMAKE_SOURCE_DIR}/libc/src/stdio/StdioFormatMem.cpp")
add_libc_cxx("${NATIVE_POSIX_FS_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/Fs.cpp")
add_libc_cxx("${NATIVE_POSIX_FS_STAT_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/FsStatPerm.cpp")
add_libc_cxx("${NATIVE_POSIX_FS_DIR_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/FsDirLink.cpp")
add_libc_cxx("${NATIVE_POSIX_FS_POLL_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/FsPollMmap.cpp")
add_libc_cxx("${NATIVE_POSIX_FS_GLOB_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/FsGlobTemp.cpp")
add_libc_cxx("${NATIVE_POSIX_POLL_SELECT_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/PollSelect.cpp")
set(NATIVE_POSIX_MOUNT_O "${LIBC_OUT_DIR}/Mount.o")
add_libc_cxx("${NATIVE_POSIX_MOUNT_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/Mount.cpp")
add_libc_cxx("${NATIVE_POSIX_PROCESS_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/Process.cpp")
add_libc_cxx("${NATIVE_POSIX_PROCESS_IDS_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/ProcessIds.cpp")
add_libc_cxx("${NATIVE_POSIX_PROCESS_SYS_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/ProcessSystem.cpp")
add_libc_cxx("${NATIVE_POSIX_SIGNAL_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/Signal.cpp")
add_libc_cxx("${NATIVE_POSIX_SIGNAL_SET_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/SignalSetWait.cpp")
add_libc_cxx("${NATIVE_POSIX_TTYPTY_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/TtyPty.cpp")
add_libc_cxx("${NATIVE_POSIX_TIMESYSV_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/TimeSysv.cpp")
add_libc_cxx("${NATIVE_POSIX_CALTIME_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/CalendarTime.cpp")
add_libc_cxx("${NATIVE_POSIX_SYSVIPC_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/SysvIpcLibc.cpp")
add_libc_cxx("${NATIVE_POSIX_UTILS_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/Utils.cpp")
add_libc_cxx("${NATIVE_POSIX_PASSWD_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/PasswdUtmp.cpp")
add_libc_cxx("${NATIVE_NET_SOCKET_O}" "${CMAKE_SOURCE_DIR}/libc/src/net/Socket.cpp")
add_libc_cxx("${NATIVE_NET_SOCKET_IO_O}" "${CMAKE_SOURCE_DIR}/libc/src/net/SocketIo.cpp")
add_libc_cxx("${NATIVE_NET_RESOLVER_O}" "${CMAKE_SOURCE_DIR}/libc/src/net/Resolver.cpp")
add_libc_cxx("${NATIVE_NET_HOSTDB_O}" "${CMAKE_SOURCE_DIR}/libc/src/net/HostDb.cpp")
add_libc_cxx("${NATIVE_THREAD_PTHREAD_O}" "${CMAKE_SOURCE_DIR}/libc/src/thread/Pthread.cpp")
add_libc_cxx("${NATIVE_THREAD_MUTEX_O}" "${CMAKE_SOURCE_DIR}/libc/src/thread/PthreadMutexCond.cpp")
add_libc_cxx("${NATIVE_THREAD_RW_O}" "${CMAKE_SOURCE_DIR}/libc/src/thread/PthreadRwBarrier.cpp")
add_libc_cxx("${NATIVE_THREAD_SEM_O}" "${CMAKE_SOURCE_DIR}/libc/src/thread/PosixSemC11Thrd.cpp")
add_libc_cxx("${NATIVE_THREAD_AIO_O}" "${CMAKE_SOURCE_DIR}/libc/src/thread/Aio.cpp")
add_libc_cxx("${NATIVE_LOCALE_O}" "${CMAKE_SOURCE_DIR}/libc/src/locale/Locale.cpp")
add_libc_cxx("${NATIVE_LOCALE_CAT_O}" "${CMAKE_SOURCE_DIR}/libc/src/locale/LocaleCatalog.cpp")
add_libc_cxx("${NATIVE_LOCALE_WCHAR_O}" "${CMAKE_SOURCE_DIR}/libc/src/locale/LocaleWchar.cpp")
add_libc_cxx("${NATIVE_LOCALE_ICONV_O}" "${CMAKE_SOURCE_DIR}/libc/src/locale/Iconv.cpp")
add_libc_cxx("${NATIVE_MATH_O}" "${CMAKE_SOURCE_DIR}/libc/src/math/Math.cpp")
add_libc_cxx("${NATIVE_MATH_EXPLOG_O}" "${CMAKE_SOURCE_DIR}/libc/src/math/MathExpLog.cpp")
add_libc_cxx("${NATIVE_MATH_TRIG_O}" "${CMAKE_SOURCE_DIR}/libc/src/math/MathTrig.cpp")
add_libc_cxx("${NATIVE_MATH_HYP_O}" "${CMAKE_SOURCE_DIR}/libc/src/math/MathHypSpec.cpp")
add_libc_cxx("${NATIVE_MATH_FLT_O}" "${CMAKE_SOURCE_DIR}/libc/src/math/MathFloat.cpp")
add_libc_cxx("${NATIVE_MATH_LDBL_O}" "${CMAKE_SOURCE_DIR}/libc/src/math/MathLongDouble.cpp")
add_libc_cxx("${NATIVE_MATH_CMPLX_O}" "${CMAKE_SOURCE_DIR}/libc/src/math/MathComplex.cpp")
add_libc_cxx("${NATIVE_MATH_FENV_O}" "${CMAKE_SOURCE_DIR}/libc/src/math/Fenv.cpp")
add_libc_cxx("${NATIVE_POSIX_MQ_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/Mq.cpp")
add_libc_cxx("${NATIVE_POSIX_MQ_TIMED_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/MqTimedIo.cpp")
add_libc_cxx("${NATIVE_POSIX_MNTENT_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/Mntent.cpp")
add_libc_cxx("${NATIVE_POSIX_SPAWN_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/Spawn.cpp")
add_libc_cxx("${NATIVE_POSIX_SEARCH_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/Search.cpp")
add_libc_cxx("${NATIVE_POSIX_FTW_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/Ftw.cpp")
add_libc_cxx("${NATIVE_POSIX_WORDEXP_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/Wordexp.cpp")
add_libc_cxx("${NATIVE_POSIX_MISC_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/Misc.cpp")
add_libc_cxx("${NATIVE_POSIX_SYSLOG_O}" "${CMAKE_SOURCE_DIR}/libc/src/posix/Syslog.cpp")
add_libc_cxx("${NATIVE_LOADER_PHDR_O}" "${CMAKE_SOURCE_DIR}/libc/src/loader/LoaderPhdr.cpp")

add_custom_command(
    OUTPUT "${NATIVE_LIBC_A}"
    COMMAND ${CMAKE_COMMAND} -E remove -f "${NATIVE_LIBC_A}"
    COMMAND "${LLVM_AR}" rcs "${NATIVE_LIBC_A}"
        "${NATIVE_SIGRESTORER_O}"
        "${NATIVE_THREAD_ENTRY_O}"
        "${NATIVE_SETJMP_O}"
        "${NATIVE_IPC_CLIENT_O}"
        "${NATIVE_CRT_ENTRY_O}"
        "${NATIVE_CRT_RUNTIME_O}"
        "${NATIVE_STRING_O}"
        "${NATIVE_MALLOC_O}"
        "${NATIVE_STDLIB_O}"
        "${NATIVE_STDIO_O}"
        "${NATIVE_STDIO_FMT_O}"
        "${NATIVE_POSIX_FS_O}"
        "${NATIVE_POSIX_FS_STAT_O}"
        "${NATIVE_POSIX_FS_DIR_O}"
        "${NATIVE_POSIX_FS_POLL_O}"
        "${NATIVE_POSIX_FS_GLOB_O}"
        "${NATIVE_POSIX_POLL_SELECT_O}"
        "${NATIVE_POSIX_MOUNT_O}"
        "${NATIVE_POSIX_PROCESS_O}"
        "${NATIVE_POSIX_PROCESS_IDS_O}"
        "${NATIVE_POSIX_PROCESS_SYS_O}"
        "${NATIVE_POSIX_SIGNAL_O}"
        "${NATIVE_POSIX_SIGNAL_SET_O}"
        "${NATIVE_POSIX_TTYPTY_O}"
        "${NATIVE_POSIX_TIMESYSV_O}"
        "${NATIVE_POSIX_CALTIME_O}"
        "${NATIVE_POSIX_SYSVIPC_O}"
        "${NATIVE_POSIX_UTILS_O}"
        "${NATIVE_POSIX_PASSWD_O}"
        "${NATIVE_NET_SOCKET_O}"
        "${NATIVE_NET_SOCKET_IO_O}"
        "${NATIVE_NET_RESOLVER_O}"
        "${NATIVE_NET_HOSTDB_O}"
        "${NATIVE_THREAD_PTHREAD_O}"
        "${NATIVE_THREAD_MUTEX_O}"
        "${NATIVE_THREAD_RW_O}"
        "${NATIVE_THREAD_SEM_O}"
        "${NATIVE_THREAD_AIO_O}"
        "${NATIVE_LOCALE_O}"
        "${NATIVE_LOCALE_CAT_O}"
        "${NATIVE_LOCALE_WCHAR_O}"
        "${NATIVE_LOCALE_ICONV_O}"
        "${NATIVE_MATH_FENV_O}"
        "${NATIVE_POSIX_MQ_O}"
        "${NATIVE_POSIX_MQ_TIMED_O}"
        "${NATIVE_POSIX_MNTENT_O}"
        "${NATIVE_POSIX_SPAWN_O}"
        "${NATIVE_POSIX_SEARCH_O}"
        "${NATIVE_POSIX_FTW_O}"
        "${NATIVE_POSIX_WORDEXP_O}"
        "${NATIVE_POSIX_MISC_O}"
        "${NATIVE_POSIX_SYSLOG_O}"
        "${NATIVE_LOADER_PHDR_O}"
    DEPENDS
        "${NATIVE_SIGRESTORER_O}"
        "${NATIVE_THREAD_ENTRY_O}"
        "${NATIVE_SETJMP_O}"
        "${NATIVE_IPC_CLIENT_O}"
        "${NATIVE_CRT_ENTRY_O}"
        "${NATIVE_CRT_RUNTIME_O}"
        "${NATIVE_STRING_O}"
        "${NATIVE_MALLOC_O}"
        "${NATIVE_STDLIB_O}"
        "${NATIVE_STDIO_O}"
        "${NATIVE_STDIO_FMT_O}"
        "${NATIVE_POSIX_FS_O}"
        "${NATIVE_POSIX_FS_STAT_O}"
        "${NATIVE_POSIX_FS_DIR_O}"
        "${NATIVE_POSIX_FS_POLL_O}"
        "${NATIVE_POSIX_FS_GLOB_O}"
        "${NATIVE_POSIX_POLL_SELECT_O}"
        "${NATIVE_POSIX_MOUNT_O}"
        "${NATIVE_POSIX_PROCESS_O}"
        "${NATIVE_POSIX_PROCESS_IDS_O}"
        "${NATIVE_POSIX_PROCESS_SYS_O}"
        "${NATIVE_POSIX_SIGNAL_O}"
        "${NATIVE_POSIX_SIGNAL_SET_O}"
        "${NATIVE_POSIX_TTYPTY_O}"
        "${NATIVE_POSIX_TIMESYSV_O}"
        "${NATIVE_POSIX_CALTIME_O}"
        "${NATIVE_POSIX_SYSVIPC_O}"
        "${NATIVE_POSIX_UTILS_O}"
        "${NATIVE_POSIX_PASSWD_O}"
        "${NATIVE_NET_SOCKET_O}"
        "${NATIVE_NET_SOCKET_IO_O}"
        "${NATIVE_NET_RESOLVER_O}"
        "${NATIVE_NET_HOSTDB_O}"
        "${NATIVE_THREAD_PTHREAD_O}"
        "${NATIVE_THREAD_MUTEX_O}"
        "${NATIVE_THREAD_RW_O}"
        "${NATIVE_THREAD_SEM_O}"
        "${NATIVE_THREAD_AIO_O}"
        "${NATIVE_LOCALE_O}"
        "${NATIVE_LOCALE_CAT_O}"
        "${NATIVE_LOCALE_WCHAR_O}"
        "${NATIVE_LOCALE_ICONV_O}"
        "${NATIVE_MATH_FENV_O}"
        "${NATIVE_POSIX_MQ_O}"
        "${NATIVE_POSIX_MQ_TIMED_O}"
        "${NATIVE_POSIX_MNTENT_O}"
        "${NATIVE_POSIX_SPAWN_O}"
        "${NATIVE_POSIX_SEARCH_O}"
        "${NATIVE_POSIX_FTW_O}"
        "${NATIVE_POSIX_WORDEXP_O}"
        "${NATIVE_POSIX_MISC_O}"
        "${NATIVE_POSIX_SYSLOG_O}"
        "${NATIVE_LOADER_PHDR_O}"
    COMMENT "Archiving in-tree libc.a"
    VERBATIM
)

add_custom_command(
    OUTPUT "${NATIVE_LIBM_A}"
    COMMAND ${CMAKE_COMMAND} -E remove -f "${NATIVE_LIBM_A}"
    COMMAND "${LLVM_AR}" rcs "${NATIVE_LIBM_A}"
        "${NATIVE_MATH_O}"
        "${NATIVE_MATH_EXPLOG_O}"
        "${NATIVE_MATH_TRIG_O}"
        "${NATIVE_MATH_HYP_O}"
        "${NATIVE_MATH_FLT_O}"
        "${NATIVE_MATH_LDBL_O}"
        "${NATIVE_MATH_CMPLX_O}"
    DEPENDS
        "${NATIVE_MATH_O}"
        "${NATIVE_MATH_EXPLOG_O}"
        "${NATIVE_MATH_TRIG_O}"
        "${NATIVE_MATH_HYP_O}"
        "${NATIVE_MATH_FLT_O}"
        "${NATIVE_MATH_LDBL_O}"
        "${NATIVE_MATH_CMPLX_O}"
    COMMENT "Archiving in-tree libm.a"
    VERBATIM
)

add_custom_command(
    OUTPUT "${NATIVE_LIBC_SMOKE_O}"
    COMMAND "${CLANG_C}"
        --target=x86_64-unknown-none-elf
        -mno-red-zone
        -fPIE
        -fstack-protector-strong
        -O2
        -Wall -Wextra -Werror
        -nostdlibinc
        -isystem "${CMAKE_SOURCE_DIR}/libc/include"
        -isystem "${CLANG_RESOURCE_DIR}/include"
        -c "${CMAKE_SOURCE_DIR}/tests/userland/native_libc_smoke.c"
        -o "${NATIVE_LIBC_SMOKE_O}"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/tests/userland/native_libc_smoke.c"
        "${CMAKE_SOURCE_DIR}/libc/include/errno.h"
        "${CMAKE_SOURCE_DIR}/libc/include/setjmp.h"
        "${CMAKE_SOURCE_DIR}/libc/include/stdlib.h"
        "${CMAKE_SOURCE_DIR}/libc/include/unistd.h"
    COMMENT "Compiling native_libc_smoke.c"
    VERBATIM
)

# Position-independent startup and libc archive shared by static-PIE targets and ld-victorios.so.
set(LOADER_ENTRY_O "${LIBC_OUT_DIR}/loader_entry.o")
add_libc_asm("${LOADER_ENTRY_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/loader_entry.S")
set(CRT0_PIC_O "${LIBC_OUT_DIR}/crt0_pic.o")
add_libc_asm("${CRT0_PIC_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/crt0_pic.S")
set(LOADER_CORE_O "${LIBC_OUT_DIR}/loader_core.o")
add_libc_cxx("${LOADER_CORE_O}" "${CMAKE_SOURCE_DIR}/libc/src/loader/LoaderCore.cpp")

set(LIBC_PIC_CXX_FLAGS ${LIBC_CXX_FLAGS})
list(REMOVE_ITEM LIBC_PIC_CXX_FLAGS -fno-pie -fno-pic)
list(APPEND LIBC_PIC_CXX_FLAGS -fPIC)

set(LIBC_PIC_SOURCES
    "ipc/IpcClient.cpp"
    "crt/Entry.cpp"
    "crt/Runtime.cpp"
    "string/String.cpp"
    "stdlib/Malloc.cpp"
    "stdlib/Stdlib.cpp"
    "stdio/Stdio.cpp"
    "stdio/StdioFormatMem.cpp"
    "posix/Fs.cpp"
    "posix/FsStatPerm.cpp"
    "posix/FsDirLink.cpp"
    "posix/FsPollMmap.cpp"
    "posix/FsGlobTemp.cpp"
    "posix/PollSelect.cpp"
    "posix/Mount.cpp"
    "posix/Process.cpp"
    "posix/ProcessIds.cpp"
    "posix/ProcessSystem.cpp"
    "posix/Signal.cpp"
    "posix/SignalSetWait.cpp"
    "posix/TtyPty.cpp"
    "posix/TimeSysv.cpp"
    "posix/CalendarTime.cpp"
    "posix/SysvIpcLibc.cpp"
    "posix/Utils.cpp"
    "posix/PasswdUtmp.cpp"
    "net/Socket.cpp"
    "net/SocketIo.cpp"
    "net/Resolver.cpp"
    "net/HostDb.cpp"
    "thread/Pthread.cpp"
    "thread/PthreadMutexCond.cpp"
    "thread/PthreadRwBarrier.cpp"
    "thread/PosixSemC11Thrd.cpp"
    "thread/Aio.cpp"
    "locale/Locale.cpp"
    "locale/LocaleCatalog.cpp"
    "locale/LocaleWchar.cpp"
    "locale/Iconv.cpp"
    "math/Math.cpp"
    "math/MathExpLog.cpp"
    "math/MathTrig.cpp"
    "math/MathHypSpec.cpp"
    "math/MathFloat.cpp"
    "math/MathLongDouble.cpp"
    "math/MathComplex.cpp"
    "math/Fenv.cpp"
    "posix/Mq.cpp"
    "posix/MqTimedIo.cpp"
    "posix/Mntent.cpp"
    "posix/Spawn.cpp"
    "posix/Search.cpp"
    "posix/Ftw.cpp"
    "posix/Wordexp.cpp"
    "posix/Misc.cpp"
    "posix/Syslog.cpp"
    "loader/LoaderCore.cpp"
    "loader/LoaderDlopen.cpp"
    "loader/LdsoVerity.cpp"
    "loader/LoaderPhdr.cpp"
    "loader/LoaderAdopt.cpp"
    "HostedCxxShim.cpp"
)
set(LIBC_PIC_OBJS)
foreach(rel IN LISTS LIBC_PIC_SOURCES)
    get_filename_component(pic_we "${rel}" NAME_WE)
    set(pic_obj "${LIBC_OUT_DIR}/pic_${pic_we}.o")
    set(pic_extra_flags "")
    if(rel STREQUAL "string/String.cpp")
        set(pic_extra_flags "-fno-builtin")
    endif()
    add_custom_command(
        OUTPUT "${pic_obj}"
        COMMAND "${CLANG_CXX}" ${LIBC_PIC_CXX_FLAGS} ${pic_extra_flags} -c "${CMAKE_SOURCE_DIR}/libc/src/${rel}" -o "${pic_obj}"
        DEPENDS
            "${CMAKE_SOURCE_DIR}/libc/src/${rel}"
            ${LIBC_PUBLIC_HEADERS}
        COMMENT "Compiling position-independent libc ${rel}"
        VERBATIM
    )
    list(APPEND LIBC_PIC_OBJS "${pic_obj}")
endforeach()
set(NATIVE_LIBC_PIC_A "${LIBC_OUT_DIR}/libc_pic.a")
add_custom_command(
    OUTPUT "${NATIVE_LIBC_PIC_A}"
    COMMAND ${CMAKE_COMMAND} -E remove -f "${NATIVE_LIBC_PIC_A}"
    COMMAND "${LLVM_AR}" rcs "${NATIVE_LIBC_PIC_A}"
        "${NATIVE_SIGRESTORER_O}"
        "${NATIVE_THREAD_ENTRY_O}"
        "${NATIVE_SETJMP_O}"
        ${LIBC_PIC_OBJS}
    DEPENDS
        "${NATIVE_SIGRESTORER_O}"
        "${NATIVE_THREAD_ENTRY_O}"
        "${NATIVE_SETJMP_O}"
        ${LIBC_PIC_OBJS}
    COMMENT "Archiving position-independent libc"
    VERBATIM
)

add_custom_command(
    OUTPUT "${NATIVE_LIBC_SMOKE_ELF}"
    COMMAND "${LD_LLD}"
        -nostdlib
        -pie
        --no-dynamic-linker
        -Bsymbolic
        -z max-page-size=0x1000
        -z separate-code
        -z relro -z now
        --gc-sections
        -s
        -o "${NATIVE_LIBC_SMOKE_ELF}"
        "${NATIVE_CRTI_O}"
        "${CRT0_PIC_O}"
        "${NATIVE_LIBC_SMOKE_O}"
        "${NATIVE_LIBC_PIC_A}"
        "${NATIVE_CRTN_O}"
    DEPENDS
        "${NATIVE_CRTI_O}"
        "${CRT0_PIC_O}"
        "${NATIVE_LIBC_SMOKE_O}"
        "${NATIVE_LIBC_PIC_A}"
        "${NATIVE_CRTN_O}"
    COMMENT "Linking native_libc_smoke.elf"
    VERBATIM
)

set(HELLO_LIBC_O "${LIBC_OUT_DIR}/hello_libc.o")
add_custom_command(
    OUTPUT "${HELLO_LIBC_O}"
    COMMAND "${CLANG_C}"
        --target=x86_64-unknown-none-elf
        -mno-red-zone
        -fPIE
        -fstack-protector-strong
        -O2
        -Wall -Wextra -Werror
        -nostdlibinc
        -isystem "${CMAKE_SOURCE_DIR}/libc/include"
        -isystem "${CLANG_RESOURCE_DIR}/include"
        -c "${CMAKE_SOURCE_DIR}/tests/userland/hello_libc.c"
        -o "${HELLO_LIBC_O}"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/tests/userland/hello_libc.c"
        "${CMAKE_SOURCE_DIR}/libc/include/stdio.h"
        "${CMAKE_SOURCE_DIR}/libc/include/sys/socket.h"
    COMMENT "Compiling hello_libc.c against native libc"
    VERBATIM
)
add_custom_command(
    OUTPUT "${HELLO_LIBC_ELF}"
    COMMAND "${LD_LLD}"
        -nostdlib
        -pie
        --no-dynamic-linker
        -Bsymbolic
        -z max-page-size=0x1000
        -z separate-code
        -z relro -z now
        --gc-sections
        -s
        -o "${HELLO_LIBC_ELF}"
        "${NATIVE_CRTI_O}"
        "${CRT0_PIC_O}"
        "${HELLO_LIBC_O}"
        "${NATIVE_LIBC_PIC_A}"
        "${NATIVE_CRTN_O}"
    DEPENDS
        "${NATIVE_CRTI_O}"
        "${CRT0_PIC_O}"
        "${HELLO_LIBC_O}"
        "${NATIVE_LIBC_PIC_A}"
        "${NATIVE_CRTN_O}"
    COMMENT "Linking hello_libc.elf against native libc"
    VERBATIM
)

# --- Phase 10 dynamic loading: runtime linker and static-PIE test binary ---
set(LD_SO "${CMAKE_BINARY_DIR}/ld-victorios.so")
add_custom_command(
    OUTPUT "${LD_SO}"
    COMMAND "${LD_LLD}"
        -nostdlib
        -pie
        --no-dynamic-linker
        -Bsymbolic
        -z max-page-size=0x1000
        -z separate-code
        -z relro -z now
        --gc-sections
        -o "${LD_SO}"
        "${LOADER_ENTRY_O}"
        "${LIBC_OUT_DIR}/pic_LoaderCore.o"
        "${LIBC_OUT_DIR}/pic_LoaderDlopen.o"
        "${LIBC_OUT_DIR}/pic_LdsoVerity.o"
        "${NATIVE_LIBC_PIC_A}"
    DEPENDS
        "${LOADER_ENTRY_O}"
        "${LIBC_OUT_DIR}/pic_LoaderCore.o"
        "${LIBC_OUT_DIR}/pic_LoaderDlopen.o"
        "${LIBC_OUT_DIR}/pic_LdsoVerity.o"
        "${NATIVE_LIBC_PIC_A}"
    COMMENT "Linking ld-victorios.so runtime linker"
    VERBATIM
)

set(HELLO_DYN_O "${LIBC_OUT_DIR}/hello_dynamic.o")
add_custom_command(
    OUTPUT "${HELLO_DYN_O}"
    COMMAND "${CLANG_C}"
        --target=x86_64-unknown-none-elf
        -mno-red-zone
        -fPIC
        -fstack-protector-strong
        -O2
        -Wall -Wextra -Werror
        -nostdlibinc
        -isystem "${CMAKE_SOURCE_DIR}/libc/include"
        -isystem "${CLANG_RESOURCE_DIR}/include"
        -c "${CMAKE_SOURCE_DIR}/tests/userland/hello_dynamic.c"
        -o "${HELLO_DYN_O}"
    DEPENDS "${CMAKE_SOURCE_DIR}/tests/userland/hello_dynamic.c"
    COMMENT "Compiling hello_dynamic.c as position-independent code"
    VERBATIM
)

set(HELLO_DYNAMIC_ELF "${CMAKE_BINARY_DIR}/hello_dynamic.elf")
add_custom_command(
    OUTPUT "${HELLO_DYNAMIC_ELF}"
    COMMAND "${LD_LLD}"
        -pie
        --dynamic-linker=/lib/ld-victorios.so.1
        -z max-page-size=0x1000
        -z separate-code
        -z relro -z now
        --gc-sections
        -s
        -o "${HELLO_DYNAMIC_ELF}"
        "${CRT0_PIC_O}"
        "${HELLO_DYN_O}"
        "${NATIVE_LIBC_PIC_A}"
        "${NATIVE_LIBM_A}"
    DEPENDS
        "${CRT0_PIC_O}"
        "${HELLO_DYN_O}"
        "${NATIVE_LIBC_PIC_A}"
        "${NATIVE_LIBM_A}"
    COMMENT "Linking hello_dynamic.elf as static PIE with runtime linker"
    VERBATIM
)

set(LIBC_SO "${CMAKE_BINARY_DIR}/libc.so")
add_custom_command(
    OUTPUT "${LIBC_SO}"
    COMMAND "${LD_LLD}"
        -shared
        -z max-page-size=0x1000
        -z separate-code
        -z relro -z now
        --hash-style=sysv
        -soname libc.so
        --gc-sections
        -o "${LIBC_SO}"
        ${LIBC_PIC_OBJS}
        "${LOADER_ENTRY_O}"
        "${NATIVE_SIGRESTORER_O}"
        "${NATIVE_THREAD_ENTRY_O}"
        "${NATIVE_SETJMP_O}"
    DEPENDS
        ${LIBC_PIC_OBJS}
        "${LOADER_ENTRY_O}"
        "${NATIVE_SIGRESTORER_O}"
        "${NATIVE_THREAD_ENTRY_O}"
        "${NATIVE_SETJMP_O}"
    COMMENT "Linking libc.so shared library"
    VERBATIM
)

set(HELLO_SHARED_ELF "${CMAKE_BINARY_DIR}/hello_shared.elf")
add_custom_command(
    OUTPUT "${HELLO_SHARED_ELF}"
    COMMAND "${LD_LLD}"
        -pie
        --dynamic-linker=/lib/ld-victorios.so.1
        -z max-page-size=0x1000
        -z separate-code
        -z relro -z now
        --gc-sections
        -s
        -o "${HELLO_SHARED_ELF}"
        "${CRT0_PIC_O}"
        "${HELLO_DYN_O}"
        "${LIBC_SO}"
    DEPENDS
        "${CRT0_PIC_O}"
        "${HELLO_DYN_O}"
        "${LIBC_SO}"
    COMMENT "Linking hello_shared.elf against libc.so"
    VERBATIM
)

set(HELLO_PLUGIN_O "${LIBC_OUT_DIR}/hello_plugin.o")
add_custom_command(
    OUTPUT "${HELLO_PLUGIN_O}"
    COMMAND "${CLANG_C}"
        --target=x86_64-unknown-none-elf
        -mno-red-zone
        -fPIC
        -fstack-protector-strong
        -O2
        -Wall -Wextra -Werror
        -nostdlibinc
        -isystem "${CMAKE_SOURCE_DIR}/libc/include"
        -isystem "${CLANG_RESOURCE_DIR}/include"
        -c "${CMAKE_SOURCE_DIR}/tests/userland/hello_plugin.c"
        -o "${HELLO_PLUGIN_O}"
    DEPENDS "${CMAKE_SOURCE_DIR}/tests/userland/hello_plugin.c"
    COMMENT "Compiling hello_plugin.c as position-independent code"
    VERBATIM
)

set(LIBHELLO_SO "${CMAKE_BINARY_DIR}/libhello.so")
add_custom_command(
    OUTPUT "${LIBHELLO_SO}"
    COMMAND "${LD_LLD}"
        -shared
        -z max-page-size=0x1000
        -z separate-code
        -z relro -z now
        --hash-style=sysv
        -soname libhello.so
        --gc-sections
        -o "${LIBHELLO_SO}"
        "${HELLO_PLUGIN_O}"
    DEPENDS "${HELLO_PLUGIN_O}"
    COMMENT "Linking libhello.so dlfcn test plugin"
    VERBATIM
)

set(HELLO_DLFCN_O "${LIBC_OUT_DIR}/hello_dlfcn.o")
add_custom_command(
    OUTPUT "${HELLO_DLFCN_O}"
    COMMAND "${CLANG_C}"
        --target=x86_64-unknown-none-elf
        -mno-red-zone
        -fPIC
        -fstack-protector-strong
        -O2
        -Wall -Wextra -Werror
        -nostdlibinc
        -isystem "${CMAKE_SOURCE_DIR}/libc/include"
        -isystem "${CLANG_RESOURCE_DIR}/include"
        -c "${CMAKE_SOURCE_DIR}/tests/userland/hello_dlfcn.c"
        -o "${HELLO_DLFCN_O}"
    DEPENDS "${CMAKE_SOURCE_DIR}/tests/userland/hello_dlfcn.c"
    COMMENT "Compiling hello_dlfcn.c as position-independent code"
    VERBATIM
)

set(HELLO_DLFCN_ELF "${CMAKE_BINARY_DIR}/hello_dlfcn.elf")
add_custom_command(
    OUTPUT "${HELLO_DLFCN_ELF}"
    COMMAND "${LD_LLD}"
        -pie
        --dynamic-linker=/lib/ld-victorios.so.1
        -z max-page-size=0x1000
        -z separate-code
        -z relro -z now
        --gc-sections
        -s
        -o "${HELLO_DLFCN_ELF}"
        "${CRT0_PIC_O}"
        "${HELLO_DLFCN_O}"
        "${LIBC_SO}"
    DEPENDS
        "${CRT0_PIC_O}"
        "${HELLO_DLFCN_O}"
        "${LIBC_SO}"
    COMMENT "Linking hello_dlfcn.elf against libc.so"
    VERBATIM
)

add_custom_target(dynamic_loader ALL
    DEPENDS "${LD_SO}" "${HELLO_DYNAMIC_ELF}" "${LIBC_SO}" "${HELLO_SHARED_ELF}" "${LIBHELLO_SO}" "${HELLO_DLFCN_ELF}"
)

# --- Sovereign multi-call POSIX.1-2024 base XCU binary (xcu.elf) ---
set(XCU_CORE_SRCS
    xcu_main xcu_sh xcu_sh_builtins xcu_sh_jobs xcu_fs xcu_fs_meta xcu_text xcu_text_sort xcu_search xcu_prog xcu_sys xcu_sys_time
)
set(XCU_SINGLE_SRCS
    gencat getconf gettext ngettext iconv locale localedef
    join pathchk pr logger lp m4 pax nroff
)
set(XCU_ALL_OBJS "")

foreach(MOD ${XCU_CORE_SRCS})
    set(MOD_O "${LIBC_OUT_DIR}/${MOD}.o")
    list(APPEND XCU_ALL_OBJS "${MOD_O}")
    add_custom_command(
        OUTPUT "${MOD_O}"
        COMMAND "${CLANG_C}"
            --target=x86_64-unknown-none-elf
            -mno-red-zone
            -fPIE
            -fstack-protector-strong
            -O2
            -Wall -Wextra -Werror
            -Wno-unused-function
            -nostdlibinc
            -isystem "${CMAKE_SOURCE_DIR}/libc/include"
            -isystem "${CLANG_RESOURCE_DIR}/include"
            -I "${CMAKE_SOURCE_DIR}/ports/xcu"
            -c "${CMAKE_SOURCE_DIR}/ports/xcu/${MOD}.c"
            -o "${MOD_O}"
        DEPENDS
            "${CMAKE_SOURCE_DIR}/ports/xcu/${MOD}.c"
            "${CMAKE_SOURCE_DIR}/ports/xcu/xcu.h"
        COMMENT "Compiling sovereign XCU module ${MOD}.c"
        VERBATIM
    )
endforeach()

foreach(UTIL ${XCU_SINGLE_SRCS})
    set(UTIL_O "${LIBC_OUT_DIR}/xcu_${UTIL}.o")
    list(APPEND XCU_ALL_OBJS "${UTIL_O}")
    add_custom_command(
        OUTPUT "${UTIL_O}"
        COMMAND "${CLANG_C}"
            --target=x86_64-unknown-none-elf
            -mno-red-zone
            -fPIE
            -fstack-protector-strong
            -O2
            -Wall -Wextra -Werror
            -Dmain=xcu_${UTIL}
            -nostdlibinc
            -isystem "${CMAKE_SOURCE_DIR}/libc/include"
            -isystem "${CLANG_RESOURCE_DIR}/include"
            -c "${CMAKE_SOURCE_DIR}/ports/xcu/${UTIL}.c"
            -o "${UTIL_O}"
        DEPENDS
            "${CMAKE_SOURCE_DIR}/ports/xcu/${UTIL}.c"
        COMMENT "Compiling sovereign XCU utility ${UTIL}.c"
        VERBATIM
    )
endforeach()

add_custom_command(
    OUTPUT "${XCU_ELF}"
    COMMAND "${LD_LLD}"
        -nostdlib
        -pie
        --no-dynamic-linker
        -Bsymbolic
        -z max-page-size=0x1000
        -z separate-code
        -z relro -z now
        --gc-sections
        -s
        -o "${XCU_ELF}"
        "${NATIVE_CRTI_O}"
        "${CRT0_PIC_O}"
        ${XCU_ALL_OBJS}
        "${NATIVE_LIBC_PIC_A}"
        "${NATIVE_CRTN_O}"
    DEPENDS
        "${NATIVE_CRTI_O}"
        "${CRT0_PIC_O}"
        ${XCU_ALL_OBJS}
        "${NATIVE_LIBC_PIC_A}"
        "${NATIVE_CRTN_O}"
    COMMENT "Linking sovereign multi-call xcu.elf against native libc"
    VERBATIM
)

add_custom_target(xcu_utils ALL
    DEPENDS "${XCU_ELF}"
)

add_custom_target(victorios_libc ALL
    DEPENDS
        "${NATIVE_LIBC_A}"
        "${NATIVE_LIBM_A}"
        "${NATIVE_CRT0_O}"
        "${NATIVE_CRTI_O}"
        "${NATIVE_CRTN_O}"
        "${NATIVE_LIBC_SMOKE_ELF}"
)

set(RAMDISK_EDAC_ARGS "")
set(RAMDISK_EXTRA_DEPENDS "")
if(VICTORIOS_EDAC_CONFIG_FILE AND EXISTS "${VICTORIOS_EDAC_CONFIG_FILE}")
    list(APPEND RAMDISK_EDAC_ARGS --edac-conf "${VICTORIOS_EDAC_CONFIG_FILE}")
    list(APPEND RAMDISK_EXTRA_DEPENDS "${VICTORIOS_EDAC_CONFIG_FILE}")
endif()

set(RAMDISK_REDUNDANCY_ARGS "")
if(VICTORIOS_REDUNDANCY_CONFIG_FILE AND EXISTS "${VICTORIOS_REDUNDANCY_CONFIG_FILE}")
    list(APPEND RAMDISK_REDUNDANCY_ARGS --redundancy-conf "${VICTORIOS_REDUNDANCY_CONFIG_FILE}")
    list(APPEND RAMDISK_EXTRA_DEPENDS "${VICTORIOS_REDUNDANCY_CONFIG_FILE}")
endif()

set(OS_SPEC_JSON "${CMAKE_BINARY_DIR}/os_spec.json")
add_custom_command(
    OUTPUT "${OS_SPEC_JSON}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/gen_os_spec.py"
        --repo-root "${CMAKE_SOURCE_DIR}"
        --output "${OS_SPEC_JSON}"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/tools/gen_os_spec.py"
        "${CMAKE_SOURCE_DIR}/tools/make_ramdisk.py"
        "${CMAKE_SOURCE_DIR}/models/schemas/posture.schema.json"
        "${CMAKE_SOURCE_DIR}/models/schemas/redundancy.schema.json"
        "${CMAKE_SOURCE_DIR}/models/schemas/firewall.schema.json"
        "${CMAKE_SOURCE_DIR}/models/schemas/app_manifest.schema.json"
    COMMENT "Generating embedded os_spec.json"
    VERBATIM
)

set(RAMDISK_IRONDUKECTL_ARGS "")
set(RAMDISK_IRONDUKECTL_DEP "")
if(VICTORIOS_ENABLE_IRONDUKE)
    set(IRONDUKECTL_CLIENT_O "${LIBC_OUT_DIR}/irondukectl_client.o")
    set(IRONDUKECTL_MAIN_O "${LIBC_OUT_DIR}/irondukectl_main.o")
    set(IRONDUKECTL_ELF "${CMAKE_BINARY_DIR}/irondukectl.elf")
    set(IRONDUKECTL_RING3_FLAGS
        ${LIBC_PIC_CXX_FLAGS}
        -DVICTORIOS_RING3_USERLAND=1
        -I "${CMAKE_SOURCE_DIR}/userspace/programs/irondukectl/include"
        -I "${VICTORIOS_IRONDUKE_INCLUDE_DIR}"
    )
    add_custom_command(
        OUTPUT "${IRONDUKECTL_CLIENT_O}"
        COMMAND "${CLANG_CXX}" ${IRONDUKECTL_RING3_FLAGS}
            -c "${CMAKE_SOURCE_DIR}/userspace/programs/irondukectl/src/IronDukeCtlClient.cpp"
            -o "${IRONDUKECTL_CLIENT_O}"
        DEPENDS
            "${CMAKE_SOURCE_DIR}/userspace/programs/irondukectl/src/IronDukeCtlClient.cpp"
            "${CMAKE_SOURCE_DIR}/userspace/programs/irondukectl/include/irondukectl/IronDukeCtlClient.hpp"
            ${LIBC_PUBLIC_HEADERS}
        COMMENT "Compiling Ring-3 irondukectl client"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${IRONDUKECTL_MAIN_O}"
        COMMAND "${CLANG_CXX}" ${IRONDUKECTL_RING3_FLAGS}
            -c "${CMAKE_SOURCE_DIR}/userspace/programs/irondukectl/src/Main.cpp"
            -o "${IRONDUKECTL_MAIN_O}"
        DEPENDS
            "${CMAKE_SOURCE_DIR}/userspace/programs/irondukectl/src/Main.cpp"
            "${CMAKE_SOURCE_DIR}/userspace/programs/irondukectl/include/irondukectl/IronDukeCtlClient.hpp"
            ${LIBC_PUBLIC_HEADERS}
        COMMENT "Compiling Ring-3 irondukectl entrypoint"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${IRONDUKECTL_ELF}"
        COMMAND "${LD_LLD}"
            -nostdlib
            -pie
            --no-dynamic-linker
            -Bsymbolic
            -z max-page-size=0x1000
            -z separate-code
            -z relro -z now
            --gc-sections
            -s
            -o "${IRONDUKECTL_ELF}"
            "${NATIVE_CRTI_O}"
            "${CRT0_PIC_O}"
            "${IRONDUKECTL_CLIENT_O}"
            "${IRONDUKECTL_MAIN_O}"
            "${NATIVE_LIBC_PIC_A}"
            "${NATIVE_CRTN_O}"
        DEPENDS
            "${NATIVE_CRTI_O}"
            "${CRT0_PIC_O}"
            "${IRONDUKECTL_CLIENT_O}"
            "${IRONDUKECTL_MAIN_O}"
            "${NATIVE_LIBC_PIC_A}"
            "${NATIVE_CRTN_O}"
        COMMENT "Linking Ring-3 irondukectl.elf"
        VERBATIM
    )
    set(RAMDISK_IRONDUKECTL_ARGS --irondukectl "${IRONDUKECTL_ELF}")
    set(RAMDISK_IRONDUKECTL_DEP "${IRONDUKECTL_ELF}")
    add_executable(irondukectl-host
        "${CMAKE_SOURCE_DIR}/external/fs/ironduke/src/irondukectl/main.cpp"
    )
    target_include_directories(irondukectl-host PRIVATE "${VICTORIOS_IRONDUKE_INCLUDE_DIR}")
    target_compile_features(irondukectl-host PRIVATE cxx_std_23)
    target_compile_options(irondukectl-host PRIVATE -Wall -Wextra -Wpedantic)
    add_executable(ironduke_boot_img_gen
        "${CMAKE_SOURCE_DIR}/tests/qemu/ironduke_boot_img_gen.cpp"
    )
    target_include_directories(ironduke_boot_img_gen PRIVATE "${VICTORIOS_IRONDUKE_INCLUDE_DIR}")
    target_compile_features(ironduke_boot_img_gen PRIVATE cxx_std_23)
    target_compile_options(ironduke_boot_img_gen PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_custom_command(
    OUTPUT "${RAMDISK_TAR}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/make_ramdisk.py"
        "${RAMDISK_TAR}"
        --hello "${HELLO_LIBC_ELF}"
        --xcu "${XCU_ELF}"
        --native-smoke "${NATIVE_LIBC_SMOKE_ELF}"
        ${RAMDISK_IRONDUKECTL_ARGS}
        --man-dir "${CMAKE_SOURCE_DIR}/docs/man/man1"
        --ld-so "${LD_SO}"
        --hello-dynamic "${HELLO_DYNAMIC_ELF}"
        --libc-so "${LIBC_SO}"
        --hello-shared "${HELLO_SHARED_ELF}"
        --libhello-so "${LIBHELLO_SO}"
        --hello-dlfcn "${HELLO_DLFCN_ELF}"
        --reliability-profile "${_EFF_VICTORIOS_RELIABILITY_PROFILE}"
        --os-spec "${OS_SPEC_JSON}"
        ${RAMDISK_EDAC_ARGS}
        ${RAMDISK_REDUNDANCY_ARGS}
    DEPENDS
        "${CMAKE_SOURCE_DIR}/tools/make_ramdisk.py"
        "${OS_SPEC_JSON}"
        "${HELLO_LIBC_ELF}"
        "${XCU_ELF}"
        "${NATIVE_LIBC_SMOKE_ELF}"
        ${RAMDISK_IRONDUKECTL_DEP}
        "${LD_SO}"
        "${HELLO_DYNAMIC_ELF}"
        "${LIBC_SO}"
        "${HELLO_SHARED_ELF}"
        "${LIBHELLO_SO}"
        "${HELLO_DLFCN_ELF}"
        "${CMAKE_SOURCE_DIR}/docs/man/man1/sh.1"
        ${RAMDISK_EXTRA_DEPENDS}
    COMMENT "Generating USTAR ramdisk.tar"
    VERBATIM
)

set(_IRONDUKE_ELF_DEP "")
if(VICTORIOS_ENABLE_IRONDUKE)
    set(_IRONDUKE_ELF_DEP "${IRONDUKE_ELF}")
endif()

add_custom_target(m5_userspace_modules ALL
    DEPENDS "${DRV_ELF}" "${BLK_ELF}" "${VFS_ELF}" "${NET_ELF}" "${NICDRV_ELF}" "${TLSD_ELF}" "${SSHD_ELF}" "${WG_ELF}" "${POSIX_ELF}" "${M5CLIENT_ELF}" "${RAMDISK_TAR}" ${_IRONDUKE_ELF_DEP}
)

# ---------------------------------------------------------------------------
# Persistent ext2 Disk Image (victorios-disk.img)
# ---------------------------------------------------------------------------
set(DISK_IMG "${CMAKE_BINARY_DIR}/victorios-disk.img")

add_custom_command(
    OUTPUT "${DISK_IMG}"
    COMMAND ${CMAKE_COMMAND} -E remove -f "${DISK_IMG}"
    COMMAND truncate -s 4M "${DISK_IMG}"
    COMMAND "${MKFS_EXT2}" -b 1024 -F -q "${DISK_IMG}"
    COMMENT "Creating 4 MiB ext2 disk image victorios-disk.img"
    VERBATIM
)

add_custom_target(disk_image ALL DEPENDS "${DISK_IMG}")

# ---------------------------------------------------------------------------
# FAT32 EFI System Partition Image (victorios-esp.img)
# ---------------------------------------------------------------------------
set(ESP_IMG "${CMAKE_BINARY_DIR}/victorios-esp.img")
set(_IRONDUKE_MCOPY_CMD "")
if(VICTORIOS_ENABLE_IRONDUKE)
    set(_IRONDUKE_MCOPY_CMD COMMAND mcopy -i "${ESP_IMG}" "${IRONDUKE_ELF}" ::/EFI/VICTORIOS/ironduke.elf)
endif()

add_custom_command(
    OUTPUT "${ESP_IMG}"
    COMMAND ${CMAKE_COMMAND} -E remove -f "${ESP_IMG}"
    COMMAND truncate -s 64M "${ESP_IMG}"
    COMMAND "${MKFS_FAT_BIN}" -F 32 "${ESP_IMG}"
    COMMAND mmd -i "${ESP_IMG}" ::/EFI ::/EFI/BOOT ::/EFI/VICTORIOS
    COMMAND mcopy -i "${ESP_IMG}" "${BOOTX64_EFI}" ::/EFI/BOOT/BOOTX64.EFI
    COMMAND mcopy -i "${ESP_IMG}" "${KERNEL_ELF}" ::/EFI/VICTORIOS/kernel.elf
    COMMAND mcopy -i "${ESP_IMG}" "${INIT_ELF}" ::/EFI/VICTORIOS/init.elf
    COMMAND mcopy -i "${ESP_IMG}" "${CLIENT_ELF}" ::/EFI/VICTORIOS/client.elf
    COMMAND mcopy -i "${ESP_IMG}" "${DRV_ELF}" ::/EFI/VICTORIOS/drv.elf
    COMMAND mcopy -i "${ESP_IMG}" "${BLK_ELF}" ::/EFI/VICTORIOS/blk.elf
    COMMAND mcopy -i "${ESP_IMG}" "${VFS_ELF}" ::/EFI/VICTORIOS/vfs.elf
    COMMAND mcopy -i "${ESP_IMG}" "${NET_ELF}" ::/EFI/VICTORIOS/net.elf
    COMMAND mcopy -i "${ESP_IMG}" "${NICDRV_ELF}" ::/EFI/VICTORIOS/nicdrv.elf
    COMMAND mcopy -i "${ESP_IMG}" "${TLSD_ELF}" ::/EFI/VICTORIOS/tlsd.elf
    COMMAND mcopy -i "${ESP_IMG}" "${SSHD_ELF}" ::/EFI/VICTORIOS/sshd.elf
    COMMAND mcopy -i "${ESP_IMG}" "${WG_ELF}" ::/EFI/VICTORIOS/wg.elf
    ${_IRONDUKE_MCOPY_CMD}
    COMMAND mcopy -i "${ESP_IMG}" "${POSIX_ELF}" ::/EFI/VICTORIOS/posix.elf
    COMMAND mcopy -i "${ESP_IMG}" "${M5CLIENT_ELF}" ::/EFI/VICTORIOS/m5client.elf
    COMMAND mcopy -i "${ESP_IMG}" "${RAMDISK_TAR}" ::/EFI/VICTORIOS/ramdisk.tar
    DEPENDS
        "${BOOTX64_EFI}"
        "${KERNEL_ELF}"
        "${INIT_ELF}"
        "${CLIENT_ELF}"
        "${DRV_ELF}"
        "${BLK_ELF}"
        "${VFS_ELF}"
        "${NET_ELF}"
        "${NICDRV_ELF}"
        "${TLSD_ELF}"
        "${SSHD_ELF}"
        "${WG_ELF}"
        ${_IRONDUKE_ELF_DEP}
        "${POSIX_ELF}"
        "${M5CLIENT_ELF}"
        "${RAMDISK_TAR}"
    COMMENT "Building FAT32 ESP image victorios-esp.img"
    VERBATIM
)

add_custom_target(esp_image ALL DEPENDS "${ESP_IMG}")

# ---------------------------------------------------------------------------
# On-Demand Reliability Preset Benchmarks
# ---------------------------------------------------------------------------
add_custom_target(bench_performance
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/bench_core_os.py"
        --build-dir "${CMAKE_BINARY_DIR}"
        --reliability-profile performance
        --assurance on
        --host-codecs off
        --smp 1
        --runs 3
        --skip-selftests
        --save "${CMAKE_BINARY_DIR}/benchmarks/performance_smp1.json"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/bench_core_os.py"
        --build-dir "${CMAKE_BINARY_DIR}"
        --reliability-profile performance
        --assurance on
        --host-codecs off
        --smp 4
        --runs 3
        --skip-selftests
        --save "${CMAKE_BINARY_DIR}/benchmarks/performance_smp4.json"
    DEPENDS
        esp_image
        disk_image
        m5_userspace_modules
        victorios_libc
        "${NATIVE_LIBC_PIC_A}"
        "${CRT0_PIC_O}"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    COMMENT "Running performance SMP-1 and SMP-4 benchmark suites"
    VERBATIM
)

add_custom_target(bench_aging_ram
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/bench_core_os.py"
        --build-dir "${CMAKE_BINARY_DIR}"
        --reliability-profile aging_ram
        --smp 1
        --runs 3
        --skip-selftests
        --save "${CMAKE_BINARY_DIR}/benchmarks/aging_ram_smp1.json"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/bench_core_os.py"
        --build-dir "${CMAKE_BINARY_DIR}"
        --reliability-profile aging_ram
        --smp 4
        --runs 3
        --skip-selftests
        --save "${CMAKE_BINARY_DIR}/benchmarks/aging_ram_smp4.json"
    DEPENDS
        esp_image
        disk_image
        m5_userspace_modules
        victorios_libc
        "${NATIVE_LIBC_PIC_A}"
        "${CRT0_PIC_O}"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    COMMENT "Running aging_ram SMP-1 and SMP-4 benchmark suites"
    VERBATIM
)

add_custom_target(bench_extreme_assurance
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/bench_core_os.py"
        --build-dir "${CMAKE_BINARY_DIR}"
        --reliability-profile extreme_assurance
        --smp 1
        --runs 3
        --skip-selftests
        --save "${CMAKE_BINARY_DIR}/benchmarks/extreme_assurance_smp1.json"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/bench_core_os.py"
        --build-dir "${CMAKE_BINARY_DIR}"
        --reliability-profile extreme_assurance
        --smp 4
        --runs 3
        --skip-selftests
        --save "${CMAKE_BINARY_DIR}/benchmarks/extreme_assurance_smp4.json"
    DEPENDS
        esp_image
        disk_image
        m5_userspace_modules
        victorios_libc
        "${NATIVE_LIBC_PIC_A}"
        "${CRT0_PIC_O}"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    COMMENT "Running extreme_assurance SMP-1 and SMP-4 benchmark suites"
    VERBATIM
)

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

# ---------------------------------------------------------------------------
# CTest Registration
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
set_tests_properties(qemu_mce_injection_test PROPERTIES LABELS "integration" RESOURCE_LOCK qemu)
set_tests_properties(qemu_i210_net_test PROPERTIES LABELS "integration" PROCESSORS 2)
set_tests_properties(qemu_platform_drivers_test PROPERTIES LABELS "integration" PROCESSORS 4)
set_tests_properties(qemu_verified_boot_test PROPERTIES LABELS "integration" RESOURCE_LOCK qemu)
set_tests_properties(qemu_sandbox_confinement_test PROPERTIES LABELS "integration" RESOURCE_LOCK qemu)
set_tests_properties(qemu_net_firewall_test PROPERTIES LABELS "integration" RESOURCE_LOCK qemu)
set_tests_properties(qemu_transport_security_test PROPERTIES LABELS "integration" RESOURCE_LOCK qemu)
set_tests_properties(qemu_intrusion_tolerance_test PROPERTIES LABELS "integration" RESOURCE_LOCK qemu)
set_tests_properties(offline_installer_test PROPERTIES LABELS "unit")
set_tests_properties(qemu_airgapped_bosun_test PROPERTIES LABELS "integration" RESOURCE_LOCK qemu)
set_tests_properties(host_coverage_check PROPERTIES PROCESSORS 4)
set_tests_properties(doxygen_coverage_check PROPERTIES PROCESSORS 4)
set_tests_properties(host_sanitisers_and_fuzz_check PROPERTIES PROCESSORS 4)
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
