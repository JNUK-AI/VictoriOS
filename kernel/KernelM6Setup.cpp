#include "KernelDeclarations.hpp"
#include "KernelSvcLaunch.hpp"
#include "victorios/elf/UserElfLoader.hpp"

/// @brief Milestone 6 (`M6`) IPC resource allocation, capability tables, and ensemble initialisation.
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
    /// @brief Optional Iron Duke server endpoint ID.
    uint64_t ironDukeEpId { 0ULL };
    /// @brief Optional VFS-to-Iron-Duke shared buffer frame ID.
    uint64_t vfsIronDukeFrameId { 0ULL };
    /// @brief Optional Iron-Duke-to-block shared buffer frame ID.
    uint64_t ironDukeBlkFrameId { 0ULL };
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

/// @brief Reset all dynamic thread, signal, and shared-region pools before launching an `M6` pass.
/// @param pageBackend Active physical page backend.
/// @param posixEpId Newly allocated POSIX server endpoint ID.
/// @satisfies VICTORIOS-VTY-002-03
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

/// @brief Allocate optional endpoint and shared frames for `ironduke.elf`.
/// @param pageBackend Active physical page backend.
/// @param out Output resource structure receiving Iron Duke IDs.
/// @return True when allocated cleanly.
/// @satisfies VICTORIOS-IRONDUKE-002-03
bool allocateIronDukeIpcResources(const KernelPageBackend& pageBackend, M6IpcResources& out) noexcept
{
    if (kernelState().objectTable.createEndpoint(out.ironDukeEpId) == nullptr) {
        return false;
    }
    return allocateRegisteredIpcBuf(pageBackend, out.vfsIronDukeFrameId)
        && allocateRegisteredIpcBuf(pageBackend, out.ironDukeBlkFrameId);
}

/// @brief Populate capability tables for optional `ironduke.elf`, `blk.elf`, and `vfs.elf`.
/// @param res Allocated M6 and Iron Duke resource identifiers.
/// @param bootFrameId Optional read-only `ironduke.boot` frame ID (`0` when absent).
/// @return True when all capabilities inserted cleanly.
/// @satisfies VICTORIOS-IRONDUKE-002-03
bool populateIronDukeCNodes(const M6IpcResources& res, uint64_t bootFrameId) noexcept
{
    KernelState& st                               = kernelState();
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr uint32_t kAll                       = victorios::ipc::kRightAll;
    constexpr uint32_t kRd                        = victorios::ipc::kRightRead;
    constexpr uint32_t kWr                        = victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kEp  = victorios::ipc::CapabilityKind::Endpoint;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;

    st.ironDukeCNode = victorios::ipc::CNode {};
    const bool idOk  = st.ironDukeCNode.insert(1U, makeM6Cap(kEp, kAll, res.ironDukeEpId, 0ULL))
        && st.ironDukeCNode.insert(2U, makeM6Cap(kMem, kRw, res.vfsIronDukeFrameId, 0ULL))
        && st.ironDukeCNode.insert(3U, makeM6Cap(kEp, kWr, res.blkEpId, victorios::ipc::kBlkClientIronDukeBadge))
        && st.ironDukeCNode.insert(4U, makeM6Cap(kMem, kRw, res.ironDukeBlkFrameId, 0ULL))
        && ((bootFrameId == 0ULL) || st.ironDukeCNode.insert(5U, makeM6Cap(kMem, kRd, bootFrameId, 0ULL)));
    const bool peersOk = st.m6CNodes[1].insert(6U, makeM6Cap(kMem, kRw, res.ironDukeBlkFrameId, 0ULL))
        && st.m6CNodes[2].insert(10U, makeM6Cap(kEp, kWr, res.ironDukeEpId, victorios::ipc::kVfsIronDukeBadge))
        && st.m6CNodes[2].insert(11U, makeM6Cap(kMem, kRw, res.vfsIronDukeFrameId, 0ULL))
        && ((bootFrameId == 0ULL) || st.m6CNodes[2].insert(12U, makeM6Cap(kMem, kRd, bootFrameId, 0ULL)));
    return idOk && peersOk;
}

/// @brief Initialise the optional `ironduke.elf` thread when its boot module is present.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param cfg Launch configuration holding optional Iron Duke module metadata.
/// @param res Allocated M6 and Iron Duke resource identifiers.
/// @param m6Supervisor Supervisor instance tracking service `6U`.
/// @return True when skipped cleanly or initialised successfully.
/// @satisfies VICTORIOS-IRONDUKE-002-03
bool initOptionalIronDukeThread(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const M6ProgramConfig& cfg, const M6IpcResources& res, victorios::sys::InitSupervisor& m6Supervisor) noexcept
{
    KernelState& st   = kernelState();
    st.ironDukeActive = false;
    if (cfg.ironDukeMod == nullptr) {
        return true;
    }
    if (!populateIronDukeCNodes(res, cfg.ironDukeBootFrameId)) {
        return false;
    }
    const UserModuleInitSpec spec { st.nextUserTid++, st.kernelPml4Phys, cfg.ironDukeMod, &st.ironDukeCNode,
        kernelBss().ironDukeKernelStack.top() };
    if (!initUserModuleThread(st.ironDukeThread, userSpace, spec)) {
        return false;
    }
    configureProtectedServerThread(st.ironDukeThread, 8U, false);
    edacRegisterUserPages(st.ironDukeThread.pml4Physical, victorios::mm::EdacDomain::Servers, "");
    (void)m6Supervisor.registerService(6U, 6U, 3U);
    (void)m6Supervisor.markStarted(6U, st.ironDukeThread.tid);
    st.ironDukeActive = true;
    return true;
}

/// @brief Initialise standby and voted replicas for an `M6` pass.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param cfg Boot module, ramdisk, and initial command-line configuration.
/// @param res Allocated M6 IPC resources.
/// @return True when all replicas initialised cleanly.
/// @satisfies VICTORIOS-VTY-002-03
bool initM6RedundancyReplicas(KernelPageBackend& pageBackend,
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, const M6ProgramConfig& cfg,
    const M6IpcResources& res) noexcept
{
    const victorios::sys::LiveFaultInjectMode mode = kernelState().drvLiveFaultInjectMode;
    const bool blkNeedsRamdisk                     = (mode == victorios::sys::LiveFaultInjectMode::BlkIdleStall)
        || (mode == victorios::sys::LiveFaultInjectMode::BlkInflightStall);
    const DrvStandbyLaunchSpec standbySpec { cfg.drvMod, res.drvEpId, res.vfsDrvFrameId, cfg.ramdiskFrameId };
    const BlkStandbyLaunchSpec blkSpec { cfg.blkMod, res.blkEpId, res.vfsBlkFrameId,
        blkNeedsRamdisk ? cfg.ramdiskFrameId : 0ULL };
    const VotedNetLaunchSpec votedSpec { cfg.netMod, res.netEpId, res.posixNetFrameId,
        { res.extraNetFrameIds[0], res.extraNetFrameIds[1], res.extraNetFrameIds[2] } };
    const VotedVfsLaunchSpec vfsSpec { cfg.vfsMod, res.vfsEpId, res.drvEpId, res.blkEpId, res.posixVfsFrameId,
        res.vfsDrvFrameId, res.vfsBlkFrameId,
        { res.extraVfsFrameIds[0], res.extraVfsFrameIds[1], res.extraVfsFrameIds[2] } };
    const VotedPosixLaunchSpec posixSpec { cfg.posixMod, res.posixEpId, res.vfsEpId, res.netEpId, res.initEpId,
        res.posixVfsFrameId, res.posixNetFrameId };
    return initDrvStandbyReplica(userSpace, standbySpec) && initBlkStandbyReplica(userSpace, blkSpec)
        && initVotedNetReplicas(pageBackend, userSpace, votedSpec)
        && initVotedVfsReplicas(pageBackend, userSpace, vfsSpec)
        && initVotedPosixReplicas(pageBackend, userSpace, posixSpec);
}

/// @brief Populate capabilities and initialise server, standby, voted, and client threads.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param cfg Boot module, ramdisk, and initial command-line configuration.
/// @param res Allocated M6 IPC resources.
/// @param m6Supervisor Active `InitSupervisor` instance to populate.
/// @return True when all capabilities and threads initialised cleanly.
/// @satisfies VICTORIOS-VTY-002-03
bool initM6EnsembleAndCaps(KernelPageBackend& pageBackend,
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, const M6ProgramConfig& cfg,
    const M6IpcResources& res, victorios::sys::InitSupervisor& m6Supervisor) noexcept
{
    const victorios::boot::BootModule* serverMods[5] { cfg.drvMod, cfg.blkMod, cfg.vfsMod, cfg.netMod, cfg.posixMod };
    return populateM6CoreCNodes(res, cfg.ramdiskFrameId) && populateM6DeviceCNodes()
        && populateM6PoolAndWorkerCNodes(res) && initM6ServerThreads(userSpace, serverMods, cfg.initMod, m6Supervisor)
        && initM6RedundancyReplicas(pageBackend, userSpace, cfg, res)
        && initOptionalIronDukeThread(userSpace, cfg, res, m6Supervisor)
        && initM6ClientThread(pageBackend, userSpace, cfg);
}

} // namespace

/// @brief Allocate `M6` IPC resources, reset pools, populate capabilities, and initialise ensemble threads.
/// @satisfies VICTORIOS-VTY-002-03
bool prepareM6Ensemble(KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const M6ProgramConfig& cfg, victorios::sys::InitSupervisor& m6Supervisor) noexcept
{
    M6IpcResources res {};
    if ((cfg.blkMod == nullptr) || (cfg.initMod == nullptr) || !allocateM6IpcResources(pageBackend, res)) {
        return false;
    }
    if ((cfg.ironDukeMod != nullptr) && !allocateIronDukeIpcResources(pageBackend, res)) {
        return false;
    }
    resetM6RuntimePools(pageBackend, res.posixEpId);
    return initM6EnsembleAndCaps(pageBackend, userSpace, cfg, res, m6Supervisor)
        && initM6SvcServer(pageBackend, userSpace, res.posixEpId, res.vfsEpId, res.initEpId);
}

} // namespace victorios::kernel
