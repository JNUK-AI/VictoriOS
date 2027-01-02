# ---------------------------------------------------------------------------
# Freestanding Ring-3 Core Userspace ELFs (init, client, servers)
# ---------------------------------------------------------------------------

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

set(_BOOTSTRAP_USER_HEADERS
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
)

function(add_bootstrap_user_elf OBJ_PATH ELF_PATH ENTRY_SYM SRC_PATH)
    cmake_parse_arguments(BOOT "" "LABEL" "EXTRA_HDRS" ${ARGN})
    add_custom_command(
        OUTPUT "${OBJ_PATH}"
        COMMAND "${CLANG_CXX}"
            ${USER_COMMON_FLAGS}
            -c "${SRC_PATH}"
            -o "${OBJ_PATH}"
        DEPENDS
            "${SRC_PATH}"
            ${_BOOTSTRAP_USER_HEADERS}
            ${BOOT_EXTRA_HDRS}
        COMMENT "Compiling Ring-3 ${BOOT_LABEL}"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${ELF_PATH}"
        COMMAND "${LD_LLD}"
            -nostdlib
            -pie
            --no-dynamic-linker
            -Bsymbolic
            -z max-page-size=0x1000
            -z separate-code
            -z relro -z now
            -e "${ENTRY_SYM}"
            -o "${ELF_PATH}"
            "${OBJ_PATH}"
        DEPENDS "${OBJ_PATH}"
        COMMENT "Linking Ring-3 ${ELF_PATH}"
        VERBATIM
    )
endfunction()

set(USER_INIT_OBJ "${CMAKE_BINARY_DIR}/user_init.o")
set(USER_CLIENT_OBJ "${CMAKE_BINARY_DIR}/user_client.o")
set(INIT_ELF "${CMAKE_BINARY_DIR}/init.elf")
set(CLIENT_ELF "${CMAKE_BINARY_DIR}/client.elf")

add_bootstrap_user_elf("${USER_INIT_OBJ}" "${INIT_ELF}" initServerEntry
    "${CMAKE_SOURCE_DIR}/userspace/init/InitMain.cpp"
    LABEL "init server InitMain.cpp"
    EXTRA_HDRS "${CMAKE_SOURCE_DIR}/include/victorios/sys/InitSupervision.hpp"
)
add_bootstrap_user_elf("${USER_CLIENT_OBJ}" "${CLIENT_ELF}" ipcClientEntry
    "${CMAKE_SOURCE_DIR}/tests/userland/ClientMain.cpp"
    LABEL "client test ClientMain.cpp"
)

add_custom_target(userspace_modules ALL DEPENDS "${INIT_ELF}" "${CLIENT_ELF}")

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

set(USER_ELF_COMMON_HEADERS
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
    "${CMAKE_SOURCE_DIR}/include/victorios/ipc/SvcProtocol.hpp"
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
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/ServiceGenerationLoader.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/ServiceGraph.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/ServiceLogRing.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/ServiceManifest.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/ServiceManifestParser.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/ServiceProcFmt.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/ServiceSupervisor.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/sys/SysvIpc.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/types/Freestanding.hpp"
    "${CMAKE_SOURCE_DIR}/include/victorios/types/Ownership.hpp"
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
                ${USER_ELF_COMMON_HEADERS}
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
set(IRONDUKE_ELF "${CMAKE_BINARY_DIR}/ironduke.elf")
set(NET_ELF "${CMAKE_BINARY_DIR}/net.elf")
set(NICDRV_ELF "${CMAKE_BINARY_DIR}/nicdrv.elf")
set(TLSD_ELF "${CMAKE_BINARY_DIR}/tlsd.elf")
set(SSHD_ELF "${CMAKE_BINARY_DIR}/sshd.elf")
set(WG_ELF "${CMAKE_BINARY_DIR}/wg.elf")
set(SVC_ELF "${CMAKE_BINARY_DIR}/svc.elf")
set(POSIX_ELF "${CMAKE_BINARY_DIR}/posix.elf")
set(M5CLIENT_ELF "${CMAKE_BINARY_DIR}/m5client.elf")

add_user_elf(drv "${DRV_ELF}" driverServerEntry
    "${CMAKE_SOURCE_DIR}/userspace/drv/DriverMain.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drv/DriverFbInput.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drv/DriverPlatformDevices.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drv/DriverPlatformRuntime.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/drv/DriverXhciHid.cpp"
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
add_user_elf(svc "${SVC_ELF}" svcServerEntry
    "${CMAKE_SOURCE_DIR}/userspace/svc/SvcMain.cpp"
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
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixSvcBridgeOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixSvcBridgeOps.hpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixWaitSignalOps.cpp"
    "${CMAKE_SOURCE_DIR}/userspace/posix/PosixInternal.hpp"
)
add_user_elf(m5client "${M5CLIENT_ELF}" m5ClientEntry "${CMAKE_SOURCE_DIR}/tests/userland/M5ClientMain.cpp")
