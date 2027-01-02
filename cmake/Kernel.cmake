# ---------------------------------------------------------------------------
# Freestanding x86_64 Microkernel (kernel.elf)
# ---------------------------------------------------------------------------

set(KERNEL_ASM_SPECS
    "start:Start.S"
    "interrupts:Interrupts.S"
    "context:ContextSwitch.S"
    "userentry:UserEntry.S"
    "syscall:Syscall.S"
    "usersmoke:UserSmokeTest.S"
    "ap_trampoline:ApTrampoline.S"
)
set(KERNEL_ASM_OBJS "")
foreach(_spec IN LISTS KERNEL_ASM_SPECS)
    string(REPLACE ":" ";" _parts "${_spec}")
    list(GET _parts 0 _stem)
    list(GET _parts 1 _file)
    set(_obj "${CMAKE_BINARY_DIR}/kernel_${_stem}.o")
    add_custom_command(
        OUTPUT "${_obj}"
        COMMAND "${CLANG_CXX}"
            --target=x86_64-unknown-none-elf
            -c "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/${_file}"
            -o "${_obj}"
        DEPENDS "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/${_file}"
        COMMENT "Assembling kernel ${_file}"
        VERBATIM
    )
    list(APPEND KERNEL_ASM_OBJS "${_obj}")
endforeach()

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
    KernelSvcLaunch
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
    "${CMAKE_SOURCE_DIR}/kernel/KernelSvcLaunch.hpp"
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
    "${CMAKE_SOURCE_DIR}/include/victorios/ipc/SvcProtocol.hpp"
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
        ${KERNEL_ASM_OBJS}
        "${KERNEL_MEMOPS_OBJ}"
        ${KERNEL_CPP_OBJS}
    DEPENDS
        "${CMAKE_SOURCE_DIR}/kernel/arch/x86_64/linker.ld"
        ${KERNEL_ASM_OBJS}
        "${KERNEL_MEMOPS_OBJ}"
        ${KERNEL_CPP_OBJS}
    COMMENT "Linking microkernel kernel.elf"
    VERBATIM
)

add_custom_target(microkernel ALL DEPENDS "${KERNEL_ELF}")
