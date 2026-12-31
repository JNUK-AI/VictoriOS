#pragma once

#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/mm/EdacCodecs.hpp"
#include "victorios/sys/RedundancyGroup.hpp"
#include "victorios/sys/VotedIpcProxy.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Deferred external mount status returned by `vfs.elf` (`kVfsDeferredMountWait`).
inline constexpr int64_t kVfsDeferredMountStatus = -513LL;

/// @brief Byte size of `MountWireReq` written into `SharedIpcBuffer::data` on deferred mount waits.
inline constexpr size_t kVfsDeferredWireReqBytes = 320U;

/// @brief Byte size of `Ext2StatFs` returned by `VfsOp::StatFs`.
inline constexpr size_t kVfsStatFsBytes = 40U;

/// @brief Byte size of `RtcDateTime` transferred by `RtcRead` and `RtcWrite`.
inline constexpr size_t kVfsRtcDateTimeBytes = 12U;

/// @brief Byte size of framebuffer geometry metadata returned by `FbGetInfo`.
inline constexpr size_t kVfsFbInfoBytes = 32U;

/// @brief Byte size of one hardware block sector exchanged with `blk.elf`.
inline constexpr size_t kVfsBlkSectorBytes = 512U;

/// @brief Target server receiving an intercepted outbound IPC call from a replicated `vfs.elf`.
/// @satisfies VICTORIOS-REDUND-005-01
enum class VfsOutboundTarget : uint8_t {
    /// @brief Outbound call directed to `drv.elf` (capability slot `2`).
    Driver = 1U,
    /// @brief Outbound call directed to `blk.elf` (capability slot `5`).
    Block = 2U
};

/// @brief Fault-injection selector triggering synthetic silent data corruption on a voted `vfs.elf` reply.
/// @satisfies VICTORIOS-REDUND-005-01
enum class VfsFaultInjectKind : uint8_t {
    /// @brief No synthetic silent data corruption armed.
    None = 0U,
    /// @brief Corrupt voter index `1` once in `TMR` `(3, 2, 1)` mode.
    TmrSdc = 1U
};

/// @brief Selects the `SharedIpcBuffer` regions to hash for a `VfsOp` reply.
/// @satisfies VICTORIOS-REDUND-005-01
struct VfsReplyPayloadSpec {
    /// @brief True when `SharedIpcBuffer::path` forms part of the reply output.
    bool hashPath { false };
    /// @brief Valid byte count inside `SharedIpcBuffer::data` to include in the reply digest.
    size_t dataBytes { 0U };

    /// @brief Reset every field explicitly without synthesised assignment.
    constexpr void clear() noexcept
    {
        hashPath  = false;
        dataBytes = 0U;
    }
};

/// @brief Captured outbound `drv.elf` or `blk.elf` call recorded for follower replay within one round.
/// @satisfies VICTORIOS-REDUND-005-01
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
/// @satisfies VICTORIOS-REDUND-005-01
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
/// @satisfies VICTORIOS-REDUND-005-01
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
/// @satisfies VICTORIOS-REDUND-005-01
template <size_t MaxEntries = 320U, size_t MaxDataSlots = 64U> class VfsOutboundReplayLog {
public:
    /// @brief Construct an empty replay log.
    constexpr VfsOutboundReplayLog() noexcept = default;

    /// @brief Clear active record counters and cursors in `O(1)` time for a new voted round.
    constexpr void reset() noexcept
    {
        m_count        = 0U;
        m_cursor       = 0U;
        m_usedDataSlot = 0U;
    }

    /// @brief Rewind the replay cursor to zero before invoking a follower or standby replica.
    constexpr void beginReplay() noexcept
    {
        m_cursor = 0U;
    }

    /// @brief Append one real leader outbound call into the replay log.
    /// @param spec Leader outbound call metadata and reply.
    /// @param outDataSlot Assigned reply payload slot index, or `-1` when `replyDataLen == 0`.
    /// @return True when recorded cleanly, or false when log or payload pool capacity is exhausted.
    constexpr bool recordCall(const VfsOutboundRecordSpec& spec, int16_t& outDataSlot) noexcept
    {
        outDataSlot = static_cast<int16_t>(-1);
        if (m_count >= MaxEntries) {
            return false;
        }
        int16_t slot = static_cast<int16_t>(-1);
        if (spec.replyDataLen > 0U) {
            if (m_usedDataSlot >= MaxDataSlots) {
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
    /// @return True when target, label, registers, and request checksum match the recorded leader call.
    constexpr bool matchReplay(VfsOutboundTarget target, const victorios::abi::IpcMessage& req, uint32_t reqDataCrc,
        VfsOutboundReplayResult& outResult) noexcept
    {
        outResult.clear();
        if (m_cursor >= m_count) {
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

private:
    /// @brief Fixed-capacity array of recorded outbound calls.
    VfsOutboundCallRecord m_entries[MaxEntries] {};
    /// @brief Number of populated entries inside `m_entries`.
    size_t m_count { 0U };
    /// @brief Next entry index expected by the active follower replay.
    size_t m_cursor { 0U };
    /// @brief Number of companion reply data slots assigned so far.
    size_t m_usedDataSlot { 0U };
};

/// @brief Pure state machine governing live Active-Standby `(1, 1, 1)` and voted `vfs.elf` ensembles.
/// @satisfies VICTORIOS-REDUND-005-01
class VotedVfsProxy {
public:
    /// @brief Construct an unconfigured VFS redundancy proxy.
    constexpr VotedVfsProxy() noexcept = default;

    /// @brief Reset every replica state, counter, and fault-injection flag explicitly.
    constexpr void reset() noexcept
    {
        m_serviceId       = 0U;
        m_voters          = 0U;
        m_quorum          = 0U;
        m_standbys        = 0U;
        m_replicaCount    = 0U;
        m_simplexFallback = false;
        m_inSimplexMode   = false;
        m_active          = false;
        m_sdcInjected     = false;
        m_votedRounds     = 0ULL;
        for (size_t i = 0U; i < kMaxRedundancyReplicas; ++i) {
            m_states[i] = VotedReplicaState::Unused;
        }
    }

    /// @brief Configure a multi-replica VFS ensemble with `V + S >= 2`.
    /// @param serviceId Logical service identifier (`3` for `vfs.elf`).
    /// @param voters Active voter count `V` (`1..4`).
    /// @param quorum Strict-majority quorum threshold `K`.
    /// @param standbys Hot-standby shadow count `S` (`V + S <= 4`).
    /// @param simplexFallback True to allow degradation to sole `SimplexSafe` mode.
    /// @return True when configured cleanly.
    constexpr bool configure(
        uint32_t serviceId, uint8_t voters, uint8_t quorum, uint8_t standbys, bool simplexFallback) noexcept
    {
        reset();
        const unsigned int total = static_cast<unsigned int>(voters) + static_cast<unsigned int>(standbys);
        if ((serviceId == 0U) || (total < 2U) || !RedundancyConfigParser::isValidTuple(voters, quorum, standbys)) {
            return false;
        }
        m_serviceId       = serviceId;
        m_voters          = voters;
        m_quorum          = quorum;
        m_standbys        = standbys;
        m_replicaCount    = static_cast<uint8_t>(total);
        m_simplexFallback = simplexFallback;
        m_active          = true;
        for (uint8_t i = 0U; i < m_replicaCount; ++i) {
            m_states[i] = (i < voters) ? VotedReplicaState::ActiveVoter : VotedReplicaState::HotStandby;
        }
        return true;
    }

    /// @brief Build the fan-out execution plan for an incoming `VfsOp` IPC call.
    /// @return Populated `VotedIpcPlan` listing active voters and state-synchronised standbys.
    constexpr VotedIpcPlan buildCallPlan() const noexcept
    {
        VotedIpcPlan plan {};
        plan.simplexMode = m_inSimplexMode;
        for (uint8_t i = 0U; i < m_replicaCount; ++i) {
            if ((m_states[i] == VotedReplicaState::ActiveVoter) || (m_states[i] == VotedReplicaState::SimplexSafe)) {
                plan.voterSlots[plan.voterCount++] = i;
            } else if (m_states[i] == VotedReplicaState::HotStandby) {
                plan.standbySlots[plan.standbyCount++] = i;
            } else {
                // Quarantined or unused slot excluded from IPC fan-out.
            }
        }
        return plan;
    }

    /// @brief Classify byte length for fixed-size `VfsOp` replies that return status zero.
    /// @param op Decoded `VfsOp` opcode.
    /// @return Fixed payload byte size, or zero when reply is register-only.
    static constexpr size_t classifyVfsZeroStatusDataBytes(victorios::ipc::VfsOp op) noexcept
    {
        switch (op) {
        case victorios::ipc::VfsOp::StatFs:
            return kVfsStatFsBytes;
        case victorios::ipc::VfsOp::RtcRead:
            return kVfsRtcDateTimeBytes;
        case victorios::ipc::VfsOp::FbGetInfo:
            return kVfsFbInfoBytes;
        case victorios::ipc::VfsOp::RasGetReport:
            return sizeof(victorios::ipc::PlatformRasSnapshot);
        case victorios::ipc::VfsOp::AudioIo:
            return sizeof(victorios::ipc::PlatformAudioInfo);
        default:
            return 0U;
        }
    }

    /// @brief Classify byte length for `Stat`, `Read`, `PipeRead`, `Readlink`, `ConsoleRead`, and `InputRead` replies.
    /// @param op Decoded `VfsOp` opcode.
    /// @param repReg0 First reply register (`rep.regs[0]`).
    /// @return Clamped data byte count inside `SharedIpcBuffer::data`.
    static constexpr size_t classifyVfsDataBytes(victorios::ipc::VfsOp op, int64_t repReg0) noexcept
    {
        if (op == victorios::ipc::VfsOp::GpuCtl) {
            return sizeof(victorios::ipc::PlatformGpuReply);
        }
        if ((op == victorios::ipc::VfsOp::Stat) || (op == victorios::ipc::VfsOp::Lstat)
            || (op == victorios::ipc::VfsOp::Fstat)) {
            return (repReg0 == 0LL) ? sizeof(victorios::ipc::StatExtMeta) : 0U;
        }
        if ((op == victorios::ipc::VfsOp::Read) || (op == victorios::ipc::VfsOp::PipeRead)
            || (op == victorios::ipc::VfsOp::Readlink) || (op == victorios::ipc::VfsOp::ConsoleRead)
            || (op == victorios::ipc::VfsOp::InputRead)) {
            return (repReg0 > 0LL) ? clampIpcDataBytes(static_cast<uint64_t>(repReg0)) : 0U;
        }
        return 0U;
    }

    /// @brief Classify which `SharedIpcBuffer` regions carry output data for a `VfsOp` reply.
    /// @param opLabel Incoming `VfsOp` opcode value.
    /// @param repReg0 First reply register (`rep.regs[0]`).
    /// @return `VfsReplyPayloadSpec` specifying `path` and `data` byte coverage.
    static constexpr VfsReplyPayloadSpec classifyVfsReplyPayload(uint64_t opLabel, int64_t repReg0) noexcept
    {
        VfsReplyPayloadSpec spec {};
        if (repReg0 == kVfsDeferredMountStatus) {
            spec.dataBytes = kVfsDeferredWireReqBytes;
            return spec;
        }
        const auto op = static_cast<victorios::ipc::VfsOp>(opLabel);
        if ((op == victorios::ipc::VfsOp::ReadDir) || (op == victorios::ipc::VfsOp::GetPath)) {
            spec.hashPath = (repReg0 > 0LL);
            return spec;
        }
        const size_t dataLen = classifyVfsDataBytes(op, repReg0);
        if (dataLen > 0U) {
            spec.dataBytes = dataLen;
            return spec;
        }
        if (repReg0 == 0LL) {
            spec.dataBytes = classifyVfsZeroStatusDataBytes(op);
        }
        return spec;
    }

    /// @brief Classify active `SharedIpcBuffer` regions for an incoming `VfsOp` request.
    /// @param req Incoming `VfsOp` request message.
    /// @return Minimal `IpcBufSlice` preserving the 400-byte mount and credentials tail.
    static constexpr IpcBufSlice classifyVfsReqSlice(const victorios::abi::IpcMessage& req) noexcept
    {
        return IpcBufSlice::forVfsReq(req);
    }

    /// @brief Classify active `SharedIpcBuffer` regions for a completed `VfsOp` reply.
    /// @param opLabel Incoming `VfsOp` opcode value.
    /// @param repReg0 First reply register (`rep.regs[0]`).
    /// @return Minimal `IpcBufSlice` covering all reply bytes written by `vfs.elf`.
    static constexpr IpcBufSlice classifyVfsReplySlice(uint64_t opLabel, int64_t repReg0) noexcept
    {
        const VfsReplyPayloadSpec spec = classifyVfsReplyPayload(opLabel, repReg0);
        return IpcBufSlice { spec.hashPath, false, spec.dataBytes };
    }

    /// @brief Return the request payload byte count to copy and hash for an outbound `drv.elf` call.
    /// @param req Outbound driver request message.
    /// @return Clamped byte count inside `SharedIpcBuffer::data`.
    static constexpr size_t classifyDriverReqDataBytes(const victorios::abi::IpcMessage& req) noexcept
    {
        switch (static_cast<victorios::ipc::DriverOp>(req.label)) {
        case victorios::ipc::DriverOp::ConsoleWrite:
            return clampIpcDataBytes(req.regs[0]);
        case victorios::ipc::DriverOp::RtcWrite:
            return kVfsRtcDateTimeBytes;
        case victorios::ipc::DriverOp::AudioIo:
            return (req.regs[0] == 1ULL) ? clampIpcDataBytes(req.regs[1]) : 0U;
        case victorios::ipc::DriverOp::GpuCtl:
            return sizeof(victorios::ipc::PlatformGpuRequest);
        default:
            return 0U;
        }
    }

    /// @brief Return the reply payload byte count for fixed-size zero-status `drv.elf` replies.
    /// @param dop Decoded outbound driver opcode.
    /// @return Fixed payload byte size, or zero when reply is register-only.
    static constexpr size_t classifyDriverZeroReplyDataBytes(victorios::ipc::DriverOp dop) noexcept
    {
        switch (dop) {
        case victorios::ipc::DriverOp::RtcRead:
            return kVfsRtcDateTimeBytes;
        case victorios::ipc::DriverOp::FbGetInfo:
            return kVfsFbInfoBytes;
        case victorios::ipc::DriverOp::RasGetReport:
            return sizeof(victorios::ipc::PlatformRasSnapshot);
        case victorios::ipc::DriverOp::AudioIo:
            return sizeof(victorios::ipc::PlatformAudioInfo);
        default:
            return 0U;
        }
    }

    /// @brief Return the reply payload byte count to save and replay for an outbound `drv.elf` call.
    /// @param opLabel Outbound driver request label.
    /// @param repReg0 First reply register returned by `drv.elf`.
    /// @return Clamped byte count inside `SharedIpcBuffer::data`.
    static constexpr size_t classifyDriverReplyDataBytes(uint64_t opLabel, int64_t repReg0) noexcept
    {
        const auto dop = static_cast<victorios::ipc::DriverOp>(opLabel);
        if (dop == victorios::ipc::DriverOp::GpuCtl) {
            return sizeof(victorios::ipc::PlatformGpuReply);
        }
        if ((dop == victorios::ipc::DriverOp::ConsoleRead) || (dop == victorios::ipc::DriverOp::InputRead)
            || (dop == victorios::ipc::DriverOp::RamdiskRead)) {
            return (repReg0 > 0LL) ? clampIpcDataBytes(static_cast<uint64_t>(repReg0)) : 0U;
        }
        return (repReg0 == 0LL) ? classifyDriverZeroReplyDataBytes(dop) : 0U;
    }

    /// @brief Return the request payload byte count to copy and hash for an outbound call.
    /// @param target Destination server (`Driver` or `Block`).
    /// @param req Outbound request message.
    /// @return Clamped byte count inside `SharedIpcBuffer::data`.
    static constexpr size_t classifyOutboundReqDataBytes(
        VfsOutboundTarget target, const victorios::abi::IpcMessage& req) noexcept
    {
        if (target == VfsOutboundTarget::Driver) {
            return classifyDriverReqDataBytes(req);
        }
        if (static_cast<victorios::ipc::BlkOp>(req.label) == victorios::ipc::BlkOp::WriteSectors) {
            return clampSectorBytes(req.regs[1]);
        }
        return 0U;
    }

    /// @brief Return the reply payload byte count to save and replay for an outbound call.
    /// @param target Destination server (`Driver` or `Block`).
    /// @param opLabel Outbound request label.
    /// @param repReg0 First reply register returned by the real server.
    /// @return Clamped byte count inside `SharedIpcBuffer::data`.
    static constexpr size_t classifyOutboundReplyDataBytes(
        VfsOutboundTarget target, uint64_t opLabel, int64_t repReg0) noexcept
    {
        if (target == VfsOutboundTarget::Driver) {
            return classifyDriverReplyDataBytes(opLabel, repReg0);
        }
        if ((static_cast<victorios::ipc::BlkOp>(opLabel) == victorios::ipc::BlkOp::ReadSectors) && (repReg0 > 0LL)) {
            return clampSectorBytes(static_cast<uint64_t>(repReg0));
        }
        return 0U;
    }

    /// @brief Compute a deterministic `VoteDigest` combining reply registers and selected buffer bytes.
    /// @param rep Completed IPC reply message from one replica.
    /// @param pathData Pointer to `SharedIpcBuffer::path` bytes, or null.
    /// @param bodyData Pointer to `SharedIpcBuffer::data` bytes, or null.
    /// @param spec Region selection produced by `classifyVfsReplyPayload()`.
    /// @param replicaId Physical replica slot index.
    /// @return Populated valid `VoteDigest`.
    static VoteDigest makeReplyDigest(const victorios::abi::IpcMessage& rep, const uint8_t* pathData,
        const uint8_t* bodyData, const VfsReplyPayloadSpec& spec, uint32_t replicaId) noexcept
    {
        VoteDigest digest {};
        digest.label = rep.label;
        for (size_t i = 0U; i < 4U; ++i) {
            digest.regs[i] = rep.regs[i];
        }
        uint32_t crc     = 0xFFFFFFFFU;
        bool hasAnyBytes = false;
        if (spec.hashPath && (pathData != nullptr)) {
            hasAnyBytes = true;
            for (size_t i = 0U; i < victorios::ipc::kIpcPathMax; ++i) {
                crc = victorios::mm::Crc32c::stepByte(crc, pathData[i]);
            }
        }
        if ((spec.dataBytes > 0U) && (bodyData != nullptr)) {
            hasAnyBytes      = true;
            const size_t cap = clampIpcDataBytes(spec.dataBytes);
            for (size_t i = 0U; i < cap; ++i) {
                crc = victorios::mm::Crc32c::stepByte(crc, bodyData[i]);
            }
        }
        digest.payloadCrc32c = hasAnyBytes ? ~crc : 0U;
        digest.replicaId     = replicaId;
        digest.valid         = true;
        return digest;
    }

    /// @brief Return true once on round `5` when synthetic `TMR` silent data corruption is armed.
    /// @param kind Active VFS fault-injection kind.
    /// @return True when the caller must corrupt voter index `1` before digest evaluation.
    constexpr bool shouldInjectSdc(VfsFaultInjectKind kind) noexcept
    {
        ++m_votedRounds;
        if ((kind == VfsFaultInjectKind::None) || m_sdcInjected) {
            return false;
        }
        if (m_votedRounds == 5ULL) {
            m_sdcInjected = true;
            return true;
        }
        return false;
    }

    /// @brief Quarantine a slot hit by an uncorrectable `EDAC` fault and promote a standby or Simplex survivor.
    /// @param slot Physical replica slot index.
    /// @return Bitmask containing the quarantined slot, or zero when already inactive.
    constexpr uint8_t quarantineSlotForEdac(uint8_t slot) noexcept
    {
        if ((slot >= m_replicaCount) || (m_states[slot] == VotedReplicaState::Quarantined)
            || (m_states[slot] == VotedReplicaState::Unused)) {
            return 0U;
        }
        const VotedReplicaState prev = m_states[slot];
        m_states[slot]               = VotedReplicaState::Quarantined;
        if ((prev == VotedReplicaState::ActiveVoter) || (prev == VotedReplicaState::SimplexSafe)) {
            const uint8_t standby = findFirstStandby();
            if (standby < m_replicaCount) {
                m_states[standby] = m_inSimplexMode ? VotedReplicaState::SimplexSafe : VotedReplicaState::ActiveVoter;
            } else if (!m_inSimplexMode && (countActiveVoters() < m_quorum) && m_simplexFallback) {
                promoteSimplexSurvivor();
            } else {
                // Remaining voters still meet quorum or Simplex fallback is disabled.
            }
        }
        return static_cast<uint8_t>(1U << static_cast<unsigned int>(slot));
    }

    /// @brief Synchronise proxy replica states after a quorum vote decision.
    /// @param decision Verdict returned by `RedundancyGroupTable::evaluateActiveVoteRound`.
    /// @param plan Active execution plan holding compact-to-physical voter slots.
    /// @param outQuarantineMask Output bitmask of newly quarantined physical slots.
    /// @param outPromotedMask Output bitmask of newly promoted physical slots.
    constexpr void applyVoteDecision(const VoteDecision& decision, const VotedIpcPlan& plan, uint8_t& outQuarantineMask,
        uint8_t& outPromotedMask) noexcept
    {
        outQuarantineMask = 0U;
        outPromotedMask   = 0U;
        if (decision.outcome == VoteOutcome::SimplexFallback) {
            const VoteMaskDelta delta = applySimplexVoteDecision(decision, plan);
            outQuarantineMask         = delta.quarantined;
            outPromotedMask           = delta.promoted;
            return;
        }
        if ((decision.outcome != VoteOutcome::Committed) && (decision.outcome != VoteOutcome::DivergedNoQuorum)) {
            return;
        }
        unsigned int qMask = 0U;
        unsigned int pMask = 0U;
        for (uint8_t k = 0U; (k < plan.voterCount) && (k < kMaxRedundancyReplicas); ++k) {
            if ((static_cast<unsigned int>(decision.dissentingMask) & (1U << static_cast<unsigned int>(k))) == 0U) {
                continue;
            }
            const uint8_t slot = plan.voterSlots[k];
            if ((slot >= m_replicaCount) || (m_states[slot] == VotedReplicaState::Quarantined)) {
                continue;
            }
            m_states[slot] = VotedReplicaState::Quarantined;
            qMask |= (1U << static_cast<unsigned int>(slot));
            const uint8_t standby = findFirstStandby();
            if (standby < m_replicaCount) {
                m_states[standby] = VotedReplicaState::ActiveVoter;
                pMask |= (1U << static_cast<unsigned int>(standby));
            }
        }
        outQuarantineMask = static_cast<uint8_t>(qMask);
        outPromotedMask   = static_cast<uint8_t>(pMask);
    }

    /// @brief Return the state of replica slot `slot`.
    /// @param slot Replica slot index.
    /// @return Current `VotedReplicaState`, or `Unused` when out of range.
    constexpr VotedReplicaState stateOf(uint8_t slot) const noexcept
    {
        return slot < kMaxRedundancyReplicas ? m_states[slot] : VotedReplicaState::Unused;
    }

    /// @brief Return total configured replica count (`V + S`).
    /// @return Configured replica count.
    constexpr uint8_t replicaCount() const noexcept
    {
        return m_replicaCount;
    }

    /// @brief Return true when the proxy supervises an active VFS ensemble.
    /// @return Active flag.
    constexpr bool isActive() const noexcept
    {
        return m_active;
    }

    /// @brief Return true when quorum collapse shifted the group into `SimplexSafe` mode.
    /// @return Simplex mode flag.
    constexpr bool inSimplexMode() const noexcept
    {
        return m_inSimplexMode;
    }

    /// @brief Return total rounds counted through `shouldInjectSdc()`.
    /// @return Cumulative round count.
    constexpr uint64_t votedRounds() const noexcept
    {
        return m_votedRounds;
    }

private:
    /// @brief Pair of slot bitmasks returned by `applySimplexVoteDecision()`.
    /// @satisfies VICTORIOS-REDUND-005-01
    struct VoteMaskDelta {
        /// @brief Newly quarantined physical replica slot bitmask.
        uint8_t quarantined { 0U };
        /// @brief Newly promoted physical replica slot bitmask.
        uint8_t promoted { 0U };
    };

    /// @brief Clamp a raw byte length to `kIpcDataMax`.
    /// @param raw Unclamped byte count.
    /// @return Clamped byte count.
    static constexpr size_t clampIpcDataBytes(uint64_t raw) noexcept
    {
        return raw < victorios::ipc::kIpcDataMax ? static_cast<size_t>(raw) : victorios::ipc::kIpcDataMax;
    }

    /// @brief Convert a sector count to bytes clamped to `kIpcDataMax` without overflow.
    /// @param sectors Requested 512-byte sector count.
    /// @return Clamped byte count.
    static constexpr size_t clampSectorBytes(uint64_t sectors) noexcept
    {
        constexpr uint64_t kMaxSectors = victorios::ipc::kIpcDataMax / kVfsBlkSectorBytes;
        return sectors > kMaxSectors ? static_cast<size_t>(kMaxSectors * kVfsBlkSectorBytes)
                                     : static_cast<size_t>(sectors * kVfsBlkSectorBytes);
    }

    /// @brief Apply `SimplexFallback` cleanly for `S = 0`, `S = 1`, and `S = 2`.
    /// @param decision Completed `SimplexFallback` decision.
    /// @param plan Active execution plan holding compact-to-physical voter slots.
    /// @return Quarantined and promoted physical slot bitmasks.
    constexpr VoteMaskDelta applySimplexVoteDecision(const VoteDecision& decision, const VotedIpcPlan& plan) noexcept
    {
        VoteMaskDelta delta {};
        const uint8_t standby  = findFirstStandby();
        const uint8_t keepSlot = ((standby >= m_replicaCount) && (decision.winningIndex < plan.voterCount))
            ? plan.voterSlots[decision.winningIndex]
            : m_replicaCount;
        unsigned int qMask     = 0U;
        for (uint8_t k = 0U; (k < plan.voterCount) && (k < kMaxRedundancyReplicas); ++k) {
            if ((static_cast<unsigned int>(decision.dissentingMask) & (1U << static_cast<unsigned int>(k))) == 0U) {
                continue;
            }
            const uint8_t slot = plan.voterSlots[k];
            if ((slot >= m_replicaCount) || (slot == keepSlot) || (m_states[slot] == VotedReplicaState::Quarantined)) {
                continue;
            }
            m_states[slot] = VotedReplicaState::Quarantined;
            qMask |= (1U << static_cast<unsigned int>(slot));
        }
        delta.quarantined = static_cast<uint8_t>(qMask);
        if (standby < m_replicaCount) {
            m_states[standby] = VotedReplicaState::SimplexSafe;
            m_inSimplexMode   = true;
            delta.promoted    = static_cast<uint8_t>(1U << static_cast<unsigned int>(standby));
        } else if (keepSlot < m_replicaCount) {
            m_states[keepSlot] = VotedReplicaState::SimplexSafe;
            m_inSimplexMode    = true;
        } else {
            // No surviving replica remains available.
        }
        return delta;
    }

    /// @brief Count currently active voting replicas tracked by this proxy.
    /// @return Active voter count.
    constexpr uint8_t countActiveVoters() const noexcept
    {
        uint8_t count = 0U;
        for (uint8_t i = 0U; i < m_replicaCount; ++i)
            if (m_states[i] == VotedReplicaState::ActiveVoter)
                ++count;
        return count;
    }

    /// @brief Locate the first `HotStandby` slot index, or `m_replicaCount` when none remain.
    /// @return Standby slot index.
    constexpr uint8_t findFirstStandby() const noexcept
    {
        for (uint8_t i = 0U; i < m_replicaCount; ++i)
            if (m_states[i] == VotedReplicaState::HotStandby)
                return i;
        return m_replicaCount;
    }

    /// @brief Transition the first surviving `ActiveVoter` into sole `SimplexSafe` ownership.
    constexpr void promoteSimplexSurvivor() noexcept
    {
        for (uint8_t i = 0U; i < m_replicaCount; ++i) {
            if (m_states[i] == VotedReplicaState::ActiveVoter) {
                m_states[i]     = VotedReplicaState::SimplexSafe;
                m_inSimplexMode = true;
                return;
            }
        }
    }

    /// @brief Logical service identifier supervised by this proxy.
    uint32_t m_serviceId { 0U };
    /// @brief Configured active voter count `V`.
    uint8_t m_voters { 0U };
    /// @brief Configured strict-majority quorum threshold `K`.
    uint8_t m_quorum { 0U };
    /// @brief Configured hot-standby count `S`.
    uint8_t m_standbys { 0U };
    /// @brief Configured total replica count (`V + S`).
    uint8_t m_replicaCount { 0U };
    /// @brief True when Simplex degradation is enabled by policy.
    bool m_simplexFallback { false };
    /// @brief True once quorum collapse activated `SimplexSafe` mode.
    bool m_inSimplexMode { false };
    /// @brief True when configured for a live multi-replica ensemble.
    bool m_active { false };
    /// @brief True once synthetic one-shot silent data corruption injection fired.
    bool m_sdcInjected { false };
    /// @brief Monotonic count of rounds observed by `shouldInjectSdc()`.
    uint64_t m_votedRounds { 0ULL };
    /// @brief Per-slot replica states indexed by physical replica slot.
    VotedReplicaState m_states[kMaxRedundancyReplicas] {};
};

} // namespace victorios::sys
