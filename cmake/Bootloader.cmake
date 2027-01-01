# ---------------------------------------------------------------------------
# Custom UEFI x86_64 Bootloader (BOOTX64.EFI)
# ---------------------------------------------------------------------------

set(UEFI_OBJ "${CMAKE_BINARY_DIR}/uefi_main.obj")
set(UEFI_GOP_OBJ "${CMAKE_BINARY_DIR}/uefi_gop.obj")
set(UEFI_PAGING_OBJ "${CMAKE_BINARY_DIR}/uefi_paging.obj")
set(UEFI_PRESCAN_OBJ "${CMAKE_BINARY_DIR}/uefi_prescan.obj")
set(UEFI_IRONDUKE_OBJ "${CMAKE_BINARY_DIR}/uefi_ironduke.obj")
set(UEFI_VERIFIED_BOOT_OBJ "${CMAKE_BINARY_DIR}/uefi_verified_boot.obj")
set(BOOTX64_EFI "${CMAKE_BINARY_DIR}/BOOTX64.EFI")

set(UEFI_COMMON_FLAGS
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
)

set(_UEFI_IRONDUKE_FLAGS "")
if(VICTORIOS_ENABLE_IRONDUKE)
    set(_UEFI_IRONDUKE_FLAGS -DVICTORIOS_ENABLE_IRONDUKE=1 -I "${VICTORIOS_IRONDUKE_INCLUDE_DIR}")
endif()

function(add_uefi_object OUT_OBJ SRC_REL)
    cmake_parse_arguments(UEFI "" "" "EXTRA_FLAGS;DEPENDS" ${ARGN})
    get_filename_component(SRC_NAME "${SRC_REL}" NAME)
    add_custom_command(
        OUTPUT "${OUT_OBJ}"
        COMMAND "${CLANG_CXX}"
            ${UEFI_COMMON_FLAGS}
            ${UEFI_EXTRA_FLAGS}
            -I "${CMAKE_SOURCE_DIR}/include"
            -I "${CMAKE_SOURCE_DIR}/boot/uefi"
            -c "${CMAKE_SOURCE_DIR}/${SRC_REL}"
            -o "${OUT_OBJ}"
        DEPENDS
            "${CMAKE_SOURCE_DIR}/${SRC_REL}"
            "${CMAKE_SOURCE_DIR}/boot/uefi/UefiTypes.hpp"
            ${UEFI_DEPENDS}
        COMMENT "Compiling x86_64 UEFI bootloader ${SRC_NAME}"
        VERBATIM
    )
endfunction()

set(_UEFI_CORE_DEPS
    "${CMAKE_SOURCE_DIR}/include/victorios/boot/BootBadRam.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/boot/BootInfo.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/elf/Elf64.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/mm/PageTable.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/types/Freestanding.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/types/Ownership.hpp"
)

add_uefi_object("${UEFI_OBJ}" "boot/uefi/EfiMain.cpp"
    DEPENDS ${_UEFI_CORE_DEPS}
)
add_uefi_object("${UEFI_GOP_OBJ}" "boot/uefi/EfiGop.cpp"
    DEPENDS ${_UEFI_CORE_DEPS}
)
add_uefi_object("${UEFI_PAGING_OBJ}" "boot/uefi/EfiPaging.cpp"
    DEPENDS ${_UEFI_CORE_DEPS}
)
add_uefi_object("${UEFI_PRESCAN_OBJ}" "boot/uefi/EfiPreScan.cpp"
    EXTRA_FLAGS ${EDAC_COMPILE_DEFS}
    DEPENDS
        "${CMAKE_SOURCE_DIR}/include/victorios/boot/BootBadRam.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/boot/BootInfo.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/types/Freestanding.hpp"
)
add_uefi_object("${UEFI_IRONDUKE_OBJ}" "boot/uefi/EfiIronDukeBoot.cpp"
    EXTRA_FLAGS ${_UEFI_IRONDUKE_FLAGS}
)
add_uefi_object("${UEFI_VERIFIED_BOOT_OBJ}" "boot/uefi/EfiVerifiedBoot.cpp"
    EXTRA_FLAGS ${POSTURE_COMPILE_DEFS} ${_UEFI_IRONDUKE_FLAGS}
    DEPENDS
        "${CMAKE_SOURCE_DIR}/include/victorios/boot/VerifiedBootPolicy.hpp"
        "${CMAKE_SOURCE_DIR}/include/victorios/sys/SecurityPosture.hpp"
)

add_custom_command(
    OUTPUT "${BOOTX64_EFI}"
    COMMAND "${LLD_LINK}"
        /subsystem:efi_application
        /entry:efiMain
        /nodefaultlib
        /out:${BOOTX64_EFI}
        "${UEFI_OBJ}"
        "${UEFI_GOP_OBJ}"
        "${UEFI_PAGING_OBJ}"
        "${UEFI_PRESCAN_OBJ}"
        "${UEFI_IRONDUKE_OBJ}"
        "${UEFI_VERIFIED_BOOT_OBJ}"
    DEPENDS
        "${UEFI_OBJ}"
        "${UEFI_GOP_OBJ}"
        "${UEFI_PAGING_OBJ}"
        "${UEFI_PRESCAN_OBJ}"
        "${UEFI_IRONDUKE_OBJ}"
        "${UEFI_VERIFIED_BOOT_OBJ}"
    COMMENT "Linking BOOTX64.EFI"
    VERBATIM
)

add_custom_target(uefi_bootloader ALL DEPENDS "${BOOTX64_EFI}")
