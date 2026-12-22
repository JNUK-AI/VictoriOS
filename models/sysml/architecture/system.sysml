package VictoriosArchitecture {
    doc /* Five-layer system architecture, memory layout, and server IPC topology. */
    private import ScalarValues::*;
    private import VictoriosSmpArchitecture::*;
    private import VictoriosSyscallAbi::*;
    private import VictoriosIpcProtocol::*;

    port def SyscallPort {
        doc /* Fast x86_64 syscall/sysret entry port into the microkernel. */
    }
    port def IpcEndpointPort {
        doc /* Synchronous capability-checked IPC rendezvous endpoint port. */
    }
    port def SupervisionPort {
        doc /* Server lifecycle supervision and restart control port. */
    }

    part def UserAddressSpaceLayout {
        doc /* Ring-3 user virtual address bounds from include/victorios/mm/Layout.hpp. */
        attribute kUserCodeBase : Integer = 4194304;
        attribute kLoaderInterpreterBase : Integer = 268435456;
        attribute kUserMmapBase : Integer = 35184372088832;
        attribute kUserMmapLimit : Integer = 105553116266496;
        attribute kUserIpcBufferBase : Integer = 123145302310912;
        attribute kUserIpcBufferLimit : Integer = 123145570746368;
        attribute kUserStackTop : Integer = 140737488347136;
        attribute kUserCanonicalLimit : Integer = 140737488355328;
    }

    part def UefiBootloader {
        doc /* Custom PE/COFF UEFI bootloader (boot/uefi/EfiMain.cpp, BOOTX64.EFI). */
    }

    part def IommuController {
        doc /* Intel VT-d IOMMU DMA remapping controller (include/victorios/hal/IommuVtd.hpp). */
    }

    part def Microkernel {
        doc /* Higher-half x86_64 microkernel (kernel/KernelMain.cpp and include/victorios/) with -fstack-protector-strong, kFlagRelroSealed, 4 MiB shared regions, and RLIMIT hard ceilings. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        part layout : UserAddressSpaceLayout;
        part smp : SmpTopology;
        part locks : KernelLockHierarchy;
        part iommu : IommuController;
        part syscallAbi : SyscallAbiConstants;
        part syscalls : SyscallNumbers;
        part plannedSyscalls : PlannedPhase4Syscalls;
        part errnoAbi : SyscallErrorNumbers;
        action apBootstrap : ApBootstrapSequence;
        action tlbShootdown : TlbShootdownProtocol;
    }

    part def InitServer {
        doc /* Root Ring-3 server (userspace/init/InitMain.cpp): capability minting and Milestone-6 badge-authenticated server supervision with bounded backoff restarts. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        port supervise : SupervisionPort;
    }

    part def DriverServer {
        doc /* Hardware console, CMOS RTC, and read-only ramdisk server (userspace/drv/DriverMain.cpp). */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        port supervise : SupervisionPort;
        part ops : DriverOps;
    }

    part def BlockServer {
        doc /* AHCI SATA block storage server (userspace/blk/BlkMain.cpp). */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        part ops : BlkOps;
    }

    part def VfsServer {
        doc /* Virtual File System server (userspace/vfs/VfsMain.cpp): ext2, tar, pipes, DAC. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        part ops : VfsOps;
    }

    part def NetServer {
        doc /* Network stack server (userspace/net/NetMain.cpp): e1000 and loopback sockets. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        port supervise : SupervisionPort;
        part ops : NetOps;
    }

    part def PosixServer {
        doc /* POSIX personality server (userspace/posix/PosixMain.cpp): processes, FDs, locks, IPC. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        part ops : PosixOps;
    }

    part def UserspaceServers {
        doc /* Isolated static position-independent executable (PIE) Ring-3 system servers with kernel-sealed PT_GNU_RELRO and their IPC/supervision connections. */
        part ipcEndpoint : IpcEndpointLayout;
        part ipcWire : IpcWireSizes;
        part init : InitServer;
        part drv : DriverServer;
        part blk : BlockServer;
        part vfs : VfsServer;
        part net : NetServer;
        part posix : PosixServer;

        connection PosixToVfs connect posix.ipc to vfs.ipc;
        connection PosixToNet connect posix.ipc to net.ipc;
        connection VfsToDrv connect vfs.ipc to drv.ipc;
        connection VfsToBlk connect vfs.ipc to blk.ipc;
        connection InitSupervisesNet connect init.supervise to net.supervise;
        connection InitSupervisesDrv connect init.supervise to drv.supervise;
    }

    part def InTreeLibc {
        doc /* Freestanding C++23 C library (libc.a, libm.a, libc.so, static-PIE ld-victorios.so) with AT_SECURE loading, sealed PT_GNU_RELRO, pre-constructor canaries, pthread guard pages, and futex stdio locks. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
    }

    part def PosixUserland {
        doc /* Sovereign static-PIE multi-call XCU utilities, /bin/sh, and POSIX.1-2024 userland applications. */
    }

    part def VictoriOsSystem {
        doc /* Complete VictoriOS system composed from bootloader through userland. */
        part bootloader : UefiBootloader;
        part kernel : Microkernel;
        part servers : UserspaceServers;
        part libc : InTreeLibc;
        part userland : PosixUserland;
    }

    part victorios : VictoriOsSystem;
}
