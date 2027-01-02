#include "IronDukeBlkTransport.hpp"
#include "IronDukeDispatch.hpp"
#include "SyscallStubs.hpp"
#include "ironduke/boot/RootfsHandoffWire.hpp"
#include "victorios/abi/Vdso.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/mm/Layout.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Process-wide static `.bss` state owned by `ironduke.elf`.
/// @satisfies VICTORIOS-IRONDUKE-003-03
struct IronDukeMainState {
    /// @brief Maximum pinned `SMP` worker threads inside `ironduke.elf`.
    static constexpr uint32_t kIronDukeMaxWorkers = 4U;
    /// @brief Stack byte size allocated per secondary `ironduke.elf` worker thread.
    static constexpr uint64_t kIronDukeWorkerStackBytes = 65536ULL;
    /// @brief Shared `vfs.elf` buffer pointer mapped once during startup.
    victorios::ipc::SharedIpcBuffer* vfsBuf { nullptr };
    /// @brief Persistent block transport handle owned by `ironduke.elf`.
    IronDukeBlkTransport blkTransport {};
    /// @brief Static `.bss` boot handoff wire buffer avoiding `4096 B` stack allocation.
    ironduke::boot::BootModuleWire bootWire {};
    /// @brief Static `.bss` decoded boot handoff descriptor.
    ironduke::boot::RootfsHandoffDescriptor bootDesc {};
};

/// @brief Return the process-wide `IronDukeMainState` singleton.
/// @return Mutable reference to static `.bss` state.
/// @satisfies VICTORIOS-IRONDUKE-003-03
static IronDukeMainState& ironDukeMainState() noexcept
{
    static IronDukeMainState state {};
    return state;
}

/// @brief Run the fused `sysIpcReplyRecvFast` loop for one `ironduke.elf` worker.
/// @param workerIdx Zero-based `SMP` worker slot index (`0..3`).
/// @satisfies VICTORIOS-IRONDUKE-003-03
[[noreturn]] static void ironDukeWorkerLoop(size_t workerIdx) noexcept
{
    bool hasPendingReply = false;
    victorios::ipc::IpcMessage pendingRep {};
    for (;;) {
        victorios::ipc::IpcMessage req {};
        const int64_t rc = hasPendingReply ? victorios::user::sysIpcReplyRecvFast(1U, &pendingRep, &req)
                                           : victorios::user::sysIpcReceive(1U, &req);
        if (rc != 0LL) {
            victorios::user::sysExit(3LL);
        }
        victorios::ipc::IpcMessage rep {};
        const bool shouldExit = handleIronDukeIpcMessage(workerIdx, *ironDukeMainState().vfsBuf, req, rep);
        if (shouldExit) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort shutdown reply
            (void)victorios::user::sysIpcReply(&rep);
            victorios::user::sysExit(0LL);
        }
        pendingRep      = rep;
        hasPendingReply = true;
    }
}

/// @brief Entry trampoline for `ironduke.elf` worker thread `1`.
/// @satisfies VICTORIOS-IRONDUKE-003-03
[[noreturn]] static void ironDukeWorkerEntry1() noexcept
{
    ironDukeWorkerLoop(1U);
}

/// @brief Entry trampoline for `ironduke.elf` worker thread `2`.
/// @satisfies VICTORIOS-IRONDUKE-003-03
[[noreturn]] static void ironDukeWorkerEntry2() noexcept
{
    ironDukeWorkerLoop(2U);
}

/// @brief Entry trampoline for `ironduke.elf` worker thread `3`.
/// @satisfies VICTORIOS-IRONDUKE-003-03
[[noreturn]] static void ironDukeWorkerEntry3() noexcept
{
    ironDukeWorkerLoop(3U);
}

/// @brief Spawn up to `kIronDukeMaxWorkers - 1` pinned `SMP` workers when multiple CPUs exist.
/// @satisfies VICTORIOS-IRONDUKE-003-03
static void spawnIronDukeWorkers() noexcept
{
    uint32_t onlineCpus = 1U;
    victorios::abi::VdsoSnapshot vdsoSnap {};
    const volatile victorios::abi::VdsoClockData* const vdso
        = __builtin_bit_cast(const volatile victorios::abi::VdsoClockData*, victorios::mm::kUserVdsoPageAddr);
    if (victorios::abi::readVdsoSnapshot(vdso, vdsoSnap) && (vdsoSnap.onlineCpus > 1U)) {
        onlineCpus = vdsoSnap.onlineCpus;
    }
    const uint32_t count
        = (onlineCpus > IronDukeMainState::kIronDukeMaxWorkers) ? IronDukeMainState::kIronDukeMaxWorkers : onlineCpus;
    const uint64_t entries[IronDukeMainState::kIronDukeMaxWorkers - 1U] {
        __builtin_bit_cast(uint64_t, &ironDukeWorkerEntry1),
        __builtin_bit_cast(uint64_t, &ironDukeWorkerEntry2),
        __builtin_bit_cast(uint64_t, &ironDukeWorkerEntry3),
    };
    for (uint32_t w = 1U; w < count; ++w) {
        const int64_t stackBase = victorios::user::sysVmMap(0ULL, IronDukeMainState::kIronDukeWorkerStackBytes, 3ULL);
        if (stackBase > 0LL) {
            const uint64_t stackTop
                = static_cast<uint64_t>(stackBase) + IronDukeMainState::kIronDukeWorkerStackBytes - 8ULL;
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - optional SMP worker spawn
            (void)victorios::user::sysProcSpawnPinned(entries[w - 1U], stackTop, 0ULL, w);
        }
    }
}

/// @brief Map and decode the optional `4096 B` `ironduke.boot` handoff module on slot `5U`.
/// @return Pointer to decoded descriptor when present and valid, else `nullptr`.
/// @satisfies VICTORIOS-IRONDUKE-003-03
static const ironduke::boot::RootfsHandoffDescriptor* loadOptionalBootHandoff() noexcept
{
    if ((victorios::user::sysQueryFrameSize(5U) < static_cast<int64_t>(ironduke::boot::kBootModuleBytes))
        || (victorios::user::sysMapFrame(5U, victorios::ipc::kIronDukeBootInfoAddr, false) != 0LL)) {
        return nullptr;
    }
    const void* const mapped
        = __builtin_bit_cast(const void*, static_cast<uintptr_t>(victorios::ipc::kIronDukeBootInfoAddr));
    IronDukeMainState& st = ironDukeMainState();
    __builtin_memcpy(st.bootWire.bytes, mapped, ironduke::boot::kBootModuleBytes);
    if (ironduke::boot::decodeHandoff(st.bootWire, st.bootDesc) != ironduke::boot::HandoffStatus::Ok) {
        return nullptr;
    }
    return &st.bootDesc;
}

/// @brief Ring-3 entry point for the Iron Duke copy-on-write filesystem server (`ironduke.elf`).
/// @satisfies VICTORIOS-IRONDUKE-003-03
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void ironDukeServerEntry()
{
    victorios::user::initServerStackGuard();

    if ((victorios::user::sysMapFrame(2U, victorios::ipc::kVfsIronDukeBufAddr, true) != 0LL)
        || (victorios::user::sysMapFrame(4U, victorios::ipc::kIronDukeBlkBufAddr, true) != 0LL)) {
        victorios::user::sysExit(1LL);
    }
    IronDukeMainState& st = ironDukeMainState();
    st.vfsBuf             = __builtin_bit_cast(
        victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kVfsIronDukeBufAddr));
    victorios::ipc::SharedIpcBuffer* const blkBuf = __builtin_bit_cast(
        victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kIronDukeBlkBufAddr));

    const ironduke::boot::RootfsHandoffDescriptor* const bootDesc = loadOptionalBootHandoff();
    ironduke::ipc::BlkIpcAdapter probeAdapter {};
    constexpr uint64_t kPortOrder[4] { 3ULL, 4ULL, 0ULL, 1ULL };
    bool volumeMounted = false;
    for (size_t i = 0U; (i < 4U) && !volumeMounted; ++i) {
        if (initIronDukeBlkTransport(st.blkTransport, blkBuf, kPortOrder[i], probeAdapter)
            && initIronDukeRuntime(st.blkTransport, bootDesc)) {
            volumeMounted = true;
        }
    }
    if (volumeMounted) {
        static const char kMountMsg[] = "[VICTORIOS] IronDuke volume mounted: OK\n";
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort mount banner
        (void)victorios::user::sysWriteDebug(kMountMsg, sizeof(kMountMsg) - 1U);
    }

    static const char kReadyMsg[] = "[VICTORIOS] IronDuke server: OK\n";
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort boot status banner
    (void)victorios::user::sysWriteDebug(kReadyMsg, sizeof(kReadyMsg) - 1U);

    spawnIronDukeWorkers();
    ironDukeWorkerLoop(0U);
}
