package VictoriosArchitecture {
    doc /* Five-layer system architecture, memory layout, and server IPC topology. */
    private import ScalarValues::*;
    private import VictoriosSmpArchitecture::*;
    private import VictoriosSyscallAbi::*;
    private import VictoriosIpcProtocol::*;
    private import SSEBlocks::*;
    private import WsbcBlocks::*;
    private import DiagramBlocks::*;
    private import TuiBlocks::*;
    private import VtopBlocks::*;
    private import JsonBlocks::*;
    private import HttpBlocks::*;
    private import GgufBlocks::*;
    private import TokenizerBlocks::*;
    private import SpeculativeBlocks::*;
    private import ComputeBlocks::*;
    private import OpenCLBlocks::*;
    private import LineeditBlocks::*;
    private import VshBlocks::*;
    private import I801Blocks::*;
    private import C610AhciBlocks::*;
    private import I210Blocks::*;
    private import XhciBlocks::*;
    private import EhciBlocks::*;
    private import HdaBlocks::*;
    private import EllesmereBlocks::*;
    private import Gk107glBlocks::*;
    private import XeonIioRasBlocks::*;
    private import XeonImcEdacBlocks::*;
    private import XeonPcuRasBlocks::*;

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
        doc /* Custom PE/COFF UEFI bootloader (boot/uefi/EfiMain.cpp, BOOTX64.EFI) with BootInfo v6 GOP framebuffer discovery and RAM pre-scan. */
    }

    part def IommuController {
        doc /* Intel VT-d IOMMU DMA remapping controller (include/victorios/hal/IommuVtd.hpp). */
    }

    part def EdacSubsystem {
        doc /* Configurable software RAM EDAC subsystem providing CRC-32C, Hamming SECDED, dual-frame replicas, permanent quarantine, and strict-trap stepping. */
    }

    part def RedundancySubsystem {
        doc /* Configurable (V, K, S) redundancy groups providing Active-Standby failover, Dual-Core Lockstep, TMR voting, Simplex fallback, and EDAC UE cutover. */
    }

    part def PostureSubsystem {
        doc /* Unified deployment posture, manifest schema, and offline build specification subsystem. */
    }

    part def CryptoSubsystem {
        doc /* Constant-time classical and post-quantum cryptography suite under include/victorios/crypto/. */
    }

    part def IntrusionToleranceSubsystem {
        doc /* Sub-500 ms Simplex worker containment, K-of-V security policy voting, and forward-secure BLAKE3 audit subsystem. */
    }

    part def Microkernel {
        doc /* Higher-half -O2 x86_64 microkernel (kernel/KernelMain.cpp and include/victorios/) with shared read-only vDSO clock page (seqlock-synchronised), lock-free syscall exit signal check, IF=0 register-only IpcCallFast (59) and timeout-capable IpcReplyRecvFast (60), lock-free non-blocking IrqWait fast path, per-CNode seqlock capability snapshots, direct-switch IPC handoff, O(1) ObjectTable endpoint lookup, 128-slot endpoint queues, 128-entry pending destroy PML4 pool, 136-entry PCID pool, true blocking WaitTid, striped g_vmLocks[16], epoch-gated reclaim, adaptive CPU 0 co-scheduling, same-CPU server FPU deferral, -fstack-protector-strong, %gs:16 cpuId, batched CR3-filtered TLB shootdowns with PCID NOFLUSH switching, per-endpoint L3 locks, multi-core AP scheduling with onCpu handoff, IF=1 g_execLock, g_consoleLock, ElfRoPageCache, lazy CoW zero-page .bss, IpcReplyRecv (58), lockstep CoW cloning, raw full-page ELF loads, per-CPU FS_BASE/CR3 caches, conditional secure-exec SHA-256, cached ELF64 relocations, zeroised 8 kB SharedIpcBuffer pools, etc/skip_selftests, kFlagRelroSealed, 256 MB shared regions, and RLIMIT hard ceilings. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        part layout : UserAddressSpaceLayout;
        part smp : SmpTopology;
        part locks : KernelLockHierarchy;
        part iommu : IommuController;
        part edac : EdacSubsystem;
        part redundancy : RedundancySubsystem;
        part posture : PostureSubsystem;
        part crypto : CryptoSubsystem;
        part intrusion : IntrusionToleranceSubsystem;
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
        doc /* Hardware serial console, GOP framebuffer VT100 VTY with /dev/fb0 handoff, UK PS/2 keyboard and mouse /dev/input0 events, Copilot diagnostics, CMOS RTC, vDSO tick sampling, tick-gated USB IRQ polling, fused timeout reply-receive IPC, and read-only ramdisk server (userspace/drv/DriverMain.cpp). */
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
        doc /* Virtual File System server (userspace/vfs/VfsMain.cpp): ext2 with bounded 256-sector write-back cache, 8-sector read-ahead, 15-sector blk.elf transfers over 8 KiB SharedIpcBuffer, tar, FIFOs, DAC, device forwarding, and Ring-3 mount delegation. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        part ops : VfsOps;
    }

    part def NicDriverServer {
        doc /* Minimal parser-free e1000 DMA driver server (userspace/nicdrv/NicDrvMain.cpp) communicating via bounded NicShmRing. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        port supervise : SupervisionPort;
    }

    part def NetServer {
        doc /* Network stack server (userspace/net/NetMain.cpp): e1000, loopback sockets, SO_RCVTIMEO forwarding on kErrAgain in NetOp::RecvFrom, and needsHardwareRx bypass for local and AF_UNIX sockets. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        port supervise : SupervisionPort;
        part ops : NetOps;
    }

    part def PosixServer {
        doc /* POSIX personality server (userspace/posix/PosixMain.cpp): processes, FDs, locks with O(1) lock-free close bypass, batched futex-backed PollBatch, SEEK_END-only lseek size probes, IPC, in-process anonymous pipes and AF_UNIX stream socketpairs with S3 spinlock shared-read fast paths, SCM_RIGHTS descriptor passing, socket flag forwarding, sysIpcReplyRecv loops, cached VFS credentials/chroot, and 8 KiB client pool buffers. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        part ops : PosixOps;
    }

    part def TlsKeyBrokerServer {
        doc /* Isolated PKU-protected TLS 1.3 private-key broker daemon (userspace/tlsd/TlsKeyBrokerMain.cpp). */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        port supervise : SupervisionPort;
    }

    part def SshServer {
        doc /* Privilege-separated SSH daemon (userspace/sshd/SshdMain.cpp) confining pre-auth parsing inside a pledged child. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        port supervise : SupervisionPort;
    }

    part def WireGuardDaemon {
        doc /* Authenticated Layer-3 WireGuard Noise_IKpsk2 tunnel daemon (userspace/wg/WgMain.cpp) with silent MAC1 drops. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        port supervise : SupervisionPort;
    }

    part def IronDukeServer {
        doc /* Ring-3 copy-on-write Iron Duke filesystem server (userspace/ironduke/) speaking IronDukeOp IPC over 8192 B frames. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        port supervise : SupervisionPort;
    }

    part def ServiceManagerServer {
        doc /* Capability-routed Ring-3 userspace service manager server (svc.elf) orchestrating acyclic service graphs, hierarchical supervision trees, immutable BLAKE3 generations, and 4 kB ring-buffer logs. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
        port supervise : SupervisionPort;
        part ops : SvcOps;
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
        part nicdrv : NicDriverServer;
        part posix : PosixServer;
        part tlsd : TlsKeyBrokerServer;
        part sshd : SshServer;
        part wg : WireGuardDaemon;
        part ironduke : IronDukeServer;
        part svc : ServiceManagerServer;

        connection PosixToVfs connect posix.ipc to vfs.ipc;
        connection PosixToNet connect posix.ipc to net.ipc;
        connection SvcToPosix connect svc.ipc to posix.ipc;
        connection SvcToVfs connect svc.ipc to vfs.ipc;
        connection VfsToDrv connect vfs.ipc to drv.ipc;
        connection VfsToBlk connect vfs.ipc to blk.ipc;
        connection VfsToIronDuke connect vfs.ipc to ironduke.ipc;
        connection IronDukeToBlk connect ironduke.ipc to blk.ipc;
        connection InitSupervisesSvc connect init.supervise to svc.supervise;
        connection InitSupervisesNet connect init.supervise to net.supervise;
        connection InitSupervisesNicDrv connect init.supervise to nicdrv.supervise;
        connection InitSupervisesTlsd connect init.supervise to tlsd.supervise;
        connection InitSupervisesSshd connect init.supervise to sshd.supervise;
        connection InitSupervisesWg connect init.supervise to wg.supervise;
        connection InitSupervisesIronDuke connect init.supervise to ironduke.supervise;
        connection NetToNicDrv connect net.ipc to nicdrv.ipc;
        connection NetToTlsd connect net.ipc to tlsd.ipc;
        connection InitSupervisesDrv connect init.supervise to drv.supervise;
    }

    part def InTreeLibc {
        doc /* Optimised (-O2) freestanding C++23 C library (libc.a, libm.a, libc.so, static-PIE ld-victorios.so) with AT_SECURE loading, sealed PT_GNU_RELRO, pre-constructor canaries, %fs:0 TLS TID caching, SIGCANCEL-excluded IpcLockGuard, O(1) HeapAllocator direct lookup, fast decimal/hex/octal PrintfScanf, zero-extra-IPC Socket paths, ramdisk execve probe fast-path, SSE2/unaligned StringOps memcpy, wait4 yield fast-path, bounded 2-stack pthread recycling cache, pthread guard pages, futex stdio locks, __cxa_thread_atexit_impl, dl_iterate_phdr, batched sleeping poll, and madvise validation. */
        port syscall : SyscallPort;
        port ipc : IpcEndpointPort;
    }

    part def PosixUserland {
        doc /* Sovereign static-PIE multi-call XCU utilities, /bin/sh, /bin/svcctl, and POSIX.1-2024 Core OS artefacts under /bin and /lib. */
    }

    part def VerificationHarness {
        doc /* Pinned offline Fedora 44 Podman runner (tools/ci_container.py), parallel CTest gate scheduler (cmake/TestingAndGates.cmake), CMake file-length and compatibility audits (tools/cmake_audits.py), two-tier dataset pipeline (tools/bosun_dataset/), and Tier T8 exact-rational CTMC reliability verifier (tools/tier8_ctmc.py, tools/verify_tier8_ctmc.py) with offline qualification checks. */
    }

    part def ExternalUserspaceLibraries {
        doc /* Isolated hosted C++23 libraries under userspace/libs/ installing shared objects under /usr/lib when built dynamically, with local models and proofs. */
        part sse : SSEStreamEncoder;
        part wsbc : BytecodeRuntime;
        part diagram : PortableDiagram;
        part json : JsonCodecAndValidator;
        part http : HttpCodec;
        part gguf : GgufReader;
        part tokenizer : BpeTokenizerComponent;
        part speculative : NgramProposerComponent;
        part compute : ComputeHal;
        part opencl : OpenCLComputeBackend;
        part lineedit : LineeditEngine;
        part tui : TuiLibrary;
    }

    part def ExternalUserspacePrograms {
        doc /* Isolated hosted and manifest-confined userspace programs under userspace/programs/ installed under /usr/bin with local models and proofs. */
        part herald : HeraldProgram;
        part bosun : BosunProgram;
        part vsh : VshShell;
        part vtop : VtopProgram;
        part irondukectl : IronDukeCtlProgram;
    }

    part def IronDukeCtlProgram {
        doc /* Operator control utility for live /dev/ironduke mounts and offline Iron Duke images. */
    }

    part def HeraldProgram {
        doc /* CPU-only loopback inference service linking solely gguf, tokenizer, compute, speculative, json, http, and sse. */
    }

    part def BosunProgram {
        doc /* Offline diagnostics and verified configuration advisor speaking loopback SSE to Herald. */
    }

    part def ExternalUserspaceDrivers {
        doc /* Isolated freestanding Ring-3 device drivers under userspace/drivers/ with local models and proofs. */
        part i801 : I801SmbusController;
        part c610_ahci : C610AhciController;
        part i210 : I210Controller;
        part xhci : XhciController;
        part ehci : EhciController;
        part hda : HdaController;
        part ellesmere : EllesmereController;
        part gk107gl : Gk107glController;
        part xeon_iio_ras : XeonIioRasController;
        part xeon_imc_edac : XeonImcEdacController;
        part xeon_pcu_ras : XeonPcuRasController;
    }

    part def ModuleDagSpec {
        doc /* Acyclic dependency graph across the 17 header modules under include/victorios/. */
        attribute typesDeps : String = "";
        attribute archDeps : String = "";
        attribute abiDeps : String = "";
        attribute xcuDeps : String = "";
        attribute cryptoDeps : String = "arch, types";
        attribute schedDeps : String = "abi";
        attribute bootDeps : String = "crypto, types";
        attribute smpDeps : String = "types";
        attribute ipcDeps : String = "abi, sched, types";
        attribute libcDeps : String = "abi, crypto, ipc, types";
        attribute mmDeps : String = "abi, boot, ipc, sched, types";
        attribute halDeps : String = "mm, types";
        attribute sysDeps : String = "abi, arch, crypto, ipc, mm, sched, types";
        attribute fsDeps : String = "abi, crypto, mm, sys, types";
        attribute netDeps : String = "abi, crypto, sys, types";
        attribute tlsDeps : String = "abi, crypto, net, sys, types";
        attribute elfDeps : String = "abi, crypto, fs, mm, sched, sys, types";
    }

    part def IronDukeSubmodule {
        doc /* Self-verified freestanding C++23 Iron Duke header submodule pinned under external/fs/ironduke. */
    }

    part def ExternalEcosystemSubmodules {
        doc /* Self-verified external ecosystem submodules isolated under external/ placing target artefacts under /usr/local/bin and /usr/local/lib. */
        part ironduke : IronDukeSubmodule;
    }

    part def VictoriOsSystem {
        doc /* Complete VictoriOS system composed from bootloader through userland. */
        part moduleDag : ModuleDagSpec;
        part bootloader : UefiBootloader;
        part kernel : Microkernel;
        part servers : UserspaceServers;
        part libc : InTreeLibc;
        part userland : PosixUserland;
        part verificationHarness : VerificationHarness;
        part libs : ExternalUserspaceLibraries;
        part programs : ExternalUserspacePrograms;
        part drivers : ExternalUserspaceDrivers;
        part externalSubmodules : ExternalEcosystemSubmodules;
    }

    part victorios : VictoriOsSystem;
}
