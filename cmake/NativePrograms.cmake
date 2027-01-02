# ---------------------------------------------------------------------------
# Native Hosted C++23 Runtime & Programs (libvictorios_cxx.a, vsh.elf, vtop.elf)
# ---------------------------------------------------------------------------
find_path(LIBCXX_INCLUDE_DIR
    NAMES __config
    PATHS
        /usr/include/c++/v1
        /usr/lib/llvm-22/include/c++/v1
        /usr/lib/llvm-21/include/c++/v1
        /usr/lib/llvm-20/include/c++/v1
        /usr/lib/llvm-19/include/c++/v1
        /opt/homebrew/opt/llvm/include/c++/v1
        /usr/local/opt/llvm/include/c++/v1
)

if(LIBCXX_INCLUDE_DIR)
    set(NATIVE_CXX_FLAGS
        --target=x86_64-unknown-none-elf
        -std=c++23
        -O2
        -mno-red-zone
        -fPIE
        -fno-exceptions
        -fno-rtti
        -fstack-protector-strong
        -ffunction-sections
        -fdata-sections
        -nostdinc++
        -nostdlibinc
        -D_LIBCPP_HAS_THREAD_API_PTHREAD
        -D_LIBCPP_PROVIDES_DEFAULT_RUNE_TABLE
        -D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_NONE
        -isystem "${LIBCXX_INCLUDE_DIR}"
        -isystem "${CMAKE_SOURCE_DIR}/libc/include"
        -isystem "${CLANG_RESOURCE_DIR}/include"
    )

    set(NATIVE_CXX_OUT_DIR "${LIBC_OUT_DIR}/cxx")
    file(MAKE_DIRECTORY "${NATIVE_CXX_OUT_DIR}")

    file(GLOB_RECURSE _LIBC_CXX_ABI_HEADERS CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/libc/include/*.h"
    )
    file(GLOB_RECURSE _VTOP_TUI_HEADERS CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/userspace/libs/tui/include/*.hpp"
        "${CMAKE_SOURCE_DIR}/userspace/programs/vtop/include/*.hpp"
    )
    file(GLOB_RECURSE _VSH_ALL_HEADERS CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/userspace/libs/json/include/*.hpp"
        "${CMAKE_SOURCE_DIR}/userspace/libs/wsbc/include/*.hpp"
        "${CMAKE_SOURCE_DIR}/userspace/libs/lineedit/include/*.hpp"
        "${CMAKE_SOURCE_DIR}/userspace/programs/vsh/include/*.hpp"
    )

    set(NATIVE_CXX_SRCS
        "${CMAKE_SOURCE_DIR}/libc/cxx/CxxRuntime.cpp"
        "${CMAKE_SOURCE_DIR}/libc/cxx/CxxStreams.cpp"
        "${CMAKE_SOURCE_DIR}/libc/cxx/CxxFilesystem.cpp"
    )
    set(NATIVE_CXX_OBJS "")
    foreach(_cxx_src IN LISTS NATIVE_CXX_SRCS)
        get_filename_component(_cxx_we "${_cxx_src}" NAME_WE)
        set(_cxx_obj "${NATIVE_CXX_OUT_DIR}/${_cxx_we}.o")
        add_custom_command(
            OUTPUT "${_cxx_obj}"
            COMMAND "${CLANG_CXX}" ${NATIVE_CXX_FLAGS} -Wall -Wextra -Werror -c "${_cxx_src}" -o "${_cxx_obj}"
            DEPENDS "${_cxx_src}" ${LIBC_PUBLIC_HEADERS} ${_LIBC_CXX_ABI_HEADERS}
            COMMENT "Compiling native C++23 runtime ${_cxx_we}.cpp"
            VERBATIM
        )
        list(APPEND NATIVE_CXX_OBJS "${_cxx_obj}")
    endforeach()

    set(NATIVE_LIBCXX_A "${LIBC_OUT_DIR}/libvictorios_cxx.a")
    add_custom_command(
        OUTPUT "${NATIVE_LIBCXX_A}"
        COMMAND ${CMAKE_COMMAND} -E remove -f "${NATIVE_LIBCXX_A}"
        COMMAND "${LLVM_AR}" rcs "${NATIVE_LIBCXX_A}" ${NATIVE_CXX_OBJS}
        DEPENDS ${NATIVE_CXX_OBJS}
        COMMENT "Archiving native libvictorios_cxx.a"
        VERBATIM
    )

    file(GLOB _VTOP_TUI_SRCS CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/userspace/libs/tui/src/*.cpp"
        "${CMAKE_SOURCE_DIR}/userspace/programs/vtop/src/*.cpp"
    )
    set(VTOP_NATIVE_OBJS "")
    foreach(_src IN LISTS _VTOP_TUI_SRCS)
        file(RELATIVE_PATH _rel "${CMAKE_SOURCE_DIR}/userspace" "${_src}")
        string(REPLACE "/" "_" _flat "${_rel}")
        set(_obj "${NATIVE_CXX_OUT_DIR}/vtop_${_flat}.o")
        add_custom_command(
            OUTPUT "${_obj}"
            COMMAND "${CLANG_CXX}" ${NATIVE_CXX_FLAGS}
                -I "${CMAKE_SOURCE_DIR}/userspace/libs/tui/include"
                -I "${CMAKE_SOURCE_DIR}/userspace/programs/vtop/include"
                -Wall -Wextra -Werror
                -c "${_src}" -o "${_obj}"
            DEPENDS "${_src}" ${_VTOP_TUI_HEADERS} ${_LIBC_CXX_ABI_HEADERS}
            COMMENT "Compiling native vtop unit ${_rel}"
            VERBATIM
        )
        list(APPEND VTOP_NATIVE_OBJS "${_obj}")
    endforeach()

    set(VTOP_NATIVE_ELF "${CMAKE_BINARY_DIR}/vtop.elf")
    add_custom_command(
        OUTPUT "${VTOP_NATIVE_ELF}"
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
            -o "${VTOP_NATIVE_ELF}"
            "${NATIVE_CRTI_O}"
            "${CRT0_PIC_O}"
            ${VTOP_NATIVE_OBJS}
            "${NATIVE_LIBCXX_A}"
            "${NATIVE_LIBC_PIC_A}"
            "${NATIVE_LIBM_A}"
            "${NATIVE_CRTN_O}"
        DEPENDS
            "${NATIVE_CRTI_O}"
            "${CRT0_PIC_O}"
            ${VTOP_NATIVE_OBJS}
            "${NATIVE_LIBCXX_A}"
            "${NATIVE_LIBC_PIC_A}"
            "${NATIVE_LIBM_A}"
            "${NATIVE_CRTN_O}"
        COMMENT "Linking native static-PIE vtop.elf"
        VERBATIM
    )

    file(GLOB _VSH_ALL_SRCS CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/userspace/libs/json/src/*.cpp"
        "${CMAKE_SOURCE_DIR}/userspace/libs/lineedit/src/*.cpp"
        "${CMAKE_SOURCE_DIR}/userspace/programs/vsh/src/*.cpp"
    )
    list(APPEND _VSH_ALL_SRCS "${CMAKE_SOURCE_DIR}/userspace/libs/wsbc/src/Runtime.cpp")
    set(VSH_NATIVE_OBJS "")
    foreach(_src IN LISTS _VSH_ALL_SRCS)
        file(RELATIVE_PATH _rel "${CMAKE_SOURCE_DIR}/userspace" "${_src}")
        string(REPLACE "/" "_" _flat "${_rel}")
        set(_obj "${NATIVE_CXX_OUT_DIR}/vsh_${_flat}.o")
        add_custom_command(
            OUTPUT "${_obj}"
            COMMAND "${CLANG_CXX}" ${NATIVE_CXX_FLAGS}
                -I "${CMAKE_SOURCE_DIR}/userspace/libs/json/include"
                -I "${CMAKE_SOURCE_DIR}/userspace/libs/wsbc/include"
                -I "${CMAKE_SOURCE_DIR}/userspace/libs/lineedit/include"
                -I "${CMAKE_SOURCE_DIR}/userspace/programs/vsh/include"
                -Wall -Wextra -Werror
                -c "${_src}" -o "${_obj}"
            DEPENDS "${_src}" ${_VSH_ALL_HEADERS} ${_LIBC_CXX_ABI_HEADERS}
            COMMENT "Compiling native vsh unit ${_rel}"
            VERBATIM
        )
        list(APPEND VSH_NATIVE_OBJS "${_obj}")
    endforeach()

    set(VSH_NATIVE_ELF "${CMAKE_BINARY_DIR}/vsh.elf")
    add_custom_command(
        OUTPUT "${VSH_NATIVE_ELF}"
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
            -o "${VSH_NATIVE_ELF}"
            "${NATIVE_CRTI_O}"
            "${CRT0_PIC_O}"
            ${VSH_NATIVE_OBJS}
            "${NATIVE_LIBCXX_A}"
            "${NATIVE_LIBC_PIC_A}"
            "${NATIVE_LIBM_A}"
            "${NATIVE_CRTN_O}"
        DEPENDS
            "${NATIVE_CRTI_O}"
            "${CRT0_PIC_O}"
            ${VSH_NATIVE_OBJS}
            "${NATIVE_LIBCXX_A}"
            "${NATIVE_LIBC_PIC_A}"
            "${NATIVE_LIBM_A}"
            "${NATIVE_CRTN_O}"
        COMMENT "Linking native static-PIE vsh.elf"
        VERBATIM
    )

    add_custom_target(native_user_programs ALL
        DEPENDS "${VSH_NATIVE_ELF}" "${VTOP_NATIVE_ELF}"
    )

    set(RAMDISK_NATIVE_CXX_ARGS --vsh "${VSH_NATIVE_ELF}" --vtop "${VTOP_NATIVE_ELF}")
    set(RAMDISK_NATIVE_CXX_DEPENDS "${VSH_NATIVE_ELF}" "${VTOP_NATIVE_ELF}")
else()
    set(RAMDISK_NATIVE_CXX_ARGS "")
    set(RAMDISK_NATIVE_CXX_DEPENDS "")
    message(STATUS "libc++ headers (__config) not found; skipping native libvictorios_cxx.a, vsh.elf, and vtop.elf build.")
endif()
