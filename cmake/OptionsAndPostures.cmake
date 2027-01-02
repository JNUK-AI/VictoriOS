# ---------------------------------------------------------------------------
# Unified Postures, Security Profiles, EDAC, Redundancy, and Submodule Options
# ---------------------------------------------------------------------------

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
option(VICTORIOS_BUNDLE_SELFTESTS "Bundle /usr/libexec/tests self-test artefacts into ramdisk.tar" ${BUILD_TESTING})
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
