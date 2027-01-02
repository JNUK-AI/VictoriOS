#include "KernelDeclarations.hpp"
#include "KernelSvcLaunch.hpp"

/// @brief Ring-3 boot server capability provisioning and Milestone 5/6 startup.
namespace victorios::kernel {

/// @brief Table entry describing one Milestone 5 (`M5`) CNode capability insertion.
/// @satisfies VICTORIOS-SMP-001-11
struct M5CapEntry {
    /// @brief Target CNode index in `m5CNodes[0..5]`.
    uint8_t cnodeIdx;
    /// @brief Target slot index inside the CNode.
    uint32_t slot;
    /// @brief Capability kind.
    victorios::ipc::CapabilityKind kind;
    /// @brief Permission bitmask.
    uint32_t rights;
    /// @brief Kernel object identifier.
    uint64_t objectId;
    /// @brief Optional endpoint badge.
    uint64_t badge;
};

/// @brief Choose the active `I210`/`igb` port index from `etc/net_port` when multiple ports exist.
/// @param found Number of discovered `I210`/`igb` controllers.
/// @return Zero-based selected port index.
/// @satisfies VICTORIOS-SMP-001-23
static size_t selectConfiguredNicPort(size_t found) noexcept
{
    KernelState& st = kernelState();
    victorios::fs::TarEntryView portCfg {};
    if ((found < 2U) || st.ramdiskTarSpan.empty()
        || !victorios::fs::TarArchive::findEntry(st.ramdiskTarSpan, "etc/net_port", portCfg) || portCfg.data.empty()) {
        return 0U;
    }
    const char ch = static_cast<char>(portCfg.data[0]);
    if ((ch == '1')
        || ((portCfg.data.size() >= 4U) && (portCfg.data[0] == 'e') && (portCfg.data[1] == 't')
            && (portCfg.data[2] == 'h') && (portCfg.data[3] == '1'))) {
        return 1U;
    }
    return 0U;
}

/// @brief Probe reachable `PCI` buses for Intel `e1000` or multi-port `I210`/`igb` controllers.
/// @satisfies VICTORIOS-SMP-001-23
bool findSupportedNic(victorios::hal::PciDeviceLocation& outLoc, size_t& outDmaPages, const char*& outBanner) noexcept
{
    using Pci       = victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>;
    KernelState& st = kernelState();
    outDmaPages     = 0U;
    outBanner       = nullptr;
    if (Pci::findDeviceAllBuses(victorios::hal::kE1000VendorId, victorios::hal::kE1000DeviceId, outLoc)
        && (outLoc.bar0 != 0ULL)) {
        st.discoveredNicCount = 1U;
        st.activeNicPortIndex = 0U;
        outDmaPages           = victorios::hal::kE1000DmaPages;
        outBanner             = "[VICTORIOS] PCI e1000: OK\n";
        return true;
    }
    constexpr uint16_t kI210FamilyIds[3] { 0x1533U, 0x1539U, 0x10C9U };
    victorios::hal::PciDeviceLocation nics[4] {};
    size_t found = 0U;
    for (size_t k = 0U; (k < 3U) && (found < 4U); ++k) {
        victorios::hal::PciDeviceLocation batch[4] {};
        const size_t n = Pci::findDevicesAllBuses(0x8086U, kI210FamilyIds[k], batch, 4U - found);
        for (size_t i = 0U; (i < n) && (found < 4U); ++i) {
            if (batch[i].bar0 != 0ULL) {
                nics[found++] = batch[i];
            }
        }
    }
    if (found == 0U) {
        return false;
    }
    const size_t selectedIdx = selectConfiguredNicPort(found);
    st.discoveredNicCount    = static_cast<uint8_t>(found);
    st.activeNicPortIndex    = static_cast<uint8_t>(selectedIdx);
    outLoc                   = nics[selectedIdx];
    outDmaPages              = 18U;
    outBanner                = "[VICTORIOS] PCI i210/igb: OK\n";
    return true;
}

/// @brief Mint `PS/2` single-port and optional framebuffer capabilities into `drv.elf` (`CNode[0]`).
/// @param cnode Target driver server CNode.
/// @return True when all capabilities inserted cleanly.
/// @satisfies VICTORIOS-SMP-001-23
bool populateDrvVtyCapsM5(victorios::ipc::CNode& cnode) noexcept
{
    KernelState& st                               = kernelState();
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr uint32_t kRd                        = victorios::ipc::kRightRead;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;
    constexpr victorios::ipc::CapabilityKind kIo  = victorios::ipc::CapabilityKind::IoPort;
    const victorios::ipc::Capability ps2Data { kIo, victorios::ipc::CapabilityRights { kRw },
        victorios::ipc::encodeIoPortRange(0x0060U, 1U), 0ULL };
    const victorios::ipc::Capability ps2Status { kIo, victorios::ipc::CapabilityRights { kRw },
        victorios::ipc::encodeIoPortRange(0x0064U, 1U), 0ULL };
    if (!cnode.insert(7U, ps2Data) || !cnode.insert(8U, ps2Status) || !populateDrvPlatformCaps(cnode)) {
        return false;
    }
    constexpr uint32_t kAll = victorios::ipc::kRightAll;
    if ((st.fbMmioFrameId == 0ULL) || (st.fbInfoFrameId == 0ULL)) {
        return true;
    }
    const victorios::ipc::Capability fbMmio { kMem, victorios::ipc::CapabilityRights { kAll }, st.fbMmioFrameId, 0ULL };
    const victorios::ipc::Capability fbInfo { kMem, victorios::ipc::CapabilityRights { kRd }, st.fbInfoFrameId, 0ULL };
    return cnode.insert(5U, fbMmio) && cnode.insert(6U, fbInfo);
}

/// @brief Attach optional framebuffer, `PS/2`, `AHCI`, and `e1000` hardware capabilities to `m5CNodes`.
/// @return True when all device capabilities inserted cleanly.
/// @satisfies VICTORIOS-SMP-001-23
bool populateM5DeviceCNodes() noexcept
{
    KernelState& st                               = kernelState();
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;
    if (!populateDrvVtyCapsM5(st.m5CNodes[0])) {
        return false;
    }
    if ((st.blkMmioFrameId != 0ULL) && (st.blkDmaFrameId != 0ULL)) {
        const victorios::ipc::Capability mmio { kMem, victorios::ipc::CapabilityRights { kRw }, st.blkMmioFrameId,
            0ULL };
        const victorios::ipc::Capability dma { kMem, victorios::ipc::CapabilityRights { kRw }, st.blkDmaFrameId, 0ULL };
        if (!st.m5CNodes[1].insert(3U, mmio) || !st.m5CNodes[1].insert(4U, dma)) {
            return false;
        }
    }
    if ((st.nicMmioFrameId == 0ULL) || (st.nicDmaFrameId == 0ULL)) {
        return true;
    }
    const victorios::ipc::Capability mmio { kMem, victorios::ipc::CapabilityRights { kRw }, st.nicMmioFrameId, 0ULL };
    const victorios::ipc::Capability dma { kMem, victorios::ipc::CapabilityRights { kRw }, st.nicDmaFrameId, 0ULL };
    if (!st.m5CNodes[3].insert(3U, mmio) || !st.m5CNodes[3].insert(4U, dma)) {
        return false;
    }
    if (st.ioApicReady && (st.nicIrqGsi < victorios::arch::x86_64::kMaxIoApicIrqs)) {
        const victorios::ipc::Capability irqCap { victorios::ipc::CapabilityKind::Irq,
            victorios::ipc::CapabilityRights { kRw }, victorios::ipc::encodeIrqGsi(st.nicIrqGsi), 0ULL };
        return st.m5CNodes[3].insert(5U, irqCap);
    }
    return true;
}

/// @brief Populate `m5CNodes[0..5]` with endpoints, IPC frames, and optional device capabilities.
/// @param eps Endpoint IDs `[drv, blk, vfs, net, posix]`.
/// @param fids Frame IDs `[cliPosix, posixVfs, vfsDrv, posixNet, vfsBlk]`.
/// @param ramdiskFrameId Registered ramdisk frame ID.
/// @return True when all capabilities inserted cleanly.
/// @satisfies VICTORIOS-SMP-001-11
bool populateM5CNodes(const uint64_t (&eps)[5], const uint64_t (&fids)[5], uint64_t ramdiskFrameId) noexcept
{
    KernelState& st                               = kernelState();
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr uint32_t kAll                       = victorios::ipc::kRightAll;
    constexpr uint32_t kRd                        = victorios::ipc::kRightRead;
    constexpr uint32_t kWr                        = victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kEp  = victorios::ipc::CapabilityKind::Endpoint;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;

    const uint64_t cmosPort = victorios::ipc::encodeIoPortRange(victorios::hal::kCmosIndexPort, 2U);
    const M5CapEntry entries[] {
        { 0U, 1U, kEp, kAll, eps[0], 0ULL },
        { 0U, 2U, kMem, kRw, fids[2], 0ULL },
        { 0U, 3U, kMem, kRd, ramdiskFrameId, 0ULL },
        { 0U, 4U, victorios::ipc::CapabilityKind::IoPort, kRw, cmosPort, 0ULL },
        { 1U, 1U, kEp, kAll, eps[1], 0ULL },
        { 1U, 2U, kMem, kRw, fids[4], 0ULL },
        { 2U, 1U, kEp, kAll, eps[2], 0ULL },
        { 2U, 2U, kEp, kWr, eps[0], 0x02ULL },
        { 2U, 3U, kMem, kRw, fids[1], 0ULL },
        { 2U, 4U, kMem, kRw, fids[2], 0ULL },
        { 2U, 5U, kEp, kWr, eps[1], 0x05ULL },
        { 2U, 6U, kMem, kRw, fids[4], 0ULL },
        { 3U, 1U, kEp, kAll, eps[3], 0ULL },
        { 3U, 2U, kMem, kRw, fids[3], 0ULL },
        { 4U, 1U, kEp, kAll, eps[4], 0ULL },
        { 4U, 2U, kEp, kWr, eps[2], 0x03ULL },
        { 4U, 3U, kMem, kRw, fids[0], 0ULL },
        { 4U, 4U, kMem, kRw, fids[1], 0ULL },
        { 4U, 5U, kEp, kWr, eps[3], 0x04ULL },
        { 4U, 6U, kMem, kRw, fids[3], 0ULL },
        { 5U, 1U, kEp, kWr, eps[4], 0x10ULL },
        { 5U, 2U, kMem, kRw, fids[0], 0ULL },
    };
    for (const M5CapEntry& e : entries) {
        const victorios::ipc::Capability cap { e.kind, victorios::ipc::CapabilityRights { e.rights }, e.objectId,
            e.badge };
        if (!st.m5CNodes[e.cnodeIdx].insert(e.slot, cap)) {
            return false;
        }
    }
    return populateM5DeviceCNodes();
}

/// @brief Load all 6 Milestone 5 threads into their address spaces and configure server priorities.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param mods Boot modules `[drv, blk, vfs, net, posix, m5client]`.
/// @param clientPosixPhys Physical base of the client-to-POSIX IPC buffer.
/// @satisfies VICTORIOS-SMP-001-11
void loadM5Threads(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* const (&mods)[6], uint64_t clientPosixPhys) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    for (size_t i = 0U; i < 6U; ++i) {
        const UserModuleInitSpec spec { 10ULL + static_cast<uint64_t>(i), st.kernelPml4Phys, mods[i], &st.m5CNodes[i],
            bss.m5KernelStacks[i].top() };
        if (!initUserModuleThread(st.m5Threads[i], userSpace, spec)) {
            failBoot("[VICTORIOS] M5 load: FAIL\n");
        }
        if (i < 5U) {
            st.m5Threads[i].isProtectedServer = true;
            st.m5Threads[i].pinToBsp          = true;
            st.m5Threads[i].schedPolicy       = victorios::sched::kSchedRr;
            st.m5Threads[i].schedPriority     = victorios::sched::kSchedPriorityMax;
        }
        st.m5Threads[i].signalTableIdx = allocateSignalTable();
        if ((st.m5Threads[i].signalTableIdx < kMaxSignalTables)
            && (st.m5Threads[i].nextMmapAddr > st.processNextMmapAddr[st.m5Threads[i].signalTableIdx])) {
            st.processNextMmapAddr[st.m5Threads[i].signalTableIdx] = st.m5Threads[i].nextMmapAddr;
        }
    }
    st.m5Threads[5].ipcFramePhys = clientPosixPhys;
}

/// @brief Schedule and verify all 6 Milestone 5 threads exit with status zero.
/// @satisfies VICTORIOS-SMP-001-11
void executeAndVerifyM5Threads() noexcept
{
    KernelState& st = kernelState();
    if (!st.scheduler.initialize(&st.bootstrapThread)) {
        failBoot("[VICTORIOS] M5 sched: FAIL\n");
    }
    for (size_t i = 0U; i < 6U; ++i) {
        if (!st.scheduler.addThread(&st.m5Threads[i])) {
            failBoot("[VICTORIOS] M5 sched: FAIL\n");
        }
    }
    victorios::sched::ThreadControlBlock* m5First = st.scheduler.scheduleNext();
    if ((m5First == nullptr) || (m5First == &st.bootstrapThread)) {
        failBoot("[VICTORIOS] M5 sched: FAIL\n");
    }
    switchToThread(&st.bootstrapThread, m5First);
    for (size_t i = 0U; i < 6U; ++i) {
        if ((st.m5Threads[i].state != victorios::sched::ThreadState::Exited) || (st.m5Threads[i].exitCode != 0LL)) {
            failBoot("[VICTORIOS] M5 self-test FAIL\n");
        }
    }
    g_console.writeString("[VICTORIOS] M5 self-test PASS\n");
}

/// @brief Execute the Milestone 5 multi-server Ring-3 integration self-test.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param mods Boot modules `[drv, blk, vfs, net, posix, m5client]`.
/// @param ramdiskFrameId Registered ramdisk frame ID.
/// @satisfies VICTORIOS-SMP-001-11
void runM5SelfTest(KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* const (&mods)[6], uint64_t ramdiskFrameId) noexcept
{
    KernelState& st = kernelState();
    uint64_t eps[5] {};
    uint64_t fids[5] {};
    uint64_t phys[5] {};
    for (size_t i = 0U; i < 5U; ++i) {
        phys[i] = pageBackend.allocateZeroedIpcBuffer();
        if ((phys[i] == 0ULL) || (st.objectTable.createEndpoint(eps[i]) == nullptr)
            || !st.objectTable.registerFrame(phys[i], sizeof(victorios::ipc::SharedIpcBuffer), fids[i])) {
            failBoot("[VICTORIOS] M5 objects: FAIL\n");
        }
    }
    if (!populateM5CNodes(eps, fids, ramdiskFrameId)) {
        failBoot("[VICTORIOS] M5 load: FAIL\n");
    }
    loadM5Threads(userSpace, mods, phys[0]);
    executeAndVerifyM5Threads();
}

/// @brief Reset console editing state and detect interactive mode from `ramdisk.tar`.
/// @param tarSpan Read-only view of `ramdisk.tar`.
/// @satisfies VICTORIOS-SMP-001-11
void configureBootConsoleMode(victorios::types::Span<const uint8_t> tarSpan) noexcept
{
    KernelState& st = kernelState();
    victorios::fs::TarEntryView interactiveEntry {};
    st.interactiveConsole = victorios::fs::TarArchive::findEntry(tarSpan, "etc/interactive", interactiveEntry);
    st.consoleLineLen     = 0U;
    st.consoleLinePos     = 0U;
    st.consoleLineReady   = false;
    st.consoleRawMode     = false;
    st.consoleRawCount    = 0U;
    st.consoleRawPos      = 0U;
}

/// @brief Allocate the client IPC buffer pool and launch `M6` `hello_libc.elf` and `/bin/sh`.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param baseCfg Base `M6` configuration with server modules and ramdiskFrameId.
/// @param tarSpan Read-only view of `ramdisk.tar`.
/// @param skipBootSelfTests True when fast-boot skips `hello_libc.elf`.
/// @satisfies VICTORIOS-SMP-001-11
void runM6BootPrograms(KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    M6ProgramConfig baseCfg, victorios::types::Span<const uint8_t> tarSpan, bool skipBootSelfTests) noexcept
{
    KernelState& st = kernelState();
    for (size_t s = 0U; s < kMaxClientPoolSlots; ++s) {
        st.clientPoolFrames[s] = pageBackend.allocateZeroedIpcBuffer();
        if ((st.clientPoolFrames[s] == 0ULL)
            || !st.objectTable.registerFrame(
                st.clientPoolFrames[s], sizeof(victorios::ipc::SharedIpcBuffer), st.clientPoolFrameIds[s])) {
            failBoot("[VICTORIOS] M6 pool: FAIL\n");
        }
    }
    st.ramdiskTarSpan = tarSpan;
    if (!skipBootSelfTests) {
        victorios::fs::TarEntryView libcEntry {};
        if (victorios::fs::TarArchive::findEntry(tarSpan, "usr/libexec/tests/hello_libc.elf", libcEntry)) {
            const victorios::types::StringView helloArgv[] = { "/usr/libexec/tests/hello_libc.elf" };
            const victorios::types::StringView helloEnvp[] = { "PATH=/bin:/usr/bin:/usr/local/bin", "HOME=/" };
            baseCfg.elfSpan                                = libcEntry.data;
            baseCfg.argv                                   = helloArgv;
            baseCfg.envp                                   = helloEnvp;
            if (!runM6Program(pageBackend, userSpace, baseCfg)) {
                failBoot("[VICTORIOS] libc smoke: FAIL\n");
            }
            if ((st.cowForkCount > 0ULL) && (st.cowFaultCount > 0ULL)) {
                writeKernelConsole("[VICTORIOS] CoW fork: OK\n");
            }
        }
    }
    configureBootConsoleMode(tarSpan);
    victorios::fs::TarEntryView xcuEntry {};
    if (victorios::fs::TarArchive::findEntry(tarSpan, "bin/xcu", xcuEntry)) {
        const victorios::types::StringView xcuArgv[] = { "/bin/sh", "/etc/init.sh" };
        const victorios::types::StringView xcuEnvp[] = { "PATH=/bin:/usr/bin:/usr/local/bin", "HOME=/", "TERM=vt100" };
        baseCfg.elfSpan                              = xcuEntry.data;
        baseCfg.argv                                 = xcuArgv;
        baseCfg.envp                                 = xcuEnvp;
        if (!runM6Program(pageBackend, userSpace, baseCfg)) {
            failBoot("[VICTORIOS] M6 self-test FAIL\n");
        }
        writeKernelConsole("[VICTORIOS] M6 self-test PASS\n");
    }
}

/// @brief Configure fast `SYSCALL`/`SYSRET` MSRs and `SSE2` on the BSP.
/// @satisfies VICTORIOS-SMP-001-11
void initBspSyscallMsrs() noexcept
{
    enableSse2();
    writeMsr(victorios::abi::kMsrEfer,
        readMsr(victorios::abi::kMsrEfer) | victorios::abi::kEferSceBit | victorios::abi::kEferNxeBit);
    writeMsr(victorios::abi::kMsrStar,
        victorios::abi::encodeStarMsr(
            victorios::arch::x86_64::kSelectorKernelCode, victorios::arch::x86_64::kSelectorKernelData));
    writeMsr(victorios::abi::kMsrLstar, funcToAddr(&syscallEntry));
    writeMsr(victorios::abi::kMsrFmask, victorios::abi::kFmaskValue);
}

/// @brief Run the live fault-injection suite when `etc/edac_fault_inject` is present in `tarSpan`.
/// @param tarSpan Read-only view of `ramdisk.tar`.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active user address-space helper.
/// @satisfies VICTORIOS-SMP-001-11
void maybeRunFaultInjectFromRamdisk(victorios::types::Span<const uint8_t> tarSpan, KernelPageBackend& pageBackend,
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace) noexcept
{
    victorios::fs::TarEntryView faultInjectEntry {};
    if (!tarSpan.empty() && victorios::fs::TarArchive::findEntry(tarSpan, "etc/edac_fault_inject", faultInjectEntry)) {
        runLiveReliabilityFaultInjection(pageBackend, userSpace);
        const char* const raw = faultInjectEntry.data.empty()
            ? ""
            : static_cast<const char*>(static_cast<const void*>(faultInjectEntry.data.data()));
        const victorios::types::StringView modeText(raw, faultInjectEntry.data.size());
        kernelState().drvLiveFaultInjectMode = victorios::sys::parseLiveFaultInjectMode(modeText);
    }
}

/// @brief Register the optional `ironduke.boot` handoff module frame when present in `bootInfo`.
/// @param bootInfo Validated boot descriptor supplied by `BOOTX64.EFI`.
/// @return Registered frame identifier, or zero when `ironduke.boot` is absent.
/// @satisfies VICTORIOS-IRONDUKE-002-03
static uint64_t registerOptionalIronDukeBootFrame(const victorios::boot::BootInfo* bootInfo) noexcept
{
    const victorios::boot::BootModule* const bootMod = bootInfo->findModule("ironduke.boot");
    if (bootMod == nullptr) {
        return 0ULL;
    }
    uint64_t frameId = 0ULL;
    if (!kernelState().objectTable.registerFrame(bootMod->physicalBase, bootMod->sizeBytes, frameId)) {
        failBoot("[VICTORIOS] IronDuke boot frame: FAIL\n");
    }
    return frameId;
}

/// @brief Execute post-`SMP` bring-up stages and launch Ring-3 servers.
/// @satisfies VICTORIOS-SMP-001-11
void runPostSmpBootStages(const victorios::boot::BootInfo* bootInfo,
    victorios::mm::PageTableMapper<KernelPageBackend>& mapper, KernelPageBackend& pageBackend,
    victorios::types::Span<const uint8_t> tarSpan, bool skipBootSelfTests) noexcept
{
    kernelState().ramdiskTarSpan = tarSpan;
    if (!skipBootSelfTests) {
        runM3PreemptSelfTest();
    }
    initBspSyscallMsrs();
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(pageBackend);
    if (!skipBootSelfTests) {
        runM3Ring3SelfTest(userSpace);
    }
    const victorios::boot::BootModule* initMod   = bootInfo->findModule("init.elf");
    const victorios::boot::BootModule* clientMod = bootInfo->findModule("client.elf");
    if ((initMod == nullptr) || (!skipBootSelfTests && (clientMod == nullptr))) {
        failBoot("[VICTORIOS] M4 modules: FAIL\n");
    }
    if (!skipBootSelfTests) {
        runM4SelfTest(userSpace, initMod, clientMod);
    }
    probeHardwareAndIommu(bootInfo, mapper, pageBackend);

    const victorios::boot::BootModule* m5Mods[6] {
        bootInfo->findModule("drv.elf"),
        bootInfo->findModule("blk.elf"),
        bootInfo->findModule("vfs.elf"),
        bootInfo->findModule("net.elf"),
        bootInfo->findModule("posix.elf"),
        bootInfo->findModule("m5client.elf"),
    };
    const victorios::boot::BootModule* ramdiskMod = bootInfo->findModule("ramdisk.tar");
    uint64_t ramdiskFrameId                       = 0ULL;
    if ((m5Mods[1] == nullptr) || (ramdiskMod == nullptr)
        || !kernelState().objectTable.registerFrame(ramdiskMod->physicalBase, ramdiskMod->sizeBytes, ramdiskFrameId)) {
        failBoot("[VICTORIOS] M5 objects: FAIL\n");
    }
    if (!skipBootSelfTests) {
        runM5SelfTest(pageBackend, userSpace, m5Mods, ramdiskFrameId);
    }
    maybeRunFaultInjectFromRamdisk(tarSpan, pageBackend, userSpace);
    setM6SvcModule(bootInfo->findModule("svc.elf"));
    const M6ProgramConfig baseCfg { m5Mods[0], m5Mods[1], m5Mods[2], m5Mods[3], m5Mods[4], initMod, ramdiskFrameId, {},
        {}, {}, bootInfo->findModule("ironduke.elf"), registerOptionalIronDukeBootFrame(bootInfo) };
    runM6BootPrograms(pageBackend, userSpace, baseCfg, tarSpan, skipBootSelfTests);
}

} // namespace victorios::kernel
