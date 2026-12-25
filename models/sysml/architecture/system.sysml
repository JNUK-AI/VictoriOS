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
        attribute kUserVdsoPageAddr : Integer = 123145570742272;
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
        doc /* Higher-half -O2 -flto x86_64 microkernel (10 modular units under kernel/ with KernelInternal.hpp, pure-zero KernelBssStorage .bss layout, and include/victorios/ including verified SyscallOps.hpp, VmSyscallOps.hpp, ExecOps.hpp, and SignalSyscallOps.hpp) with inline currentCpuId(), dispatchHotSyscall(), shared read-only vDSO clock page (seqlock-synchronised), lock-free syscall exit signal check, register-only IpcCallFast (59) and IpcReplyRecvFast (60), direct-switch IPC handoff, O(1) ObjectTable endpoint lookup, 128-slot endpoint queues, 128-entry pending destroy PML4 pool, 136-entry PCID pool, true blocking WaitTid, striped g_vmLocks[16], epoch-gated reclaim, adaptive CPU 0 co-scheduling, same-CPU server FPU deferral, CPU-local IPC dispatch, split isProtectedServer and pinToBsp server roles, -fstack-protector-strong, %gs:16 cpuId, batched CR3-filtered TLB shootdowns with PCID NOFLUSH switching, per-endpoint L3 locks, multi-core AP scheduling with onCpu handoff, IF=1 g_execLock, g_consoleLock, ElfRoPageCache, lazy CoW zero-page .bss, IpcReplyRecv (58), lockstep CoW cloning, raw full-page ELF loads, per-CPU FS_BASE/CR3 caches, conditional secure-exec SHA-256, cached ELF64 relocations, zeroised 8 kB SharedIpcBuffer pools, etc/skip_selftests, kFlagRelroSealed, 4 MB shared regions, and RLIMIT hard ceilings. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        part layout : UserAddressSpaceLayout;
        part smp : SmpTopology;
        part locks : KernelLockHierarchy;
        part iommu : IommuController;
        part syscallAbi : SyscallAbiConstants;
        part vdsoAbi : VdsoAbiConstants;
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
        doc /* Virtual File System server (userspace/vfs/VfsMain.cpp): up to 4 pinned worker threads guarded by ServerLock UserRwLock, badge-keyed per-worker SharedIpcBuffer pools, ext2 with bounded 256-sector write-back cache, 8-sector read-ahead, 15-sector blk.elf transfers over 8 kB SharedIpcBuffer, tar, FIFOs, and DAC. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        part ops : VfsOps;
    }

    part def NetServer {
        doc /* Network stack server (userspace/net/NetMain.cpp): e1000, loopback sockets, badge-keyed per-worker SharedIpcBuffer pools, SO_RCVTIMEO forwarding on kErrAgain in NetOp::RecvFrom, and needsHardwareRx bypass for local and AF_UNIX sockets. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        port supervise : SupervisionPort;
        part ops : NetOps;
    }

    part def PosixServer {
        doc /* POSIX personality server (9 modular -flto units under userspace/posix/ with PosixInternal.hpp): up to 4 pinned worker threads guarded by ServerLock UserRwLock, per-worker VFS and net SharedIpcBuffer pools, processes, FDs, locks with O(1) lock-free close bypass, SEEK_END-only lseek size probes, IPC, in-process anonymous pipes and AF_UNIX stream socketpairs, socket flag forwarding, sysIpcReplyRecv loops, cached VFS credentials/chroot, and 8 kB client pool buffers. */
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
        doc /* Optimised (-O2) freestanding C++23 C library (libc.a, libm.a, libc.so, static-PIE ld-victorios.so) with read-only vDSO clock_gettime/gettimeofday reads, AT_SECURE loading, sealed PT_GNU_RELRO, pre-constructor canaries, %fs:0 TLS TID caching, SIGCANCEL-excluded IpcLockGuard, O(1) HeapAllocator direct lookup, fast decimal/hex/octal PrintfScanf, zero-extra-IPC Socket paths, ramdisk execve probe fast-path, SSE2/unaligned StringOps memcpy, wait4 yield fast-path, bounded 2-stack pthread recycling cache, pthread guard pages, and futex stdio locks. */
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
