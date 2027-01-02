#include "KernelSvcLaunch.hpp"
#include "victorios/ipc/SvcProtocol.hpp"

namespace victorios::kernel {

namespace {

/// @brief Isolated BSS storage for the Ring-3 userspace service manager (`svc.elf`) in `M6` passes.
/// @satisfies VICTORIOS-SVC-003-09
struct SvcM6Storage {
    /// @brief Preloaded `svc.elf` boot module pointer.
    const victorios::boot::BootModule* mod { nullptr };
    /// @brief Guarded 32 kB Ring-0 kernel stack for `svc.elf`.
    GuardedStack<32768> kernelStack {};
    /// @brief Root capability table owned by `svc.elf`.
    victorios::ipc::CNode cnode {};
    /// @brief Protected server thread control block for `svc.elf`.
    victorios::sched::ThreadControlBlock thread {};
    /// @brief ObjectTable endpoint identifier owned by `svc.elf`.
    uint64_t svcEpId { 0ULL };
    /// @brief ObjectTable frame identifier for the 8 kB `posix <-> svc` shared buffer.
    uint64_t sharedBufFrameId { 0ULL };
    /// @brief True while `svc.elf` is active in the current `M6` pass.
    bool active { false };
};

/// @brief Return singleton BSS storage for the `M6` `svc.elf` server.
/// @return Mutable reference to `SvcM6Storage`.
/// @satisfies VICTORIOS-SVC-003-09
SvcM6Storage& svcStorage() noexcept
{
    static SvcM6Storage storage {};
    return storage;
}

/// @brief Build a capability entry for `svc.elf` or `posix.elf` `CNode` slots.
/// @param kind Capability object category.
/// @param rights Permission bitmask.
/// @param id Kernel object identifier.
/// @param badge Immutable kernel-stamped endpoint badge.
/// @return Constructed `Capability`.
/// @satisfies VICTORIOS-SVC-003-09
victorios::ipc::Capability makeSvcCap(
    victorios::ipc::CapabilityKind kind, uint32_t rights, uint64_t id, uint64_t badge) noexcept
{
    return victorios::ipc::Capability {
        .kind     = kind,
        .rights   = victorios::ipc::CapabilityRights { rights },
        .objectId = id,
        .badge    = badge,
    };
}

/// @brief Populate `svc.elf` and `posix.elf` capability slots for the service manager channel.
/// @param svc Active `svc.elf` storage record.
/// @param posixEpId Active `posix.elf` endpoint object identifier.
/// @param vfsEpId Active `vfs.elf` endpoint object identifier.
/// @param initEpId Active `init.elf` endpoint object identifier.
/// @return True when all capability slots inserted cleanly.
/// @satisfies VICTORIOS-SVC-003-09
bool populateSvcCNodes(SvcM6Storage& svc, uint64_t posixEpId, uint64_t vfsEpId, uint64_t initEpId) noexcept
{
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr uint32_t kAll                       = victorios::ipc::kRightAll;
    constexpr uint32_t kWr                        = victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kEp  = victorios::ipc::CapabilityKind::Endpoint;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;

    svc.cnode = victorios::ipc::CNode {};
    if (!svc.cnode.insert(1U, makeSvcCap(kEp, kAll, svc.svcEpId, 0ULL))
        || !svc.cnode.insert(2U, makeSvcCap(kEp, kWr, posixEpId, victorios::ipc::kSvcCallerBadge))
        || !svc.cnode.insert(3U, makeSvcCap(kMem, kRw, svc.sharedBufFrameId, 0ULL))
        || !svc.cnode.insert(4U, makeSvcCap(kEp, kWr, vfsEpId, 0x06ULL))
        || !svc.cnode.insert(5U, makeSvcCap(kEp, kWr, initEpId, victorios::ipc::kSvcCallerBadge))) {
        return false;
    }
    KernelState& st = kernelState();
    return st.m6CNodes[4].insert(8U, makeSvcCap(kEp, kWr, svc.svcEpId, victorios::ipc::kSvcControlBadge))
        && st.m6CNodes[4].insert(9U, makeSvcCap(kMem, kRw, svc.sharedBufFrameId, 0ULL));
}

} // namespace

/// @brief Record the preloaded `svc.elf` boot module for Milestone 6 (`M6`) passes.
/// @satisfies VICTORIOS-SVC-003-09
void setM6SvcModule(const victorios::boot::BootModule* mod) noexcept
{
    svcStorage().mod = mod;
}

/// @brief Allocate badged `svc.elf` capabilities and initialise its protected Ring-3 thread.
/// @satisfies VICTORIOS-SVC-003-09
bool initM6SvcServer(const KernelPageBackend& pageBackend,
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, uint64_t posixEpId, uint64_t vfsEpId,
    uint64_t initEpId) noexcept
{
    SvcM6Storage& svc    = svcStorage();
    svc.active           = false;
    svc.svcEpId          = 0ULL;
    svc.sharedBufFrameId = 0ULL;
    if (svc.mod == nullptr) {
        return true;
    }
    KernelState& st                  = kernelState();
    victorios::ipc::ObjectTable& tbl = st.objectTable;
    const uint64_t bufPhys           = pageBackend.allocateZeroedIpcBuffer();
    if ((bufPhys == 0ULL) || (tbl.createEndpoint(svc.svcEpId) == nullptr)
        || !tbl.registerFrame(bufPhys, sizeof(victorios::ipc::SharedIpcBuffer), svc.sharedBufFrameId)) {
        return false;
    }
    if (!populateSvcCNodes(svc, posixEpId, vfsEpId, initEpId)) {
        return false;
    }
    const UserModuleInitSpec spec { st.nextUserTid++, st.kernelPml4Phys, svc.mod, &svc.cnode, svc.kernelStack.top() };
    if (!initUserModuleThread(svc.thread, userSpace, spec)) {
        return false;
    }
    configureProtectedServerThread(svc.thread, 147U, true);
    edacRegisterUserPages(svc.thread.pml4Physical, victorios::mm::EdacDomain::Servers, "");
    svc.active = true;
    return true;
}

/// @brief Register the active `svc.elf` protected server thread with the global scheduler.
/// @satisfies VICTORIOS-SVC-003-09
bool registerM6SvcInScheduler() noexcept
{
    SvcM6Storage& svc = svcStorage();
    return !svc.active || kernelState().scheduler.addThread(&svc.thread);
}

/// @brief Unlink and retire the `svc.elf` server thread when an `M6` pass completes.
/// @satisfies VICTORIOS-SVC-003-09
void shutdownM6SvcServer() noexcept
{
    SvcM6Storage& svc = svcStorage();
    if (!svc.active) {
        return;
    }
    KernelState& st = kernelState();
    {
        victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        if (svc.thread.state != victorios::sched::ThreadState::Exited) {
            svc.thread.state    = victorios::sched::ThreadState::Exited;
            svc.thread.exitCode = 0LL;
        }
        discardFpuOwnerIfMatching(&svc.thread);
        (void)st.objectTable.unlinkThreadFromAllEndpoints(&svc.thread);
        (void)st.scheduler.removeExitedThread(svc.thread.tid);
    }
    if (svc.thread.pml4Physical != 0ULL) {
        enqueueDestroyPml4(svc.thread.pml4Physical);
        svc.thread.pml4Physical = 0ULL;
    }
    svc.active = false;
}

} // namespace victorios::kernel
