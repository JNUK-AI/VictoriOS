# ---------------------------------------------------------------------------
# Embedded Specification, Iron Duke Tooling, Ramdisk, and Disk/ESP Images
# ---------------------------------------------------------------------------

set(RAMDISK_TAR "${CMAKE_BINARY_DIR}/ramdisk.tar")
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

set(RAMDISK_SELFTEST_ARGS "")
set(RAMDISK_SELFTEST_DEPS "")
if(VICTORIOS_BUNDLE_SELFTESTS)
    set(RAMDISK_SELFTEST_ARGS
        --hello "${HELLO_LIBC_ELF}"
        --native-smoke "${NATIVE_LIBC_SMOKE_ELF}"
        --hello-dynamic "${HELLO_DYNAMIC_ELF}"
        --hello-shared "${HELLO_SHARED_ELF}"
        --libhello-so "${LIBHELLO_SO}"
        --hello-dlfcn "${HELLO_DLFCN_ELF}"
    )
    set(RAMDISK_SELFTEST_DEPS
        "${HELLO_LIBC_ELF}"
        "${NATIVE_LIBC_SMOKE_ELF}"
        "${HELLO_DYNAMIC_ELF}"
        "${HELLO_SHARED_ELF}"
        "${LIBHELLO_SO}"
        "${HELLO_DLFCN_ELF}"
    )
endif()

add_custom_command(
    OUTPUT "${RAMDISK_TAR}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/make_ramdisk.py"
        "${RAMDISK_TAR}"
        --svcctl "${SVCCTL_ELF}"
        --xcu "${XCU_ELF}"
        ${RAMDISK_IRONDUKECTL_ARGS}
        --man-dir "${CMAKE_SOURCE_DIR}/docs/man/man1"
        --ld-so "${LD_SO}"
        --libc-so "${LIBC_SO}"
        ${RAMDISK_SELFTEST_ARGS}
        ${RAMDISK_NATIVE_CXX_ARGS}
        --reliability-profile "${_EFF_VICTORIOS_RELIABILITY_PROFILE}"
        --os-spec "${OS_SPEC_JSON}"
        ${RAMDISK_EDAC_ARGS}
        ${RAMDISK_REDUNDANCY_ARGS}
    DEPENDS
        "${CMAKE_SOURCE_DIR}/tools/make_ramdisk.py"
        "${OS_SPEC_JSON}"
        "${SVCCTL_ELF}"
        "${XCU_ELF}"
        ${RAMDISK_IRONDUKECTL_DEP}
        "${LD_SO}"
        "${LIBC_SO}"
        ${RAMDISK_SELFTEST_DEPS}
        ${RAMDISK_NATIVE_CXX_DEPENDS}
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
    DEPENDS "${DRV_ELF}" "${BLK_ELF}" "${VFS_ELF}" "${NET_ELF}" "${NICDRV_ELF}" "${TLSD_ELF}" "${SSHD_ELF}" "${WG_ELF}" "${SVC_ELF}" "${POSIX_ELF}" "${M5CLIENT_ELF}" "${RAMDISK_TAR}" ${_IRONDUKE_ELF_DEP}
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
    COMMAND mcopy -i "${ESP_IMG}" "${SVC_ELF}" ::/EFI/VICTORIOS/svc.elf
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
        "${SVC_ELF}"
        ${_IRONDUKE_ELF_DEP}
        "${POSIX_ELF}"
        "${M5CLIENT_ELF}"
        "${RAMDISK_TAR}"
    COMMENT "Building FAT32 ESP image victorios-esp.img"
    VERBATIM
)

add_custom_target(esp_image ALL DEPENDS "${ESP_IMG}")
