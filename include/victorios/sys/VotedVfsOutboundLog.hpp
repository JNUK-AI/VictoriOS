#pragma once

#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/mm/EdacCodecs.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Byte size of one hardware block sector exchanged with `blk.elf`.
inline constexpr size_t kVfsBlkSectorBytes = 512U;

/// @brief Target server receiving an intercepted outbound IPC call from a replicated `vfs.elf`.
/// @satisfies VICTORIOS-REDUND-005-12
enum class VfsOutboundTarget : uint8_t {
    /// @brief Outbound call directed to `drv.elf` (capability slot `2`).
    Driver = 1U,
    /// @brief Outbound call directed to `blk.elf` (capability slot `5`).
    Block = 2U
};

/// @brief Captured outbound `drv.elf` or `blk.elf` call recorded for follower replay within one round.
/// @satisfies VICTORIOS-REDUND-005-12
struct VfsOutboundCallRecord {
    /// @brief Original outbound request label.
    uint64_t label { 0ULL };
    /// @brief Original outbound request register arguments `regs[0..3]`.
    uint64_t reqRegs[4] {};
    /// @brief Captured reply kernel return code (preserves `kErrPipe` during failover).
    int64_t replyRc { 0LL };
    /// @brief Captured reply message label.
    uint64_t replyLabel { 0ULL };
    /// @brief Captured reply register arguments `regs[0..3]`.
    uint64_t replyRegs[4] {};
    /// @brief Valid reply payload byte count copied into `dataSlot`.
    size_t replyDataLen { 0U };
    /// @brief `CRC32C` checksum of outbound request payload bytes (`0` when empty).
    uint32_t reqDataCrc { 0U };
    /// @brief Index into external reply payload pool, or `-1` when no payload bytes were saved.
    int16_t dataSlot { static_cast<int16_t>(-1) };
    /// @brief Target server identifier (`Driver` or `Block`).
    uint8_t target { 0U };

    /// @brief Reset every field explicitly without synthesised assignment.
    constexpr void clear() noexcept
    {
        label      = 0ULL;
        replyRc    = 0LL;
        replyLabel = 0ULL;
        for (size_t i = 0U; i < 4U; ++i) {
            reqRegs[i]   = 0ULL;
            replyRegs[i] = 0ULL;
        }
        replyDataLen = 0U;
        reqDataCrc   = 0U;
        dataSlot     = static_cast<int16_t>(-1);
        target       = 0U;
    }
};

/// @brief Inputs captured by the round leader when recording one outbound `drv.elf` or `blk.elf` call.
/// @satisfies VICTORIOS-REDUND-005-12
struct VfsOutboundRecordSpec {
    /// @brief Target server receiving the real outbound call.
    VfsOutboundTarget target { VfsOutboundTarget::Driver };
    /// @brief Outbound request message.
    victorios::abi::IpcMessage req {};
    /// @brief Checksum of outbound request payload bytes (`0` when empty).
    uint32_t reqDataCrc { 0U };
    /// @brief Kernel return code from calling the real server.
    int64_t replyRc { 0LL };
    /// @brief Reply message returned by the real server.
    victorios::abi::IpcMessage reply {};
    /// @brief Byte count of reply payload data to persist in a data slot.
    size_t replyDataLen { 0U };
};

/// @brief Replayed outbound call result returned to a follower or standby replica.
/// @satisfies VICTORIOS-REDUND-005-12
struct VfsOutboundReplayResult {
    /// @brief Replayed kernel return code.
    int64_t replyRc { 0LL };
    /// @brief Replayed IPC reply message (`transferCapSlot` always cleared).
    victorios::abi::IpcMessage reply {};
    /// @brief External reply payload slot index, or `-1` when no payload bytes were saved.
    int16_t dataSlot { static_cast<int16_t>(-1) };
    /// @brief Valid reply payload byte count stored inside `dataSlot`.
    size_t replyDataLen { 0U };

    /// @brief Reset every field explicitly without synthesised assignment.
    constexpr void clear() noexcept
    {
        replyRc          = 0LL;
        reply.label      = 0ULL;
        reply.badge      = 0ULL;
        reply.senderTid  = 0ULL;
        reply.senderTgid = 0ULL;
        for (size_t i = 0U; i < 4U; ++i) {
            reply.regs[i] = 0ULL;
        }
        reply.transferCapSlot = victorios::abi::kInvalidCapSlot;
        reply.recvCapSlot     = victorios::abi::kInvalidCapSlot;
        dataSlot              = static_cast<int16_t>(-1);
        replyDataLen          = 0U;
    }
};

/// @brief Bounded per-round outbound IPC replay log ensuring exactly-once `drv.elf`/`blk.elf` side effects.
/// @tparam MaxEntries Maximum outbound calls captured in one voted `VfsOp` round.
/// @tparam MaxDataSlots Maximum outbound reply buffers saved in the companion kernel pool.
/// @satisfies VICTORIOS-REDUND-005-12
template <size_t MaxEntries = 320U, size_t MaxDataSlots = 64U> class VfsOutboundReplayLog {
public:
    /// @brief Construct an empty replay log.
    constexpr VfsOutboundReplayLog() noexcept = default;

    /// @brief Clear active record counters, overflow latch, and cursors for a new voted round.
    constexpr void reset() noexcept
    {
        m_count        = 0U;
        m_cursor       = 0U;
        m_usedDataSlot = 0U;
        m_overflowed   = false;
    }

    /// @brief Rewind the replay cursor to zero before invoking a follower or standby replica.
    constexpr void beginReplay() noexcept
    {
        m_cursor = 0U;
    }

    /// @brief Append one real leader outbound call into the replay log.
    /// @param spec Leader outbound call metadata and reply.
    /// @param outDataSlot Assigned reply payload slot index, or `-1` when `replyDataLen == 0`.
    /// @return True when recorded cleanly, or false when capacity is exhausted and overflow latches.
    constexpr bool recordCall(const VfsOutboundRecordSpec& spec, int16_t& outDataSlot) noexcept
    {
        outDataSlot = static_cast<int16_t>(-1);
        if (m_overflowed || (m_count >= MaxEntries)) {
            m_overflowed = true;
            return false;
        }
        int16_t slot = static_cast<int16_t>(-1);
        if (spec.replyDataLen > 0U) {
            if (m_usedDataSlot >= MaxDataSlots) {
                m_overflowed = true;
                return false;
            }
            slot = static_cast<int16_t>(m_usedDataSlot++);
        }
        VfsOutboundCallRecord& rec = m_entries[m_count++];
        rec.clear();
        rec.label      = spec.req.label;
        rec.replyRc    = spec.replyRc;
        rec.replyLabel = spec.reply.label;
        for (size_t i = 0U; i < 4U; ++i) {
            rec.reqRegs[i]   = spec.req.regs[i];
            rec.replyRegs[i] = spec.reply.regs[i];
        }
        rec.replyDataLen = spec.replyDataLen;
        rec.reqDataCrc   = spec.reqDataCrc;
        rec.dataSlot     = slot;
        rec.target       = static_cast<uint8_t>(spec.target);
        outDataSlot      = slot;
        return true;
    }

    /// @brief Match a follower outbound call against the next recorded leader entry and return its replay.
    /// @param target Target server requested by the follower.
    /// @param req Outbound IPC request emitted by the follower.
    /// @param reqDataCrc Checksum of the follower's request payload bytes.
    /// @param outResult Output replayed return code, message, and payload slot index.
    /// @return True when not overflowed and target, label, registers, and checksum match.
    constexpr bool matchReplay(VfsOutboundTarget target, const victorios::abi::IpcMessage& req, uint32_t reqDataCrc,
        VfsOutboundReplayResult& outResult) noexcept
    {
        outResult.clear();
        if (m_overflowed || (m_cursor >= m_count)) {
            return false;
        }
        const VfsOutboundCallRecord& rec = m_entries[m_cursor];
        if ((rec.target != static_cast<uint8_t>(target)) || (rec.label != req.label)
            || (rec.reqDataCrc != reqDataCrc)) {
            return false;
        }
        for (size_t i = 0U; i < 4U; ++i) {
            if (rec.reqRegs[i] != req.regs[i]) {
                return false;
            }
        }
        ++m_cursor;
        outResult.replyRc     = rec.replyRc;
        outResult.reply.label = rec.replyLabel;
        for (size_t i = 0U; i < 4U; ++i) {
            outResult.reply.regs[i] = rec.replyRegs[i];
        }
        outResult.reply.transferCapSlot = victorios::abi::kInvalidCapSlot;
        outResult.reply.recvCapSlot     = victorios::abi::kInvalidCapSlot;
        outResult.dataSlot              = rec.dataSlot;
        outResult.replyDataLen          = rec.replyDataLen;
        return true;
    }

    /// @brief Return total outbound calls recorded by the leader in this round.
    /// @return Recorded entry count.
    constexpr size_t recordedCount() const noexcept
    {
        return m_count;
    }

    /// @brief Return the follower replay cursor position.
    /// @return Number of recorded entries consumed by the current follower.
    constexpr size_t replayCursor() const noexcept
    {
        return m_cursor;
    }

    /// @brief Return the number of reply data slots allocated from the companion pool.
    /// @return Allocated reply payload slot count.
    constexpr size_t usedDataSlots() const noexcept
    {
        return m_usedDataSlot;
    }

    /// @brief Return true when the entry table or reply data pool overflowed in this round.
    /// @return Sticky overflow latch state.
    constexpr bool overflowed() const noexcept
    {
        return m_overflowed;
    }

private:
    /// @brief Fixed-capacity array of recorded outbound calls.
    VfsOutboundCallRecord m_entries[MaxEntries] {};
    /// @brief Number of populated entries inside `m_entries`.
    size_t m_count { 0U };
    /// @brief Next entry index expected by the active follower replay.
    size_t m_cursor { 0U };
    /// @brief Number of companion reply data slots assigned so far.
    size_t m_usedDataSlot { 0U };
    /// @brief Sticky latch set when capacity is exceeded to prevent leader-follower desynchronisation.
    bool m_overflowed { false };
};

/// @brief Maximum shared sector-buffer slots reserved for staged `TMR` `vfs.elf` writes per round.
inline constexpr size_t kMaxVfsStagedWritePool = 512U;

/// @brief One staged `BlkOp::WriteSectors` mutation buffered for quorum commit.
/// @satisfies VICTORIOS-REDUND-005-13
struct VfsStagedWriteEntry {
    /// @brief Starting logical block address (`LBA`).
    uint64_t lba { 0ULL };
    /// @brief Number of 512-byte sectors written.
    uint32_t sectorCount { 0U };
    /// @brief Valid payload byte count stored inside `poolSlot`.
    uint32_t byteLen { 0U };
    /// @brief `CRC32C` digest of the staged write payload bytes.
    uint32_t dataCrc { 0U };
    /// @brief Index into the kernel staged-write payload pool.
    int16_t poolSlot { static_cast<int16_t>(-1) };
    /// @brief True when this slot holds a valid staged write.
    bool valid { false };

    /// @brief Reset every field explicitly.
    constexpr void clear() noexcept
    {
        lba         = 0ULL;
        sectorCount = 0U;
        byteLen     = 0U;
        dataCrc     = 0U;
        poolSlot    = static_cast<int16_t>(-1);
        valid       = false;
    }
};

/// @brief Descriptor passed to `VfsStagedWriteLog::stageWrite`.
/// @satisfies VICTORIOS-REDUND-005-13
struct VfsStagedWriteSpec {
    /// @brief Starting logical block address (`LBA`).
    uint64_t lba { 0ULL };
    /// @brief Number of 512-byte sectors written.
    uint32_t sectorCount { 0U };
    /// @brief Payload byte count stored inside `poolSlot`.
    uint32_t byteLen { 0U };
    /// @brief `CRC32C` digest computed over the staged write payload bytes.
    uint32_t dataCrc { 0U };
    /// @brief Index into the kernel staged-write payload pool.
    int16_t poolSlot { static_cast<int16_t>(-1) };
};

/// @brief Descriptor specifying one `BlkOp::ReadSectors` range for read-your-own-writes overlay.
/// @satisfies VICTORIOS-REDUND-005-13
struct VfsReadOverlaySpec {
    /// @brief Starting read logical block address (`LBA`).
    uint64_t readLba { 0ULL };
    /// @brief Number of 512-byte sectors read into `dst`.
    uint32_t readSectors { 0U };
    /// @brief Destination byte buffer populated with base read data.
    uint8_t* dst { nullptr };
    /// @brief Byte capacity of `dst`.
    size_t dstBytes { 0U };
};

/// @brief Computed byte-range overlap between one staged write entry and a read range.
/// @satisfies VICTORIOS-REDUND-005-13
struct StagedOverlaySpan {
    /// @brief Destination byte offset inside `readSpec.dst`.
    size_t dstOff { 0U };
    /// @brief Source byte offset inside the staged payload slot.
    size_t srcOff { 0U };
    /// @brief Number of overlapping bytes to copy.
    size_t bytes { 0U };
};

/// @brief Compute the clamped byte overlap between `entry` and `readSpec`.
/// @param entry Staged write metadata.
/// @param readSpec Target read range and buffer.
/// @param poolSlotBytes Byte capacity of each staged-write pool slot.
/// @param outSpan Output byte offsets and copy length.
/// @return True when a valid non-empty overlap fits within both buffers.
/// @satisfies VICTORIOS-REDUND-005-13
constexpr bool computeStagedOverlaySpan(const VfsStagedWriteEntry& entry, const VfsReadOverlaySpec& readSpec,
    size_t poolSlotBytes, StagedOverlaySpan& outSpan) noexcept
{
    const uint64_t readEnd  = readSpec.readLba + readSpec.readSectors;
    const uint64_t writeEnd = entry.lba + entry.sectorCount;
    if ((readEnd < readSpec.readLba) || (writeEnd < entry.lba)) {
        return false;
    }
    const uint64_t ovStart = entry.lba > readSpec.readLba ? entry.lba : readSpec.readLba;
    const uint64_t ovEnd   = writeEnd < readEnd ? writeEnd : readEnd;
    if (ovStart >= ovEnd) {
        return false;
    }
    outSpan.dstOff = static_cast<size_t>(ovStart - readSpec.readLba) * kVfsBlkSectorBytes;
    outSpan.srcOff = static_cast<size_t>(ovStart - entry.lba) * kVfsBlkSectorBytes;
    outSpan.bytes  = static_cast<size_t>(ovEnd - ovStart) * kVfsBlkSectorBytes;
    const bool srcOk
        = (outSpan.srcOff + outSpan.bytes <= entry.byteLen) && (outSpan.srcOff + outSpan.bytes <= poolSlotBytes);
    return srcOk && (outSpan.dstOff + outSpan.bytes <= readSpec.dstBytes);
}

/// @brief Copy overlapping sectors from one staged write entry into `readSpec.dst`.
/// @param entry Staged write metadata.
/// @param pool Base pointer to the kernel staged-write payload pool.
/// @param readSpec Target read range and buffer.
/// @satisfies VICTORIOS-REDUND-005-13
template <size_t PoolSlotBytes>
inline void applyStagedWriteOverlayEntry(
    const VfsStagedWriteEntry& entry, const uint8_t (*pool)[PoolSlotBytes], const VfsReadOverlaySpec& readSpec) noexcept
{
    const bool validPtrs = (readSpec.dst != nullptr) && (pool != nullptr);
    if (!entry.valid || !validPtrs || (entry.poolSlot < 0)) {
        return;
    }
    const size_t slotIdx   = static_cast<size_t>(entry.poolSlot);
    const size_t slotsUsed = (entry.byteLen / PoolSlotBytes) + (((entry.byteLen % PoolSlotBytes) != 0U) ? 1U : 0U);
    StagedOverlaySpan span {};
    if ((slotIdx >= kMaxVfsStagedWritePool) || (slotsUsed > (kMaxVfsStagedWritePool - slotIdx))
        || !computeStagedOverlaySpan(entry, readSpec, slotsUsed * PoolSlotBytes, span)) {
        return;
    }
    for (size_t i = 0U; i < span.bytes; ++i) {
        const size_t totalOff         = span.srcOff + i;
        readSpec.dst[span.dstOff + i] = pool[slotIdx + (totalOff / PoolSlotBytes)][totalOff % PoolSlotBytes];
    }
}

/// @brief Bounded per-voter log of staged `BlkOp::WriteSectors` calls awaiting quorum commit.
/// @tparam MaxWrites Maximum staged writes recorded per voter inside one round.
/// @satisfies VICTORIOS-REDUND-005-13
template <size_t MaxWrites = 256U> class VfsStagedWriteLog {
public:
    /// @brief Construct an empty staged write log.
    constexpr VfsStagedWriteLog() noexcept = default;

    /// @brief Clear all staged writes and the overflow latch for a new round.
    constexpr void reset() noexcept
    {
        for (size_t i = 0U; i < MaxWrites; ++i) {
            m_entries[i].clear();
        }
        m_count      = 0U;
        m_overflowed = false;
    }

    /// @brief Append one staged block write metadata entry into this voter's log.
    /// @param spec Staged write metadata and payload pool index.
    /// @return True when stored cleanly, or false when full (latching `m_overflowed`).
    constexpr bool stageWrite(const VfsStagedWriteSpec& spec) noexcept
    {
        if (m_overflowed || (m_count >= MaxWrites) || (spec.poolSlot < 0)) {
            m_overflowed = true;
            return false;
        }
        m_entries[m_count++]
            = VfsStagedWriteEntry { spec.lba, spec.sectorCount, spec.byteLen, spec.dataCrc, spec.poolSlot, true };
        return true;
    }

    /// @brief Compute a deterministic 32-bit digest over every staged write in this round.
    /// @return Digest committing count, overflow state, LBAs, counts, byte lengths, and payload CRCs.
    constexpr uint32_t summaryDigest() const noexcept
    {
        uint32_t crc = 0xFFFFFFFFU;
        crc          = victorios::mm::Crc32c::stepWord32(crc, static_cast<uint32_t>(m_count));
        crc          = victorios::mm::Crc32c::stepWord32(crc, m_overflowed ? 1U : 0U);
        for (size_t i = 0U; i < m_count; ++i) {
            const VfsStagedWriteEntry& e = m_entries[i];

            crc = victorios::mm::Crc32c::stepWord32(crc, static_cast<uint32_t>(e.lba & 0xFFFFFFFFULL));
            crc = victorios::mm::Crc32c::stepWord32(crc, static_cast<uint32_t>(e.lba >> 32U));
            crc = victorios::mm::Crc32c::stepWord32(crc, e.sectorCount);
            crc = victorios::mm::Crc32c::stepWord32(crc, e.byteLen);
            crc = victorios::mm::Crc32c::stepWord32(crc, e.dataCrc);
        }
        return ~crc;
    }

    /// @brief Overlay staged sector writes in order onto a base `BlkOp::ReadSectors` buffer.
    /// @tparam PoolSlotBytes Capacity of each staged-write pool slot in bytes.
    /// @param pool Base pointer to the kernel staged-write payload pool.
    /// @param readSpec Read range and destination byte buffer.
    template <size_t PoolSlotBytes>
    void overlayReadSectors(const uint8_t (*pool)[PoolSlotBytes], const VfsReadOverlaySpec& readSpec) const noexcept
    {
        for (size_t i = 0U; i < m_count; ++i) {
            applyStagedWriteOverlayEntry(m_entries[i], pool, readSpec);
        }
    }

    /// @brief Return number of staged writes recorded in this round.
    /// @return Staged write count in `[0, MaxWrites]`.
    constexpr size_t count() const noexcept
    {
        return m_count;
    }

    /// @brief Return true when staged write capacity overflowed in this round.
    /// @return Sticky overflow flag.
    constexpr bool overflowed() const noexcept
    {
        return m_overflowed;
    }

    /// @brief Return a read-only pointer to staged write entry `idx`.
    /// @param idx Entry index strictly less than `count()`.
    /// @return Entry pointer, or `nullptr` when out of bounds.
    constexpr const VfsStagedWriteEntry* entryAt(size_t idx) const noexcept
    {
        return idx < m_count ? &m_entries[idx] : nullptr;
    }

private:
    /// @brief Fixed-capacity array of staged writes emitted by one voter.
    VfsStagedWriteEntry m_entries[MaxWrites] {};
    /// @brief Number of valid entries stored in `m_entries`.
    size_t m_count { 0U };
    /// @brief Sticky overflow flag preventing partial commit on saturation.
    bool m_overflowed { false };
};

} // namespace victorios::sys
