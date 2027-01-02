# ---------------------------------------------------------------------------
# In-Tree Freestanding C++23 libc (libc.a, libm.a, libc_pic.a) and Smoke ELFs
# ---------------------------------------------------------------------------

set(LIBC_OUT_DIR "${CMAKE_BINARY_DIR}/libc")
file(MAKE_DIRECTORY "${LIBC_OUT_DIR}")

set(LIBC_ASM_FLAGS --target=x86_64-unknown-none-elf -c)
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
set(LIBC_PIC_CXX_FLAGS ${LIBC_CXX_FLAGS})
list(REMOVE_ITEM LIBC_PIC_CXX_FLAGS -fno-pie -fno-pic)
list(APPEND LIBC_PIC_CXX_FLAGS -fPIC)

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
    "${CMAKE_SOURCE_DIR}/include/victorios/ipc/SvcProtocol.hpp"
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
    "${CMAKE_SOURCE_DIR}/libc/include/sys/svc.h"
    "${CMAKE_SOURCE_DIR}/libc/src/ipc/IpcClient.hpp"
    "${CMAKE_SOURCE_DIR}/libc/src/loader/LoaderCore.hpp"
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

function(add_libc_cxx OUT_OBJ SRC_FILE)
    add_custom_command(
        OUTPUT "${OUT_OBJ}"
        COMMAND "${CLANG_CXX}" ${LIBC_CXX_FLAGS} ${ARGN} -c "${SRC_FILE}" -o "${OUT_OBJ}"
        DEPENDS "${SRC_FILE}" ${LIBC_PUBLIC_HEADERS}
        COMMENT "Compiling in-tree libc ${SRC_FILE}"
        VERBATIM
    )
endfunction()

function(add_libc_smoke_elf OUT_ELF OBJ_NAME SRC_REL EXTRA_HDRS)
    set(_obj "${LIBC_OUT_DIR}/${OBJ_NAME}.o")
    add_custom_command(
        OUTPUT "${_obj}"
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
            -c "${CMAKE_SOURCE_DIR}/${SRC_REL}"
            -o "${_obj}"
        DEPENDS "${CMAKE_SOURCE_DIR}/${SRC_REL}" ${EXTRA_HDRS}
        COMMENT "Compiling ${OBJ_NAME}.c"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${OUT_ELF}"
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
            -o "${OUT_ELF}"
            "${NATIVE_CRTI_O}"
            "${CRT0_PIC_O}"
            "${_obj}"
            "${NATIVE_LIBC_PIC_A}"
            "${NATIVE_CRTN_O}"
        DEPENDS
            "${NATIVE_CRTI_O}"
            "${CRT0_PIC_O}"
            "${_obj}"
            "${NATIVE_LIBC_PIC_A}"
            "${NATIVE_CRTN_O}"
        COMMENT "Linking ${OBJ_NAME}.elf"
        VERBATIM
    )
endfunction()

set(NATIVE_CRT0_O "${LIBC_OUT_DIR}/crt0.o")
set(NATIVE_CRTI_O "${LIBC_OUT_DIR}/crti.o")
set(NATIVE_CRTN_O "${LIBC_OUT_DIR}/crtn.o")
set(NATIVE_SIGRESTORER_O "${LIBC_OUT_DIR}/sigrestorer.o")
set(NATIVE_THREAD_ENTRY_O "${LIBC_OUT_DIR}/thread_entry.o")
set(NATIVE_SETJMP_O "${LIBC_OUT_DIR}/setjmp.o")
set(LOADER_ENTRY_O "${LIBC_OUT_DIR}/loader_entry.o")
set(CRT0_PIC_O "${LIBC_OUT_DIR}/crt0_pic.o")

add_libc_asm("${NATIVE_CRT0_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/crt0.S")
add_libc_asm("${NATIVE_CRTI_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/crti.S")
add_libc_asm("${NATIVE_CRTN_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/crtn.S")
add_libc_asm("${NATIVE_SIGRESTORER_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/sigrestorer.S")
add_libc_asm("${NATIVE_THREAD_ENTRY_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/thread_entry.S")
add_libc_asm("${NATIVE_SETJMP_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/setjmp.S")
add_libc_asm("${LOADER_ENTRY_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/loader_entry.S")
add_libc_asm("${CRT0_PIC_O}" "${CMAKE_SOURCE_DIR}/libc/arch/x86_64/crt0_pic.S")

set(LIBC_CORE_SOURCES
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
    "posix/SvcCtl.cpp"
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
    "loader/LoaderPhdr.cpp"
)
set(LIBM_SOURCES
    "math/Math.cpp"
    "math/MathExpLog.cpp"
    "math/MathTrig.cpp"
    "math/MathHypSpec.cpp"
    "math/MathFloat.cpp"
    "math/MathLongDouble.cpp"
    "math/MathComplex.cpp"
)
set(LIBC_PIC_EXTRA_SOURCES
    "loader/LoaderCore.cpp"
    "loader/LoaderDlopen.cpp"
    "loader/LdsoVerity.cpp"
    "loader/LoaderAdopt.cpp"
    "HostedCxxShim.cpp"
)
set(LIBC_PIC_SOURCES ${LIBC_CORE_SOURCES} ${LIBM_SOURCES} ${LIBC_PIC_EXTRA_SOURCES})

set(_LIBC_SEEN_STATIC_STEMS "")
set(LIBC_CORE_OBJS "")
foreach(_rel IN LISTS LIBC_CORE_SOURCES)
    get_filename_component(_stem "${_rel}" NAME_WE)
    if(_stem IN_LIST _LIBC_SEEN_STATIC_STEMS)
        message(FATAL_ERROR "Duplicate static libc object stem '${_stem}' from ${_rel}")
    endif()
    list(APPEND _LIBC_SEEN_STATIC_STEMS "${_stem}")
    set(_obj "${LIBC_OUT_DIR}/static_${_stem}.o")
    set(_extra "")
    if(_rel STREQUAL "string/String.cpp")
        set(_extra "-fno-builtin")
    endif()
    add_libc_cxx("${_obj}" "${CMAKE_SOURCE_DIR}/libc/src/${_rel}" ${_extra})
    list(APPEND LIBC_CORE_OBJS "${_obj}")
endforeach()

set(LIBM_OBJS "")
foreach(_rel IN LISTS LIBM_SOURCES)
    get_filename_component(_stem "${_rel}" NAME_WE)
    if(_stem IN_LIST _LIBC_SEEN_STATIC_STEMS)
        message(FATAL_ERROR "Duplicate static libc object stem '${_stem}' from ${_rel}")
    endif()
    list(APPEND _LIBC_SEEN_STATIC_STEMS "${_stem}")
    set(_obj "${LIBC_OUT_DIR}/static_${_stem}.o")
    add_libc_cxx("${_obj}" "${CMAKE_SOURCE_DIR}/libc/src/${_rel}")
    list(APPEND LIBM_OBJS "${_obj}")
endforeach()

set(LOADER_CORE_O "${LIBC_OUT_DIR}/loader_core.o")
add_libc_cxx("${LOADER_CORE_O}" "${CMAKE_SOURCE_DIR}/libc/src/loader/LoaderCore.cpp")

set(_LIBC_SEEN_PIC_STEMS "")
set(LIBC_PIC_OBJS "")
foreach(_rel IN LISTS LIBC_PIC_SOURCES)
    get_filename_component(_stem "${_rel}" NAME_WE)
    if(_stem IN_LIST _LIBC_SEEN_PIC_STEMS)
        message(FATAL_ERROR "Duplicate PIC libc object stem '${_stem}' from ${_rel}")
    endif()
    list(APPEND _LIBC_SEEN_PIC_STEMS "${_stem}")
    set(_obj "${LIBC_OUT_DIR}/pic_${_stem}.o")
    set(_extra "")
    if(_rel STREQUAL "string/String.cpp")
        set(_extra "-fno-builtin")
    endif()
    add_custom_command(
        OUTPUT "${_obj}"
        COMMAND "${CLANG_CXX}" ${LIBC_PIC_CXX_FLAGS} ${_extra} -c "${CMAKE_SOURCE_DIR}/libc/src/${_rel}" -o "${_obj}"
        DEPENDS "${CMAKE_SOURCE_DIR}/libc/src/${_rel}" ${LIBC_PUBLIC_HEADERS}
        COMMENT "Compiling position-independent libc ${_rel}"
        VERBATIM
    )
    list(APPEND LIBC_PIC_OBJS "${_obj}")
endforeach()

set(NATIVE_LIBC_A "${LIBC_OUT_DIR}/libc.a")
set(NATIVE_LIBM_A "${LIBC_OUT_DIR}/libm.a")
set(NATIVE_LIBC_PIC_A "${LIBC_OUT_DIR}/libc_pic.a")

add_custom_command(
    OUTPUT "${NATIVE_LIBC_A}"
    COMMAND ${CMAKE_COMMAND} -E remove -f "${NATIVE_LIBC_A}"
    COMMAND "${LLVM_AR}" rcs "${NATIVE_LIBC_A}"
        "${NATIVE_SIGRESTORER_O}" "${NATIVE_THREAD_ENTRY_O}" "${NATIVE_SETJMP_O}" ${LIBC_CORE_OBJS}
    DEPENDS "${NATIVE_SIGRESTORER_O}" "${NATIVE_THREAD_ENTRY_O}" "${NATIVE_SETJMP_O}" ${LIBC_CORE_OBJS}
    COMMENT "Archiving in-tree libc.a"
    VERBATIM
)

add_custom_command(
    OUTPUT "${NATIVE_LIBM_A}"
    COMMAND ${CMAKE_COMMAND} -E remove -f "${NATIVE_LIBM_A}"
    COMMAND "${LLVM_AR}" rcs "${NATIVE_LIBM_A}" ${LIBM_OBJS}
    DEPENDS ${LIBM_OBJS}
    COMMENT "Archiving in-tree libm.a"
    VERBATIM
)

add_custom_command(
    OUTPUT "${NATIVE_LIBC_PIC_A}"
    COMMAND ${CMAKE_COMMAND} -E remove -f "${NATIVE_LIBC_PIC_A}"
    COMMAND "${LLVM_AR}" rcs "${NATIVE_LIBC_PIC_A}"
        "${NATIVE_SIGRESTORER_O}" "${NATIVE_THREAD_ENTRY_O}" "${NATIVE_SETJMP_O}" ${LIBC_PIC_OBJS}
    DEPENDS "${NATIVE_SIGRESTORER_O}" "${NATIVE_THREAD_ENTRY_O}" "${NATIVE_SETJMP_O}" ${LIBC_PIC_OBJS}
    COMMENT "Archiving position-independent libc"
    VERBATIM
)

set(NATIVE_LIBC_SMOKE_ELF "${CMAKE_BINARY_DIR}/native_libc_smoke.elf")
set(HELLO_LIBC_ELF "${CMAKE_BINARY_DIR}/hello_libc.elf")

add_libc_smoke_elf("${NATIVE_LIBC_SMOKE_ELF}" "native_libc_smoke" "tests/userland/native_libc_smoke.c"
    "${CMAKE_SOURCE_DIR}/libc/include/errno.h;${CMAKE_SOURCE_DIR}/libc/include/setjmp.h;${CMAKE_SOURCE_DIR}/libc/include/stdlib.h;${CMAKE_SOURCE_DIR}/libc/include/unistd.h"
)
add_libc_smoke_elf("${HELLO_LIBC_ELF}" "hello_libc" "tests/userland/hello_libc.c"
    "${CMAKE_SOURCE_DIR}/libc/include/stdio.h;${CMAKE_SOURCE_DIR}/libc/include/sys/socket.h"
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
