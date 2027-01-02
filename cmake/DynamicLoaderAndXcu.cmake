# ---------------------------------------------------------------------------
# Phase 10 Dynamic Loader, Shared libc.so, and Multi-Call POSIX XCU Utilities
# ---------------------------------------------------------------------------

function(add_userland_c_pic_obj OUT_OBJ SRC_FILE)
    get_filename_component(_name "${SRC_FILE}" NAME)
    add_custom_command(
        OUTPUT "${OUT_OBJ}"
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
            -c "${SRC_FILE}"
            -o "${OUT_OBJ}"
        DEPENDS "${SRC_FILE}"
        COMMENT "Compiling ${_name} as position-independent code"
        VERBATIM
    )
endfunction()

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
add_userland_c_pic_obj("${HELLO_DYN_O}" "${CMAKE_SOURCE_DIR}/tests/userland/hello_dynamic.c")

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
add_userland_c_pic_obj("${HELLO_PLUGIN_O}" "${CMAKE_SOURCE_DIR}/tests/userland/hello_plugin.c")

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
add_userland_c_pic_obj("${HELLO_DLFCN_O}" "${CMAKE_SOURCE_DIR}/tests/userland/hello_dlfcn.c")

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
set(XCU_ELF "${CMAKE_BINARY_DIR}/xcu.elf")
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
        DEPENDS "${CMAKE_SOURCE_DIR}/ports/xcu/${UTIL}.c"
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

add_custom_target(xcu_utils ALL DEPENDS "${XCU_ELF}")

set(SVCCTL_O "${LIBC_OUT_DIR}/svcctl.o")
set(SVCCTL_ELF "${CMAKE_BINARY_DIR}/svcctl.elf")
add_custom_command(
    OUTPUT "${SVCCTL_O}"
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
        -c "${CMAKE_SOURCE_DIR}/ports/svcctl/svcctl.c"
        -o "${SVCCTL_O}"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/ports/svcctl/svcctl.c"
        "${CMAKE_SOURCE_DIR}/libc/include/sys/svc.h"
    COMMENT "Compiling sovereign svcctl CLI utility"
    VERBATIM
)

add_custom_command(
    OUTPUT "${SVCCTL_ELF}"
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
        -o "${SVCCTL_ELF}"
        "${NATIVE_CRTI_O}"
        "${CRT0_PIC_O}"
        "${SVCCTL_O}"
        "${NATIVE_LIBC_PIC_A}"
        "${NATIVE_CRTN_O}"
    DEPENDS
        "${NATIVE_CRTI_O}"
        "${CRT0_PIC_O}"
        "${SVCCTL_O}"
        "${NATIVE_LIBC_PIC_A}"
        "${NATIVE_CRTN_O}"
    COMMENT "Linking sovereign svcctl.elf against native libc"
    VERBATIM
)

add_custom_target(svcctl_cli ALL DEPENDS "${SVCCTL_ELF}")
