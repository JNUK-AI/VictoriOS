#include "VfsIpcBlockDevice.hpp"
#include "SyscallStubs.hpp"

/// @brief Call `blk.elf` (`slot 5`), retrying up to three times when failover returns `kErrPipe`.
/// @param req Request message forwarded to `blk.elf`.
/// @param rep Reply message populated on response.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-SRV-VFS-002-02
static int64_t callBlkIpcRetry(const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    int64_t rc = victorios::abi::kErrPipe;
    for (uint8_t attempt = 0U; attempt < 3U; ++attempt) {
        rep = victorios::ipc::IpcMessage {};
        rc  = victorios::user::sysIpcCallFast(5U, &req, &rep);
        if (rc != victorios::abi::kErrPipe)
            return rc;
    }
    return rc;
}

/// @brief Query `blk.elf` via `BlkOp::Info` and bind `buf` for sector transfers.
/// @satisfies VICTORIOS-SRV-VFS-002-02
bool IpcBlockDevice::initialize(victorios::ipc::SharedIpcBuffer* const buf) noexcept
{
    m_buf         = buf;
    m_sectorCount = 0ULL;
    m_initialized = false;
    if (m_buf == nullptr)
        return false;
    victorios::ipc::IpcMessage req {}, rep {};
    req.label = static_cast<uint64_t>(victorios::ipc::BlkOp::Info);
    if ((callBlkIpcRetry(req, rep) != 0LL) || (static_cast<int64_t>(rep.regs[0]) != 0LL) || (rep.regs[1] == 0ULL))
        return false;
    m_sectorCount = rep.regs[1];
    m_initialized = true;
    return true;
}

/// @brief Read `count` 512-byte sectors starting at `lba` into `dst`.
/// @satisfies VICTORIOS-SRV-VFS-002-02
bool IpcBlockDevice::readSectors(uint64_t lba, uint32_t count, victorios::types::Span<uint8_t> dst) const noexcept
{
    if (!m_initialized || (m_buf == nullptr))
        return false;
    if (count == 0U)
        return true;
    if (dst.size() < static_cast<size_t>(count) * kIpcBlkSectorBytes)
        return false;
    for (uint32_t done = 0U; done < count;) {
        const uint32_t chunk = (count - done) < kIpcBlkMaxSectors ? (count - done) : kIpcBlkMaxSectors;
        victorios::ipc::IpcMessage req {}, rep {};
        req.label   = static_cast<uint64_t>(victorios::ipc::BlkOp::ReadSectors);
        req.regs[0] = lba + done;
        req.regs[1] = static_cast<uint64_t>(chunk);
        if ((callBlkIpcRetry(req, rep) != 0LL) || (static_cast<int64_t>(rep.regs[0]) != static_cast<int64_t>(chunk)))
            return false;
        const size_t bytes = static_cast<size_t>(chunk) * kIpcBlkSectorBytes;
        __builtin_memcpy(dst.data() + (static_cast<size_t>(done) * kIpcBlkSectorBytes), m_buf->data, bytes);
        done += chunk;
    }
    return true;
}

/// @brief Write `count` 512-byte sectors from `src` starting at `lba`.
/// @satisfies VICTORIOS-SRV-VFS-002-02
bool IpcBlockDevice::writeSectors(uint64_t lba, uint32_t count, victorios::types::Span<const uint8_t> src) noexcept
{
    if (!m_initialized || (m_buf == nullptr))
        return false;
    if (count == 0U)
        return true;
    if (src.size() < static_cast<size_t>(count) * kIpcBlkSectorBytes)
        return false;
    for (uint32_t done = 0U; done < count;) {
        const uint32_t chunk = (count - done) < kIpcBlkMaxSectors ? (count - done) : kIpcBlkMaxSectors;
        const size_t bytes   = static_cast<size_t>(chunk) * kIpcBlkSectorBytes;
        __builtin_memcpy(m_buf->data, src.data() + (static_cast<size_t>(done) * kIpcBlkSectorBytes), bytes);
        victorios::ipc::IpcMessage req {}, rep {};
        req.label   = static_cast<uint64_t>(victorios::ipc::BlkOp::WriteSectors);
        req.regs[0] = lba + done;
        req.regs[1] = static_cast<uint64_t>(chunk);
        if ((callBlkIpcRetry(req, rep) != 0LL) || (static_cast<int64_t>(rep.regs[0]) != static_cast<int64_t>(chunk)))
            return false;
        done += chunk;
    }
    return true;
}

/// @brief Flush volatile disk caches on `blk.elf`.
/// @satisfies VICTORIOS-SRV-VFS-002-02
bool IpcBlockDevice::flush() const noexcept
{
    if (!m_initialized)
        return false;
    victorios::ipc::IpcMessage req {}, rep {};
    req.label = static_cast<uint64_t>(victorios::ipc::BlkOp::Flush);
    return (callBlkIpcRetry(req, rep) == 0LL) && (static_cast<int64_t>(rep.regs[0]) == 0LL);
}

/// @brief Return total block capacity in 512-byte sectors.
/// @satisfies VICTORIOS-SRV-VFS-002-02
uint64_t IpcBlockDevice::sectorCount() const noexcept
{
    return m_sectorCount;
}

/// @brief Return whether `blk.elf` reported a live disk.
/// @satisfies VICTORIOS-SRV-VFS-002-02
bool IpcBlockDevice::isInitialized() const noexcept
{
    return m_initialized;
}
