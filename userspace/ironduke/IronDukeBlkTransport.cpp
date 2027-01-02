#include "IronDukeBlkTransport.hpp"
#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"

/// @brief CNode capability slot holding the `blk.elf` send endpoint inside `ironduke.elf`.
/// @satisfies VICTORIOS-IRONDUKE-003-02
inline constexpr uint32_t kIronDukeBlkEndpointSlot = 3U;

/// @brief Maximum failover retry attempts when `blk.elf` reports `kErrPipe`.
/// @satisfies VICTORIOS-IRONDUKE-003-02
inline constexpr uint8_t kIronDukeBlkMaxRetries = 3U;

/// @brief Maximum sector count permitted per `blk.elf` `IPC` transfer (`7680 B`).
/// @satisfies VICTORIOS-IRONDUKE-003-02
inline constexpr uint32_t kIronDukeBlkMaxChunkSectors = 15U;

/// @brief Forward an `IPC` request to `blk.elf` with bounded `kErrPipe` failover retry.
/// @param req Outgoing block server request message.
/// @param rep Reply message populated on completion.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-IRONDUKE-003-02
static int64_t callIronDukeBlkRetry(const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    int64_t rc = victorios::abi::kErrPipe;
    for (uint8_t attempt = 0U; attempt < kIronDukeBlkMaxRetries; ++attempt) {
        rep = victorios::ipc::IpcMessage {};
        rc  = victorios::user::sysIpcCallFast(kIronDukeBlkEndpointSlot, &req, &rep);
        if (rc != victorios::abi::kErrPipe) {
            return rc;
        }
    }
    return rc;
}

/// @brief Read `count` `512 B` sectors from `blk.elf` into `dst` via `kIronDukeBlkBufAddr`.
/// @param ctx Opaque `IronDukeBlkTransport*` context pointer.
/// @param lba Starting logical sector index.
/// @param count Number of `512 B` sectors to read.
/// @param dst Destination byte buffer.
/// @param len Capacity of `dst` in bytes.
/// @return Number of sectors read, or `0` on failure.
/// @satisfies VICTORIOS-IRONDUKE-003-02
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - matches BlkIpcAdapter non-const callback signature
static uint32_t ironDukeReadSectors(void* ctx, uint64_t lba, uint32_t count, uint8_t* dst, size_t len) noexcept
{
    IronDukeBlkTransport* const tr = static_cast<IronDukeBlkTransport*>(ctx);
    if ((tr == nullptr) || !tr->connected || (tr->ipcBuf == nullptr) || (dst == nullptr)) {
        return 0U;
    }
    const size_t need = static_cast<size_t>(count) * 512U;
    if ((count == 0U) || (count > kIronDukeBlkMaxChunkSectors) || (len < need)) {
        return 0U;
    }
    victorios::ipc::IpcMessage req {};
    victorios::ipc::IpcMessage rep {};
    req.label   = static_cast<uint64_t>(victorios::ipc::BlkOp::ReadSectors);
    req.regs[0] = lba;
    req.regs[1] = static_cast<uint64_t>(count);
    req.regs[2] = tr->portSelector;
    if ((callIronDukeBlkRetry(req, rep) != 0LL) || (static_cast<int64_t>(rep.regs[0]) != static_cast<int64_t>(count))) {
        return 0U;
    }
    __builtin_memcpy(dst, tr->ipcBuf->data, need);
    return count;
}

/// @brief Write `count` `512 B` sectors from `src` to `blk.elf` via `kIronDukeBlkBufAddr`.
/// @param ctx Opaque `IronDukeBlkTransport*` context pointer.
/// @param lba Starting logical sector index.
/// @param count Number of `512 B` sectors to write.
/// @param src Source byte buffer.
/// @param len Byte length of `src`.
/// @return Number of sectors written, or `0` on failure.
/// @satisfies VICTORIOS-IRONDUKE-003-02
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - matches BlkIpcAdapter non-const callback signature
static uint32_t ironDukeWriteSectors(void* ctx, uint64_t lba, uint32_t count, const uint8_t* src, size_t len) noexcept
{
    IronDukeBlkTransport* const tr = static_cast<IronDukeBlkTransport*>(ctx);
    if ((tr == nullptr) || !tr->connected || (tr->ipcBuf == nullptr) || (src == nullptr)) {
        return 0U;
    }
    const size_t need = static_cast<size_t>(count) * 512U;
    if ((count == 0U) || (count > kIronDukeBlkMaxChunkSectors) || (len < need)) {
        return 0U;
    }
    __builtin_memcpy(tr->ipcBuf->data, src, need);
    victorios::ipc::IpcMessage req {};
    victorios::ipc::IpcMessage rep {};
    req.label   = static_cast<uint64_t>(victorios::ipc::BlkOp::WriteSectors);
    req.regs[0] = lba;
    req.regs[1] = static_cast<uint64_t>(count);
    req.regs[2] = tr->portSelector;
    if ((callIronDukeBlkRetry(req, rep) != 0LL) || (static_cast<int64_t>(rep.regs[0]) != static_cast<int64_t>(count))) {
        return 0U;
    }
    return count;
}

/// @brief Propagate an explicit durability flush barrier to `blk.elf`.
/// @param ctx Opaque `IronDukeBlkTransport*` context pointer.
/// @return True when `blk.elf` confirms cache flush completion.
/// @satisfies VICTORIOS-IRONDUKE-003-02
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - matches BlkIpcAdapter non-const callback signature
static bool ironDukeFlushBarrier(void* ctx) noexcept
{
    IronDukeBlkTransport* const tr = static_cast<IronDukeBlkTransport*>(ctx);
    if ((tr == nullptr) || !tr->connected) {
        return false;
    }
    victorios::ipc::IpcMessage req {};
    victorios::ipc::IpcMessage rep {};
    req.label   = static_cast<uint64_t>(victorios::ipc::BlkOp::Flush);
    req.regs[0] = tr->portSelector;
    return (callIronDukeBlkRetry(req, rep) == 0LL) && (static_cast<int64_t>(rep.regs[0]) == 0LL);
}

/// @brief Probe `blk.elf` on CNode slot `3U` and bind `transport` into `adapter`.
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores mutable ipcBuf handle in transport
bool initIronDukeBlkTransport(IronDukeBlkTransport& transport, victorios::ipc::SharedIpcBuffer* ipcBuf,
    uint64_t portSelector, ironduke::ipc::BlkIpcAdapter& adapter) noexcept
{
    transport = IronDukeBlkTransport {};
    adapter   = ironduke::ipc::BlkIpcAdapter {};
    if (ipcBuf == nullptr) {
        return false;
    }
    victorios::ipc::IpcMessage req {};
    victorios::ipc::IpcMessage rep {};
    req.label   = static_cast<uint64_t>(victorios::ipc::BlkOp::Info);
    req.regs[0] = portSelector;
    if ((callIronDukeBlkRetry(req, rep) != 0LL) || (static_cast<int64_t>(rep.regs[0]) != 0LL)
        || (rep.regs[1] == 0ULL)) {
        return false;
    }
    transport.ipcBuf          = ipcBuf;
    transport.totalSectors    = rep.regs[1];
    transport.portSelector    = portSelector;
    transport.activePortIndex = static_cast<uint8_t>(rep.regs[3]);
    transport.connected       = true;

    adapter.ctx          = &transport;
    adapter.totalSectors = transport.totalSectors;
    adapter.readFn       = &ironDukeReadSectors;
    adapter.writeFn      = &ironDukeWriteSectors;
    adapter.flushFn      = &ironDukeFlushBarrier;
    adapter.connected    = true;
    return true;
}
