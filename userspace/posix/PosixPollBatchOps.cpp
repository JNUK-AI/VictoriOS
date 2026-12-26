#include "PosixInternal.hpp"
#include "victorios/sys/PollBatchOps.hpp"

/// @brief Allocate and register the shared read-only futex poll wake-epoch page.
/// @satisfies VICTORIOS-CORE-001-03
void initPollWakeEpoch() noexcept
{
    PosixServerState& st = posixState();
    const int64_t base   = victorios::user::sysVmMap(0ULL, 4096ULL, 3ULL);
    if (base <= 0LL)
        return;
    const uint64_t addr = static_cast<uint64_t>(base);
    if (victorios::user::sysVmCreateSharedCap(addr, 1ULL, kPollEpochCapSlot) != 0LL)
        return;
    st.pollWakeWord = __builtin_bit_cast(uint32_t*, static_cast<uintptr_t>(addr));
    __atomic_store_n(st.pollWakeWord, 1U, __ATOMIC_SEQ_CST);
    __atomic_store_n(&st.pollWaitersArmed, 0U, __ATOMIC_SEQ_CST);
}

/// @brief Increment the wake-epoch counter and wake armed sleeping `poll()` waiters.
/// @satisfies VICTORIOS-CORE-001-03
void notifyPollWaiters() noexcept
{
    PosixServerState& st = posixState();
    if (st.pollWakeWord == nullptr)
        return;
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - atomic side effect return value unused
    (void)__atomic_fetch_add(st.pollWakeWord, 1U, __ATOMIC_SEQ_CST);
    if (__atomic_exchange_n(&st.pollWaitersArmed, 0U, __ATOMIC_SEQ_CST) != 0U)
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
        (void)victorios::user::sysFutexWake(st.pollWakeWord, 128ULL);
}

/// @brief Handle `PosixOp::PollEpochMap` by returning a read-only copy of `kPollEpochCapSlot`.
/// @satisfies VICTORIOS-CORE-001-03
void handlePollEpochMap(RequestContext& ctx) noexcept
{
    PosixServerState& st = posixState();
    if (st.pollWakeWord == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoDev);
        return;
    }
    const uint32_t rights = victorios::ipc::kRightRead | victorios::ipc::kRightGrant;
    if (victorios::user::sysCapMint(kPollEpochCapSlot, st.activeScratchCap, rights, 1ULL) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoMem);
        return;
    }
    ctx.rep.regs[0]         = 0ULL;
    ctx.rep.regs[1]         = 1ULL;
    ctx.rep.regs[2]         = 4096ULL;
    ctx.rep.transferCapSlot = st.activeScratchCap;
    ctx.rep.recvCapSlot     = kClientSharedMapRecvSlot;
}

/// @brief Evaluate one batched `PollBatchWireItem` entry and return `1` when ready.
/// @param ctx Active request context.
/// @param item In/out wire poll descriptor item.
/// @param outExternal Set true when any entry needs periodic hardware polling.
/// @return `1` when `item.revents` is non-zero, otherwise `0`.
/// @satisfies VICTORIOS-CORE-001-03
static uint64_t evalOneBatchItem(
    RequestContext& ctx, victorios::sys::PollBatchWireItem& item, bool& outExternal) noexcept
{
    item.revents = 0;
    if (item.fd < 0)
        return 0ULL;
    const victorios::sys::FdEntry* entry = ctx.proc->fds.getConst(item.fd);
    if (entry == nullptr) {
        item.revents = victorios::sys::kPollBitNval;
        return 1ULL;
    }
    bool itemExternal   = false;
    int64_t rc          = 0LL;
    const uint64_t kind = evaluateFdPollKind(ctx, *entry, itemExternal, rc);
    if (itemExternal)
        outExternal = true;
    item.revents
        = (rc < 0LL) ? victorios::sys::kPollBitNval : victorios::sys::translateWirePollEvents(item.events, kind);
    return item.revents != 0 ? 1ULL : 0ULL;
}

/// @brief Handle `PosixOp::PollBatch` for up to `kMaxPollBatchItems` descriptors in one IPC call.
/// @satisfies VICTORIOS-CORE-001-03
void handlePollBatch(RequestContext& ctx) noexcept
{
    if ((ctx.proc == nullptr) || (ctx.clientBuf == nullptr)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrFault);
        return;
    }
    const size_t count = static_cast<size_t>(ctx.req.regs[1]);
    if (!victorios::sys::isValidPollBatchCount(count)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    PosixServerState& st = posixState();
    const bool willSleep = ctx.req.regs[2] != 0ULL;
    if (willSleep && (st.pollWakeWord != nullptr))
        __atomic_store_n(&st.pollWaitersArmed, 1U, __ATOMIC_SEQ_CST);
    const uint32_t epoch = (st.pollWakeWord != nullptr) ? __atomic_load_n(st.pollWakeWord, __ATOMIC_SEQ_CST) : 0U;

    victorios::sys::PollBatchWireItem items[victorios::sys::kMaxPollBatchItems] {};
    if (count > 0U) {
        copySpan(__builtin_bit_cast(uint8_t*, &items[0]), ctx.clientBuf->data,
            count * sizeof(victorios::sys::PollBatchWireItem));
    }
    uint64_t readyCount = 0ULL;
    bool hasExternal    = false;
    for (size_t i = 0U; i < count; ++i)
        readyCount += evalOneBatchItem(ctx, items[i], hasExternal);
    if (count > 0U) {
        copySpan(ctx.clientBuf->data, __builtin_bit_cast(const uint8_t*, &items[0]),
            count * sizeof(victorios::sys::PollBatchWireItem));
    }
    ctx.rep.regs[0] = readyCount;
    ctx.rep.regs[1] = hasExternal ? 1ULL : 0ULL;
    ctx.rep.regs[2] = static_cast<uint64_t>(epoch);
}
