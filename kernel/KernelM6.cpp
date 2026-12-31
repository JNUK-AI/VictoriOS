#include "KernelDeclarations.hpp"
#include "victorios/elf/UserElfLoader.hpp"

namespace victorios::kernel {

namespace {

/// @brief Allocated kernel endpoints and shared IPC frame IDs for one Milestone 6 (`M6`) pass.
/// @satisfies VICTORIOS-ABI-001-06
struct M6IpcResources {
    /// @brief Driver server endpoint ID.
    uint64_t drvEpId { 0ULL };
    /// @brief Block server endpoint ID.
    uint64_t blkEpId { 0ULL };
    /// @brief VFS server endpoint ID.
    uint64_t vfsEpId { 0ULL };
    /// @brief Network server endpoint ID.
    uint64_t netEpId { 0ULL };
    /// @brief POSIX server endpoint ID.
    uint64_t posixEpId { 0ULL };
    /// @brief Init supervisor endpoint ID.
    uint64_t initEpId { 0ULL };
    /// @brief POSIX-to-VFS shared buffer frame ID.
    uint64_t posixVfsFrameId { 0ULL };
    /// @brief VFS-to-driver shared buffer frame ID.
    uint64_t vfsDrvFrameId { 0ULL };
    /// @brief POSIX-to-network shared buffer frame ID.
    uint64_t posixNetFrameId { 0ULL };
    /// @brief VFS-to-block shared buffer frame ID.
    uint64_t vfsBlkFrameId { 0ULL };
    /// @brief Extra VFS worker buffer frame IDs.
    uint64_t extraVfsFrameIds[victorios::ipc::kMaxServerWorkers - 1U] {};
    /// @brief Extra network worker buffer frame IDs.
    uint64_t extraNetFrameIds[victorios::ipc::kMaxServerWorkers - 1U] {};
};

/// @brief Build a capability descriptor from its kind, rights, object ID, and badge.
/// @param kind Capability kind.
/// @param rights Permission bitmask.
/// @param id Kernel object identifier.
/// @param badge Optional endpoint badge.
/// @return Constructed `Capability`.
/// @satisfies VICTORIOS-ABI-001-06
victorios::ipc::Capability makeM6Cap(
    victorios::ipc::CapabilityKind kind, uint32_t rights, uint64_t id, uint64_t badge) noexcept
{
    return victorios::ipc::Capability {
        .kind     = kind,
        .rights   = victorios::ipc::CapabilityRights { rights },
        .objectId = id,
        .badge    = badge,
    };
}

/// @brief Allocate and register one shared IPC buffer frame in `objectTable`.
/// @param pageBackend Active physical page backend.
/// @param outFrameId Output registered ObjectTable frame ID.
/// @return True when allocated and registered cleanly.
/// @satisfies VICTORIOS-ABI-001-06
bool allocateRegisteredIpcBuf(const KernelPageBackend& pageBackend, uint64_t& outFrameId) noexcept
{
    const uint64_t phys = pageBackend.allocateZeroedIpcBuffer();
    return (phys != 0ULL)
        && kernelState().objectTable.registerFrame(phys, sizeof(victorios::ipc::SharedIpcBuffer), outFrameId);
}

/// @brief Allocate all 6 M6 server endpoints in `objectTable`.
/// @param out Output resource structure receiving endpoint IDs.
/// @return True when all 6 endpoints created cleanly.
/// @satisfies VICTORIOS-ABI-001-06
bool allocateM6Endpoints(M6IpcResources& out) noexcept
{
    victorios::ipc::ObjectTable& tbl = kernelState().objectTable;
    return (tbl.createEndpoint(out.drvEpId) != nullptr) && (tbl.createEndpoint(out.blkEpId) != nullptr)
        && (tbl.createEndpoint(out.vfsEpId) != nullptr) && (tbl.createEndpoint(out.netEpId) != nullptr)
        && (tbl.createEndpoint(out.posixEpId) != nullptr) && (tbl.createEndpoint(out.initEpId) != nullptr);
}

/// @brief Allocate endpoints and shared IPC buffers for one Milestone 6 (`M6`) pass.
/// @param pageBackend Active physical page backend.
/// @param out Output resource identifiers.
/// @return True when all endpoints and frames allocated cleanly.
/// @satisfies VICTORIOS-ABI-001-06
bool allocateM6IpcResources(const KernelPageBackend& pageBackend, M6IpcResources& out) noexcept
{
    if (!allocateM6Endpoints(out)) {
        return false;
    }
    uint64_t* baseFrames[4] { &out.posixVfsFrameId, &out.vfsDrvFrameId, &out.posixNetFrameId, &out.vfsBlkFrameId };
    for (uint64_t* fid : baseFrames) {
        if (!allocateRegisteredIpcBuf(pageBackend, *fid)) {
            return false;
        }
    }
    for (size_t w = 0U; w < victorios::ipc::kMaxServerWorkers - 1U; ++w) {
        if (!allocateRegisteredIpcBuf(pageBackend, out.extraVfsFrameIds[w])
            || !allocateRegisteredIpcBuf(pageBackend, out.extraNetFrameIds[w])) {
            return false;
        }
    }
    return true;
}

/// @brief Single capability table entry for table-driven M6 CNode initialisation.
/// @satisfies VICTORIOS-ABI-001-06
struct M6CapEntry {
    /// @brief Target CNode index in `m6CNodes[0..6]`.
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

/// @brief Insert a slice of `M6CapEntry` descriptors into `m6CNodes`.
/// @param entries Span of capability entries to insert.
/// @return True when every entry inserted cleanly.
/// @satisfies VICTORIOS-ABI-001-06
bool insertM6CapEntries(victorios::types::Span<const M6CapEntry> entries) noexcept
{
    KernelState& st = kernelState();
    for (const M6CapEntry& e : entries) {
        if (!st.m6CNodes[e.cnodeIdx].insert(e.slot, makeM6Cap(e.kind, e.rights, e.objectId, e.badge))) {
            return false;
        }
    }
    return true;
}

/// @brief Populate core `M6` server, client, and supervisor capability nodes.
/// @param res Allocated M6 endpoint and frame IDs.
/// @param ramdiskFrameId Ramdisk boot module frame ID.
/// @return True when all capabilities inserted cleanly.
/// @satisfies VICTORIOS-ABI-001-06
bool populateM6CoreCNodes(const M6IpcResources& res, uint64_t ramdiskFrameId) noexcept
{
    KernelState& st = kernelState();
    for (size_t i = 0U; i < 7U; ++i) {
        st.m6CNodes[i] = victorios::ipc::CNode {};
    }
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr uint32_t kAll                       = victorios::ipc::kRightAll;
    constexpr uint32_t kRd                        = victorios::ipc::kRightRead;
    constexpr uint32_t kWr                        = victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kEp  = victorios::ipc::CapabilityKind::Endpoint;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;

    const uint64_t cmosPort = victorios::ipc::encodeIoPortRange(victorios::hal::kCmosIndexPort, 2U);
    const M6CapEntry entries[] {
        { 0U, 1U, kEp, kAll, res.drvEpId, 0ULL },
        { 0U, 2U, kMem, kRw, res.vfsDrvFrameId, 0ULL },
        { 0U, 3U, kMem, kRd, ramdiskFrameId, 0ULL },
        { 0U, 4U, victorios::ipc::CapabilityKind::IoPort, kRw, cmosPort, 0ULL },
        { 1U, 1U, kEp, kAll, res.blkEpId, 0ULL },
        { 1U, 2U, kMem, kRw, res.vfsBlkFrameId, 0ULL },
        { 2U, 1U, kEp, kAll, res.vfsEpId, 0ULL },
        { 2U, 2U, kEp, kWr, res.drvEpId, 0x02ULL },
        { 2U, 3U, kMem, kRw, res.posixVfsFrameId, 0ULL },
        { 2U, 4U, kMem, kRw, res.vfsDrvFrameId, 0ULL },
        { 2U, 5U, kEp, kWr, res.blkEpId, 0x05ULL },
        { 2U, 6U, kMem, kRw, res.vfsBlkFrameId, 0ULL },
        { 3U, 1U, kEp, kAll, res.netEpId, 0ULL },
        { 3U, 2U, kMem, kRw, res.posixNetFrameId, 0ULL },
        { 4U, 1U, kEp, kAll, res.posixEpId, 0ULL },
        { 4U, 2U, kEp, kWr, res.vfsEpId, 0x03ULL },
        { 4U, 3U, kMem, kRw, st.clientPoolFrameIds[0], 0ULL },
        { 4U, 4U, kMem, kRw, res.posixVfsFrameId, 0ULL },
        { 4U, 5U, kEp, kWr, res.netEpId, 0x04ULL },
        { 4U, 6U, kMem, kRw, res.posixNetFrameId, 0ULL },
        { 4U, 7U, kEp, kWr, res.initEpId, 0x7FULL },
        { 5U, 1U, kEp, kWr, res.posixEpId, 0x100ULL },
        { 5U, 2U, kMem, kRw, st.clientPoolFrameIds[0], 0ULL },
        { 6U, 1U, kEp, kAll, res.initEpId, 0ULL },
    };
    if (!insertM6CapEntries(entries)) {
        return false;
    }
    const bool blkNeedsRamdisk = (st.drvLiveFaultInjectMode == victorios::sys::LiveFaultInjectMode::BlkIdleStall)
        || (st.drvLiveFaultInjectMode == victorios::sys::LiveFaultInjectMode::BlkInflightStall);
    return !blkNeedsRamdisk || st.m6CNodes[1].insert(5U, makeM6Cap(kMem, kRd, ramdiskFrameId, 0ULL));
}

/// @brief Mint `PS/2` single-port and optional framebuffer capabilities into `drv.elf` (`CNode[0]`).
/// @param cnode Target driver server CNode.
/// @return True when all capabilities inserted cleanly.
/// @satisfies VICTORIOS-VTY-002-03
bool populateDrvVtyCapsM6(victorios::ipc::CNode& cnode) noexcept
{
    KernelState& st                               = kernelState();
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr uint32_t kRd                        = victorios::ipc::kRightRead;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;
    constexpr victorios::ipc::CapabilityKind kIo  = victorios::ipc::CapabilityKind::IoPort;
    if (!cnode.insert(7U, makeM6Cap(kIo, kRw, victorios::ipc::encodeIoPortRange(0x0060U, 1U), 0ULL))
        || !cnode.insert(8U, makeM6Cap(kIo, kRw, victorios::ipc::encodeIoPortRange(0x0064U, 1U), 0ULL))
        || !populateDrvPlatformCaps(cnode)) {
        return false;
    }
    constexpr uint32_t kAll = victorios::ipc::kRightAll;
    if ((st.fbMmioFrameId == 0ULL) || (st.fbInfoFrameId == 0ULL)) {
        return true;
    }
    return cnode.insert(5U, makeM6Cap(kMem, kAll, st.fbMmioFrameId, 0ULL))
        && cnode.insert(6U, makeM6Cap(kMem, kRd, st.fbInfoFrameId, 0ULL));
}

/// @brief Populate framebuffer, `PS/2`, `AHCI`, and `e1000` capabilities into `drv.elf`, `blk.elf`, and `net.elf`.
/// @return True when all device capabilities inserted cleanly.
/// @satisfies VICTORIOS-VTY-002-03
bool populateM6DeviceCNodes() noexcept
{
    KernelState& st                               = kernelState();
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;
    if (!populateDrvVtyCapsM6(st.m6CNodes[0])) {
        return false;
    }
    if ((st.blkMmioFrameId != 0ULL) && (st.blkDmaFrameId != 0ULL)) {
        if (!st.m6CNodes[1].insert(3U, makeM6Cap(kMem, kRw, st.blkMmioFrameId, 0ULL))
            || !st.m6CNodes[1].insert(4U, makeM6Cap(kMem, kRw, st.blkDmaFrameId, 0ULL))) {
            return false;
        }
    }
    if ((st.nicMmioFrameId == 0ULL) || (st.nicDmaFrameId == 0ULL)) {
        return true;
    }
    if (!st.m6CNodes[3].insert(3U, makeM6Cap(kMem, kRw, st.nicMmioFrameId, 0ULL))
        || !st.m6CNodes[3].insert(4U, makeM6Cap(kMem, kRw, st.nicDmaFrameId, 0ULL))) {
        return false;
    }
    if (st.ioApicReady && (st.nicIrqGsi < victorios::arch::x86_64::kMaxIoApicIrqs)) {
        __atomic_store_n(&st.irqPendingCount[st.nicIrqGsi], 0ULL, __ATOMIC_RELEASE);
        (void)st.ioApic.maskGsi(st.nicIrqGsi);
        return st.m6CNodes[3].insert(
            5U, makeM6Cap(victorios::ipc::CapabilityKind::Irq, kRw, victorios::ipc::encodeIrqGsi(st.nicIrqGsi), 0ULL));
    }
    return true;
}

/// @brief Populate client pool and extra server worker capabilities into `m6CNodes`.
/// @param res Allocated M6 endpoint and frame IDs.
/// @return True when all pool and worker capabilities inserted cleanly.
/// @satisfies VICTORIOS-ABI-001-06
bool populateM6PoolAndWorkerCNodes(const M6IpcResources& res) noexcept
{
    KernelState& st                               = kernelState();
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kEp  = victorios::ipc::CapabilityKind::Endpoint;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;
    for (size_t s = 0U; s < kMaxClientPoolSlots; ++s) {
        if (!st.m6CNodes[4].insert(
                static_cast<uint32_t>(10U + s), makeM6Cap(kMem, kRw, st.clientPoolFrameIds[s], 0ULL))) {
            return false;
        }
    }
    for (size_t w = 0U; w < victorios::ipc::kMaxServerWorkers - 1U; ++w) {
        const uint32_t idx    = static_cast<uint32_t>(w);
        const uint64_t wBadge = static_cast<uint64_t>(w + 1U);
        const M6CapEntry workerCaps[6] {
            { 4U, 192U + idx, kEp, victorios::ipc::kRightWrite, res.vfsEpId,
                victorios::ipc::kVfsWorkerBadgeBase + wBadge },
            { 4U, 195U + idx, kMem, kRw, res.extraVfsFrameIds[w], 0ULL },
            { 4U, 198U + idx, kEp, victorios::ipc::kRightWrite, res.netEpId,
                victorios::ipc::kNetWorkerBadgeBase + wBadge },
            { 4U, 201U + idx, kMem, kRw, res.extraNetFrameIds[w], 0ULL },
            { 2U, 7U + idx, kMem, kRw, res.extraVfsFrameIds[w], 0ULL },
            { 3U, 6U + idx, kMem, kRw, res.extraNetFrameIds[w], 0ULL },
        };
        for (const M6CapEntry& e : workerCaps) {
            if (!st.m6CNodes[e.cnodeIdx].insert(e.slot, makeM6Cap(e.kind, e.rights, e.objectId, e.badge))) {
                return false;
            }
        }
    }
    return true;
}

/// @brief Map an 8-page randomised user stack for the initial M6 client and build its System V frame.
/// @param pageBackend Active physical page backend.
/// @param cliPml4 Client `PML4` physical address.
/// @param cliInfo Loaded client ELF metadata.
/// @param cfg Launch configuration holding `argv` and `envp`.
/// @param outRsp Output initial Ring-3 stack pointer.
/// @return True when the stack mapped and built cleanly.
/// @satisfies VICTORIOS-ABI-001-06
bool buildM6ClientStack(KernelPageBackend& pageBackend, uint64_t cliPml4, const victorios::mm::ElfLoadInfo& cliInfo,
    const M6ProgramConfig& cfg, uint64_t& outRsp) noexcept
{
    constexpr size_t kCliStackPages = 8U;
    const uint64_t cliStackTop      = randomizeUserStackTop();
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(pageBackend);
    const uint64_t stackFlags = victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute;
    uint64_t topPhys          = 0ULL;
    for (size_t i = 0U; i < kCliStackPages; ++i) {
        const uint64_t pv = cliStackTop - static_cast<uint64_t>(kCliStackPages - i) * victorios::mm::kPageSize4K;
        const uint64_t fp = pageBackend.allocateZeroedFrame();
        if (fp == 0ULL) {
            return false;
        }
        if (!mapper.mapPage4K(cliPml4, pv, fp, stackFlags)) {
            (void)pageBackend.freeFrame(fp);
            return false;
        }
        if (i + 1U == kCliStackPages) {
            topPhys = fp;
        }
    }
    uint8_t* topVirt                      = static_cast<uint8_t*>(pageBackend.physToVirt(topPhys));
    const victorios::elf::AuxEntry auxv[] = {
        { victorios::elf::kAtPhdr, cliInfo.phdrVaddr },
        { victorios::elf::kAtPhent, cliInfo.phentSize },
        { victorios::elf::kAtPhnum, cliInfo.phnum },
        { victorios::elf::kAtPagesz, victorios::mm::kPageSize4K },
        { victorios::elf::kAtEntry, cliInfo.entryAddress },
    };
    uint8_t atRandom[16] {};
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort entropy fill on fallback path
    (void)kernelRandomBytes(atRandom, sizeof(atRandom));
    const bool ok = (topVirt != nullptr)
        && victorios::elf::UserStackBuilder::build(
            victorios::elf::UserStackRequest {
                .stackBuf     = victorios::types::Span<uint8_t>(topVirt, victorios::mm::kPageSize4K),
                .stackTopVirt = cliStackTop,
                .argv         = cfg.argv,
                .envp         = cfg.envp,
                .auxv         = auxv,
                .randomBytes  = victorios::types::Span<const uint8_t>(atRandom, sizeof(atRandom)),
            },
            outRsp);
    victorios::mm::zeroizeBytes(atRandom, sizeof(atRandom));
    return ok;
}

/// @brief Initialise the initial `M6` client thread from `cfg.elfSpan`.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param cfg Milestone 6 launch configuration.
/// @return True when the client address space and TCB initialised cleanly.
/// @satisfies VICTORIOS-VTY-002-03
bool initM6ClientThread(KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const M6ProgramConfig& cfg) noexcept
{
    KernelState& st        = kernelState();
    const uint64_t cliPml4 = userSpace.create(st.kernelPml4Phys);
    uint64_t cliBias       = 0ULL;
    victorios::mm::ElfLoadInfo cliInfo {};
    uint64_t initialRsp = 0ULL;
    const victorios::mm::SharedRegionSpec ipcSpec { victorios::ipc::kClientPosixBufAddr, st.clientPoolFrames[0],
        sizeof(victorios::ipc::SharedIpcBuffer), true, false };
    const victorios::elf::UserElfLoader<KernelPageBackend> elfLoader(pageBackend);
    if ((cliPml4 == 0ULL) || !computeInitialImageLoadBias(cfg.elfSpan, cliBias)
        || !elfLoader.loadElf64WithInfo(
            cliPml4, cfg.elfSpan, cliInfo, victorios::mm::ElfLoadOptions { cliBias, nullptr, st.zeroPagePhys })
        || !buildM6ClientStack(pageBackend, cliPml4, cliInfo, cfg, initialRsp)
        || !userSpace.mapSharedRegion(cliPml4, ipcSpec) || !mapVdsoIntoUserSpace(userSpace, cliPml4)) {
        return false;
    }

    victorios::sched::ThreadControlBlock& cli = st.m6Threads[5];
    cli                                       = victorios::sched::ThreadControlBlock {};
    cli.tid                                   = st.nextUserTid++;
    cli.tgid                                  = cli.tid;
    cli.isUser                                = true;
    cli.pml4Physical                          = cliPml4;
    cli.userEntry                             = cliInfo.entryAddress;
    cli.userStackTop                          = initialRsp;
    cli.rootCNode                             = &st.m6CNodes[5];
    cli.ipcFramePhys                          = st.clientPoolFrames[0];
    cli.clientSlot                            = 0U;
    cli.pcid                                  = 7U;
    cli.signalTableIdx                        = allocateSignalTable();
    if (cli.signalTableIdx < kMaxSignalTables) {
        const uint64_t minNext
            = cliBias != 0ULL ? (cliBias + cliInfo.spanSize + 16ULL * victorios::mm::kPageSize4K) : 0ULL;
        if (minNext > st.processNextMmapAddr[cli.signalTableIdx]) {
            st.processNextMmapAddr[cli.signalTableIdx] = minNext;
        }
        cli.nextMmapAddr = st.processNextMmapAddr[cli.signalTableIdx];
    }
    cli.kernelStackTop = kernelBss().m6KernelStacks[5].top();
    cli.savedRsp       = victorios::sched::prepareKernelThreadStack(
        cli.kernelStackTop, funcToAddr(&kernelThreadTrampoline), funcToAddr(&userThreadEntry), ptrToAddr(&cli));
    if (cli.savedRsp != 0ULL) {
        edacRegisterUserPages(cliPml4, victorios::mm::EdacDomain::Userspace, cfg.argv.empty() ? "" : cfg.argv[0]);
    }
    return cli.savedRsp != 0ULL;
}
} // namespace

/// @brief Configure protected server flags, `PCID`, signal table, and round-robin priority on `thread`.
/// @satisfies VICTORIOS-VTY-002-03
void configureProtectedServerThread(victorios::sched::ThreadControlBlock& thread, uint16_t pcid, bool pinToBsp) noexcept
{
    KernelState& st          = kernelState();
    thread.isProtectedServer = true;
    thread.pinToBsp          = pinToBsp;
    thread.pcid              = pcid;
    thread.signalTableIdx    = allocateSignalTable();
    if ((thread.signalTableIdx < kMaxSignalTables)
        && (thread.nextMmapAddr > st.processNextMmapAddr[thread.signalTableIdx])) {
        st.processNextMmapAddr[thread.signalTableIdx] = thread.nextMmapAddr;
    }
    thread.schedPolicy   = victorios::sched::kSchedRr;
    thread.schedPriority = victorios::sched::kSchedPriorityMax;
}

namespace {

/// @brief Initialise the 5 `M6` server threads, `init` supervisor thread, and `m6Supervisor` state.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param serverMods Array of 5 server boot modules.
/// @param initMod Init supervisor boot module.
/// @param m6Supervisor Supervisor instance to populate.
/// @return True when all 6 server/init threads initialised cleanly.
/// @satisfies VICTORIOS-VTY-002-03
bool initM6ServerThreads(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* const (&serverMods)[5], const victorios::boot::BootModule* initMod,
    victorios::sys::InitSupervisor& m6Supervisor) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    invalidatePcidCache(0ULL);
    for (size_t i = 0U; i < 5U; ++i) {
        const UserModuleInitSpec spec { st.nextUserTid++, st.kernelPml4Phys, serverMods[i], &st.m6CNodes[i],
            bss.m6KernelStacks[i].top() };
        if (!initUserModuleThread(st.m6Threads[i], userSpace, spec)) {
            return false;
        }
        configureProtectedServerThread(st.m6Threads[i], static_cast<uint16_t>(1U + i), false);
        edacRegisterUserPages(st.m6Threads[i].pml4Physical, victorios::mm::EdacDomain::Servers, "");
        (void)m6Supervisor.registerService(static_cast<uint32_t>(i + 1U), static_cast<uint32_t>(i + 1U), 3U);
        (void)m6Supervisor.markStarted(static_cast<uint32_t>(i + 1U), st.m6Threads[i].tid);
    }
    const UserModuleInitSpec initSpec { st.nextUserTid++, st.kernelPml4Phys, initMod, &st.m6CNodes[6],
        bss.m6KernelStacks[6].top() };
    if (!initUserModuleThread(st.m6Threads[6], userSpace, initSpec)) {
        return false;
    }
    configureProtectedServerThread(st.m6Threads[6], 6U, true);
    edacRegisterUserPages(st.m6Threads[6].pml4Physical, victorios::mm::EdacDomain::Servers, "");
    return true;
}

} // namespace

/// @brief Stop and reclaim any sibling threads sharing `oldPml4`.
/// @satisfies VICTORIOS-VTY-002-03
bool drainM6ServerSiblings(uint64_t oldPml4, int64_t exitCode) noexcept
{
    if (oldPml4 == 0ULL) {
        return true;
    }
    KernelState& st        = kernelState();
    bool siblingStillOnCpu = false;
    victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    for (size_t j = 0U; j < kMaxSpawnedUserThreads; ++j) {
        if (!st.spawnedSlotUsed[j] || (st.spawnedThreads[j].pml4Physical != oldPml4)) {
            continue;
        }
        if (st.spawnedThreads[j].state != victorios::sched::ThreadState::Exited) {
            (void)st.objectTable.unlinkThreadFromAllEndpoints(&st.spawnedThreads[j]);
            st.scheduler.exitThread(&st.spawnedThreads[j], exitCode);
        }
        if (__atomic_load_n(&st.spawnedThreads[j].onCpu, __ATOMIC_ACQUIRE) != 0U) {
            siblingStillOnCpu = true;
        } else {
            discardFpuOwnerIfMatching(&st.spawnedThreads[j]);
            (void)st.objectTable.unlinkThreadFromAllEndpoints(&st.spawnedThreads[j]);
            (void)st.scheduler.removeExitedThread(st.spawnedThreads[j].tid);
            st.spawnedSlotUsed[j] = false;
        }
    }
    return !siblingStillOnCpu;
}

namespace {

/// @brief Return true when slot `i` is managed by live standby or voted replication.
/// @param i Server index in `0..4`.
/// @return True when cold restart must skip slot `i`.
/// @satisfies VICTORIOS-VTY-002-03
bool isPrimaryDrvReplaced(size_t i) noexcept
{
    return isM6SlotRedundancyManaged(i);
}

/// @brief Restart any crashed `M6` server thread eligible under `m6Supervisor`.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param serverMods Array of 5 server boot modules.
/// @param m6Supervisor Active `InitSupervisor` instance.
/// @satisfies VICTORIOS-VTY-002-03
void superviseM6Servers(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* const (&serverMods)[5], victorios::sys::InitSupervisor& m6Supervisor) noexcept
{
    KernelState& st        = kernelState();
    const uint64_t nowTick = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    for (size_t i = 0U; i < 5U; ++i) {
        if (isPrimaryDrvReplaced(i)) {
            continue;
        }
        const uint32_t svcId = static_cast<uint32_t>(i + 1U);
        if ((st.m6Threads[i].state != victorios::sched::ThreadState::Exited) || (st.m6Threads[i].exitCode == 0LL)) {
            continue;
        }
        if (m6Supervisor.stateOf(svcId) == victorios::sys::ServiceState::Running) {
            bool shouldRestart = false;
            uint64_t nextTick  = 0ULL;
            (void)m6Supervisor.recordExit(svcId, st.m6Threads[i].exitCode, nowTick, shouldRestart, nextTick);
        }
        if (!m6Supervisor.canRestartNow(svcId, nowTick)
            || (__atomic_load_n(&st.m6Threads[i].onCpu, __ATOMIC_ACQUIRE) != 0U)) {
            continue;
        }
        const uint64_t oldPml4 = st.m6Threads[i].pml4Physical;
        if (!drainM6ServerSiblings(oldPml4, st.m6Threads[i].exitCode)) {
            continue;
        }
        if (oldPml4 != 0ULL) {
            enqueueDestroyPml4(oldPml4);
        }
        {
            victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            discardFpuOwnerIfMatching(&st.m6Threads[i]);
            (void)st.objectTable.unlinkThreadFromAllEndpoints(&st.m6Threads[i]);
            (void)st.scheduler.removeExitedThread(st.m6Threads[i].tid);
        }
        const UserModuleInitSpec spec { st.nextUserTid++, st.kernelPml4Phys, serverMods[i], &st.m6CNodes[i],
            kernelBss().m6KernelStacks[i].top() };
        if (initUserModuleThread(st.m6Threads[i], userSpace, spec)) {
            configureProtectedServerThread(st.m6Threads[i], static_cast<uint16_t>(1U + i), false);
            (void)m6Supervisor.markStarted(svcId, st.m6Threads[i].tid);
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            (void)st.scheduler.addThread(&st.m6Threads[i]);
        }
    }
}

/// @brief Check whether any `M6` server or client thread is still running or restarting.
/// @param m6Supervisor Active `InitSupervisor` instance.
/// @return True when the `M6` pass must continue running.
/// @satisfies VICTORIOS-VTY-002-03
bool isM6EnsembleActive(const victorios::sys::InitSupervisor& m6Supervisor) noexcept
{
    KernelState& st = kernelState();
    for (size_t i = 0U; i < 6U; ++i) {
        if (isPrimaryDrvReplaced(i)) {
            if (isM6RedundancySlotActive(i))
                return true;
            continue;
        }
        if (st.m6Threads[i].state != victorios::sched::ThreadState::Exited)
            return true;
        if ((i < 5U)
            && (m6Supervisor.stateOf(static_cast<uint32_t>(i + 1U)) == victorios::sys::ServiceState::Restarting)) {
            return true;
        }
    }
    return false;
}

/// @brief Wait for all Application Processors to return to their idle threads after `M6` completion.
/// @param onlineCpus Number of online logical CPUs.
/// @satisfies VICTORIOS-ABI-001-11
void drainApsAfterM6(uint32_t onlineCpus) noexcept
{
    KernelState& st = kernelState();
    __atomic_store_n(&st.apCpuIdle[0], static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.apSchedulingEnabled, 0U, __ATOMIC_RELEASE);
    kickAllAps();
    if (onlineCpus <= 1U) {
        return;
    }
    constexpr uint64_t kMaxApDrainSpins = 5000000ULL;
    for (uint64_t spin = 0ULL; spin < kMaxApDrainSpins; ++spin) {
        bool allIdle = true;
        {
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            for (uint32_t cpu = 1U; (cpu < onlineCpus) && (cpu < victorios::smp::kMaxSmpCpus); ++cpu) {
                if (st.scheduler.currentThreadForCpu(cpu) != &st.apIdleThreads[cpu]) {
                    allIdle = false;
                    break;
                }
            }
        }
        if (allIdle) {
            break;
        }
        asm volatile("pause");
    }
    if (__atomic_load_n(&st.apUserSwitches, __ATOMIC_ACQUIRE) > 0ULL) {
        g_console.writeString("[VICTORIOS] SMP AP user sched: OK\n");
    }
}

/// @brief Reset all dynamic thread, signal, and shared-region pools before launching an `M6` pass.
/// @param pageBackend Active physical page backend.
/// @param posixEpId Newly allocated POSIX server endpoint ID.
/// @satisfies VICTORIOS-ABI-001-11
void resetM6RuntimePools(KernelPageBackend& pageBackend, uint64_t posixEpId) noexcept
{
    KernelState& st    = kernelState();
    st.posixEpIdGlobal = posixEpId;
    for (size_t i = 0U; i < kMaxForkThreads; ++i) {
        st.forkSlotUsed[i] = false;
    }
    for (size_t i = 0U; i < kMaxSpawnedUserThreads; ++i) {
        st.spawnedSlotUsed[i] = false;
    }
    for (size_t i = 0U; i < kMaxSignalTables; ++i) {
        st.signalTableUsed[i] = false;
    }
    for (size_t i = 0U; i < kMaxPendingDestroyPml4s; ++i) {
        st.pendingDestroyPml4s[i] = 0ULL;
    }
    st.sharedRegions.reset(pageBackend);
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        st.clientSlotInUse[0] = true;
        for (size_t s = 1U; s < kMaxClientPoolSlots; ++s) {
            st.clientSlotInUse[s] = false;
        }
    }
}

/// @brief Register AP idle threads and all 7 `M6` threads in the global scheduler.
/// @param onlineCpus Number of online logical CPUs.
/// @return True when the scheduler accepted all threads cleanly.
/// @satisfies VICTORIOS-ABI-001-11
bool populateM6Scheduler(uint32_t onlineCpus) noexcept
{
    KernelState& st = kernelState();
    if (!st.scheduler.initialize(&st.bootstrapThread)) {
        return false;
    }
    st.scheduler.setCpuCount(onlineCpus);
    for (uint32_t cpu = 1U; (cpu < onlineCpus) && (cpu < victorios::smp::kMaxSmpCpus); ++cpu) {
        st.apIdleThreads[cpu]                = victorios::sched::ThreadControlBlock {};
        st.apIdleThreads[cpu].tid            = 0x10000ULL + static_cast<uint64_t>(cpu);
        st.apIdleThreads[cpu].pml4Physical   = st.kernelPml4Phys;
        st.apIdleThreads[cpu].kernelStackTop = kernelBss().apKernelStacks[cpu].top();
        st.apIdleThreads[cpu].isCpuIdle      = true;
        __atomic_store_n(&st.apCpuIdle[cpu], static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
        (void)st.scheduler.setCpuIdleThread(cpu, &st.apIdleThreads[cpu]);
    }
    for (size_t i = 0U; i < 7U; ++i) {
        if (!st.scheduler.addThread(&st.m6Threads[i]))
            return false;
    }
    return registerM6RedundancyInScheduler();
}

/// @brief Drive the BSP supervision and scheduling loop until all M6 threads exit.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param serverMods Array of 5 server boot modules.
/// @param m6Supervisor Active `InitSupervisor` instance.
/// @satisfies VICTORIOS-ABI-001-11
void driveM6BspLoop(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* const (&serverMods)[5], victorios::sys::InitSupervisor& m6Supervisor) noexcept
{
    KernelState& st = kernelState();
    for (;;) {
        reclaimPendingAddressSpaces();
        serviceM6RedundancyAndFaults(userSpace);
        superviseM6Servers(userSpace, serverMods, m6Supervisor);
        if (!isM6EnsembleActive(m6Supervisor)) {
            shutdownM6RedundancyReplicas();
            if (st.m6Threads[6].state != victorios::sched::ThreadState::Exited) {
                victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
                victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
                st.m6Threads[6].state    = victorios::sched::ThreadState::Exited;
                st.m6Threads[6].exitCode = 0LL;
                (void)st.objectTable.unlinkThreadFromAllEndpoints(&st.m6Threads[6]);
            }
            return;
        }
        asm volatile("cli" : : : "memory");
        victorios::sched::ThreadControlBlock* next = nullptr;
        {
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            next = st.scheduler.scheduleNextForCpu(0U);
            const uint8_t idleFlag
                = static_cast<unsigned char>(((next == nullptr) || (next == &st.bootstrapThread)) ? 1U : 0U);
            __atomic_store_n(&st.apCpuIdle[0], idleFlag, __ATOMIC_RELEASE);
        }
        if ((next != nullptr) && (next != &st.bootstrapThread)) {
            st.preemptEnabled = true;
            switchToThread(&st.bootstrapThread, next);
            st.preemptEnabled = false;
        } else {
            asm volatile("sti; hlt; cli" : : : "memory");
        }
    }
}

/// @brief Check whether Milestone 6 slot `i` exited cleanly with status zero.
/// @param i Slot index in `0..6`.
/// @return True when the slot (or its supervising ensemble) exited zero.
/// @satisfies VICTORIOS-ABI-001-11
bool didM6SlotExitZero(size_t i) noexcept
{
    if (isM6SlotRedundancyManaged(i))
        return didM6RedundancySlotExitZero(i);
    const victorios::sched::ThreadControlBlock& t = kernelState().m6Threads[i];
    return (t.state == victorios::sched::ThreadState::Exited) && (t.exitCode == 0LL);
}
/// @brief Verify all 7 M6 threads exited with status zero.
/// @return True when every thread in `m6Threads[0..6]` exited cleanly.
/// @satisfies VICTORIOS-ABI-001-11
bool verifyAllM6ThreadsExitedZero() noexcept
{
    for (size_t i = 0U; i < 7U; ++i) {
        if (!didM6SlotExitZero(i))
            return false;
    }
    return true;
}
} // namespace
/// @brief Populate M6 capability tables and launch server, standby, and client threads.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param cfg Milestone 6 launch configuration.
/// @param res Allocated M6 IPC resources.
/// @param m6Supervisor Active `InitSupervisor` instance.
/// @return True when all capabilities and threads initialised cleanly.
/// @satisfies VICTORIOS-ABI-001-11
bool initM6EnsembleAndCaps(KernelPageBackend& pageBackend,
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, const M6ProgramConfig& cfg,
    const M6IpcResources& res, victorios::sys::InitSupervisor& m6Supervisor) noexcept
{
    const victorios::boot::BootModule* serverMods[5] { cfg.drvMod, cfg.blkMod, cfg.vfsMod, cfg.netMod, cfg.posixMod };
    const victorios::sys::LiveFaultInjectMode mode = kernelState().drvLiveFaultInjectMode;
    const bool blkNeedsRamdisk                     = (mode == victorios::sys::LiveFaultInjectMode::BlkIdleStall)
        || (mode == victorios::sys::LiveFaultInjectMode::BlkInflightStall);
    const DrvStandbyLaunchSpec standbySpec { serverMods[0], res.drvEpId, res.vfsDrvFrameId, cfg.ramdiskFrameId };
    const BlkStandbyLaunchSpec blkSpec { serverMods[1], res.blkEpId, res.vfsBlkFrameId,
        blkNeedsRamdisk ? cfg.ramdiskFrameId : 0ULL };
    const VotedNetLaunchSpec votedSpec { serverMods[3], res.netEpId, res.posixNetFrameId,
        { res.extraNetFrameIds[0], res.extraNetFrameIds[1], res.extraNetFrameIds[2] } };
    const VotedVfsLaunchSpec vfsSpec { serverMods[2], res.vfsEpId, res.drvEpId, res.blkEpId, res.posixVfsFrameId,
        res.vfsDrvFrameId, res.vfsBlkFrameId,
        { res.extraVfsFrameIds[0], res.extraVfsFrameIds[1], res.extraVfsFrameIds[2] } };
    const VotedPosixLaunchSpec posixSpec { serverMods[4], res.posixEpId, res.vfsEpId, res.netEpId, res.initEpId,
        res.posixVfsFrameId, res.posixNetFrameId };
    return populateM6CoreCNodes(res, cfg.ramdiskFrameId) && populateM6DeviceCNodes()
        && populateM6PoolAndWorkerCNodes(res) && initM6ServerThreads(userSpace, serverMods, cfg.initMod, m6Supervisor)
        && initDrvStandbyReplica(userSpace, standbySpec) && initBlkStandbyReplica(userSpace, blkSpec)
        && initVotedNetReplicas(pageBackend, userSpace, votedSpec)
        && initVotedVfsReplicas(pageBackend, userSpace, vfsSpec)
        && initVotedPosixReplicas(pageBackend, userSpace, posixSpec) && initM6ClientThread(pageBackend, userSpace, cfg);
}
/// @brief Launch the Milestone 6 (`M6`) server ensemble and execute the configured program.
/// @satisfies VICTORIOS-ABI-001-11
bool runM6Program(KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const M6ProgramConfig& cfg) noexcept
{
    M6IpcResources res {};
    if ((cfg.blkMod == nullptr) || (cfg.initMod == nullptr) || !allocateM6IpcResources(pageBackend, res))
        return false;
    resetM6RuntimePools(pageBackend, res.posixEpId);
    const victorios::boot::BootModule* serverMods[5] { cfg.drvMod, cfg.blkMod, cfg.vfsMod, cfg.netMod, cfg.posixMod };
    victorios::sys::InitSupervisor m6Supervisor {};
    const bool ready          = initM6EnsembleAndCaps(pageBackend, userSpace, cfg, res, m6Supervisor);
    KernelState& st           = kernelState();
    const uint32_t onlineCpus = __atomic_load_n(&st.onlineCpuCount, __ATOMIC_ACQUIRE);
    if (!ready || !populateM6Scheduler(onlineCpus))
        return false;
    victorios::sched::ThreadControlBlock* first = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        first = st.scheduler.scheduleNextForCpu(0U);
    }
    if ((first == nullptr) || (first == &st.bootstrapThread))
        return false;
    __atomic_store_n(&st.apUserSwitches, 0ULL, __ATOMIC_RELEASE);
    __atomic_store_n(&st.apSchedulingEnabled, 1U, __ATOMIC_RELEASE);
    kickAllAps();
    st.preemptEnabled = true;
    switchToThread(&st.bootstrapThread, first);
    st.preemptEnabled = false;
    driveM6BspLoop(userSpace, serverMods, m6Supervisor);
    drainApsAfterM6(onlineCpus);
    const bool allZero = verifyAllM6ThreadsExitedZero();
    reclaimM6RedundancyAfterDrain();
    reclaimPendingAddressSpaces();
    return allZero;
}
} // namespace victorios::kernel
