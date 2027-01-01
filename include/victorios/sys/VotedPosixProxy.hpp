#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/mm/EdacCodecs.hpp"
#include "victorios/sys/VotedVfsProxy.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Maximum replicas hosted inside the Active-Standby `posix.elf` group (`slot 0` and `slot 1`).
inline constexpr uint8_t kMaxPosixReplicas = 2U;

/// @brief Maximum bytes captured for one replayed kernel syscall output buffer.
inline constexpr size_t kMaxPosixSyscallDataBytes = 512U;

/// @brief Invalid replica slot sentinel for `VotedPosixProxy`.
inline constexpr uint8_t kInvalidPosixReplicaSlot = 0xFFU;

/// @brief Target server receiving an intercepted outbound `IPC` call from `posix.elf`.
/// @satisfies VICTORIOS-REDUND-007-01
enum class PosixOutboundTarget : uint8_t {
    /// @brief Outbound call directed to `vfs.elf` (capability slot `2`).
    Vfs = 1U,
    /// @brief Outbound call directed to `net.elf` (capability slot `5`).
    Net = 2U,
    /// @brief Outbound call directed to `init.elf` (capability slot `7`).
    Init = 3U
};

/// @brief Captured outbound `vfs`, `net`, or `init` `IPC` record replayed by standby `posix.elf`.
/// @satisfies VICTORIOS-REDUND-007-01
struct PosixOutboundCallRecord {
    /// @brief Original outbound request label.
    uint64_t label { 0ULL };
    /// @brief Original outbound request register arguments `regs[0..3]`.
    uint64_t reqRegs[4] {};
    /// @brief Captured kernel return code from the real downstream server.
    int64_t replyRc { 0LL };
    /// @brief Captured reply message label.
    uint64_t replyLabel { 0ULL };
    /// @brief Captured reply register arguments `regs[0..3]`.
    uint64_t replyRegs[4] {};
    /// @brief `CRC32C` digest of outbound request buffer bytes (`0` when empty).
    uint32_t reqDataCrc { 0U };
    /// @brief External `SharedIpcBuffer` pool slot index, or `-1` when omitted.
    int16_t dataSlot { static_cast<int16_t>(-1) };
    /// @brief Target downstream server identifier.
    uint8_t target { 0U };
    /// @brief True when a full `SharedIpcBuffer` snapshot is stored in `dataSlot`.
    bool hasReplyBuf { false };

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
        reqDataCrc  = 0U;
        dataSlot    = static_cast<int16_t>(-1);
        target      = 0U;
        hasReplyBuf = false;
    }
};

/// @brief Inputs captured by the leader when logging one outbound `posix.elf` `IPC` call.
/// @satisfies VICTORIOS-REDUND-007-01
struct PosixOutboundRecordSpec {
    /// @brief Downstream server target (`Vfs`, `Net`, or `Init`).
    PosixOutboundTarget target { PosixOutboundTarget::Vfs };
    /// @brief Outbound request message.
    victorios::abi::IpcMessage req {};
    /// @brief `CRC32C` digest of request buffer payload bytes.
    uint32_t reqDataCrc { 0U };
    /// @brief Kernel return code from calling the real downstream server.
    int64_t replyRc { 0LL };
    /// @brief Reply message returned by the real downstream server.
    victorios::abi::IpcMessage reply {};
    /// @brief True when saving a full `SharedIpcBuffer` snapshot.
    bool saveReplyBuf { false };
};

/// @brief Replayed outbound `IPC` outcome returned to the standby `posix.elf` replica.
/// @satisfies VICTORIOS-REDUND-007-01
struct PosixOutboundReplayResult {
    /// @brief Replayed kernel return code.
    int64_t replyRc { 0LL };
    /// @brief Replayed `IPC` reply message (`transferCapSlot` always cleared).
    victorios::abi::IpcMessage reply {};
    /// @brief External buffer slot index, or `-1` when no snapshot was saved.
    int16_t dataSlot { static_cast<int16_t>(-1) };
    /// @brief True when `dataSlot` holds a saved `SharedIpcBuffer` snapshot.
    bool hasReplyBuf { false };

    /// @brief Reset every field explicitly.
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
        hasReplyBuf           = false;
    }
};

/// @brief Bounded per-round outbound `IPC` replay log ensuring exactly-once side effects for `posix.elf`.
/// @tparam MaxEntries Maximum outbound `IPC` calls captured in one round.
/// @tparam MaxDataSlots Maximum `SharedIpcBuffer` snapshots stored in the companion kernel pool.
/// @satisfies VICTORIOS-REDUND-007-01
template <size_t MaxEntries = 128U, size_t MaxDataSlots = 16U> class PosixOutboundReplayLog {
public:
    /// @brief Construct an empty outbound replay log.
    constexpr PosixOutboundReplayLog() noexcept = default;

    /// @brief Reset all recorded entries and replay cursor for a new round.
    constexpr void reset() noexcept
    {
        m_count        = 0U;
        m_replayCursor = 0U;
        m_dataUsed     = 0U;
        m_overflowed   = false;
    }

    /// @brief Return total recorded outbound calls in the current round.
    /// @return Recorded outbound call count.
    constexpr size_t count() const noexcept
    {
        return m_count;
    }

    /// @brief Return current replay cursor position.
    /// @return Replay cursor index.
    constexpr size_t replayCursor() const noexcept
    {
        return m_replayCursor;
    }

    /// @brief Return true when the round overflowed entry or buffer pool limits.
    /// @return Overflow status flag.
    constexpr bool overflowed() const noexcept
    {
        return m_overflowed;
    }

    /// @brief Append one leader outbound call and allocate a requested buffer slot.
    /// @param spec Captured call metadata and reply message.
    /// @param outDataSlot Allocated pool slot index, or `-1` when omitted or exhausted.
    /// @return True when recorded within capacity bounds.
    constexpr bool recordCall(const PosixOutboundRecordSpec& spec, int16_t& outDataSlot) noexcept
    {
        outDataSlot = static_cast<int16_t>(-1);
        if (m_count >= MaxEntries) {
            m_overflowed = true;
            return false;
        }
        int16_t slot = static_cast<int16_t>(-1);
        if (spec.saveReplyBuf) {
            if (m_dataUsed >= MaxDataSlots) {
                m_overflowed = true;
                return false;
            }
            slot = static_cast<int16_t>(m_dataUsed++);
        }
        PosixOutboundCallRecord& rec = m_entries[m_count++];
        rec.clear();
        rec.target      = static_cast<uint8_t>(spec.target);
        rec.label       = spec.req.label;
        rec.reqDataCrc  = spec.reqDataCrc;
        rec.replyRc     = spec.replyRc;
        rec.replyLabel  = spec.reply.label;
        rec.dataSlot    = slot;
        rec.hasReplyBuf = (slot >= 0);
        for (size_t i = 0U; i < 4U; ++i) {
            rec.reqRegs[i]   = spec.req.regs[i];
            rec.replyRegs[i] = spec.reply.regs[i];
        }
        outDataSlot = slot;
        return true;
    }

    /// @brief Match and consume the next recorded outbound call for the standby replica.
    /// @param target Expected downstream target.
    /// @param req Standby outbound request message.
    /// @param reqDataCrc `CRC32C` digest of standby request buffer payload bytes.
    /// @param outResult Output replayed reply message and buffer slot descriptor.
    /// @return True when the recorded entry matches strictly.
    constexpr bool matchReplay(PosixOutboundTarget target, const victorios::abi::IpcMessage& req, uint32_t reqDataCrc,
        PosixOutboundReplayResult& outResult) noexcept
    {
        outResult.clear();
        if (m_overflowed || (m_replayCursor >= m_count)) {
            return false;
        }
        const PosixOutboundCallRecord& rec = m_entries[m_replayCursor];
        if ((rec.target != static_cast<uint8_t>(target)) || (rec.label != req.label)
            || (rec.reqDataCrc != reqDataCrc)) {
            return false;
        }
        for (size_t i = 0U; i < 4U; ++i) {
            if (rec.reqRegs[i] != req.regs[i]) {
                return false;
            }
        }
        ++m_replayCursor;
        outResult.replyRc     = rec.replyRc;
        outResult.reply.label = rec.replyLabel;
        for (size_t i = 0U; i < 4U; ++i) {
            outResult.reply.regs[i] = rec.replyRegs[i];
        }
        outResult.dataSlot    = rec.dataSlot;
        outResult.hasReplyBuf = rec.hasReplyBuf;
        return true;
    }

private:
    /// @brief Fixed storage of captured outbound call records.
    PosixOutboundCallRecord m_entries[MaxEntries] {};
    /// @brief Number of valid records written by the leader.
    size_t m_count { 0U };
    /// @brief Next record index consumed by the standby replica.
    size_t m_replayCursor { 0U };
    /// @brief Number of companion buffer pool slots consumed in this round.
    size_t m_dataUsed { 0U };
    /// @brief True once any capacity bound overflowed in this round.
    bool m_overflowed { false };
};

/// @brief Captured syscall identity and discriminating arguments `arg0..arg3` for replay matching.
/// @satisfies VICTORIOS-REDUND-007-01
struct PosixSyscallArgs {
    /// @brief Syscall number identifier.
    uint64_t syscallNumber { 0ULL };
    /// @brief First syscall argument discriminator (`arg0`).
    uint64_t arg0 { 0ULL };
    /// @brief Second syscall argument discriminator (`arg1`).
    uint64_t arg1 { 0ULL };
    /// @brief Third syscall argument discriminator (`arg2`).
    uint64_t arg2 { 0ULL };
    /// @brief Fourth syscall argument discriminator (`arg3`).
    uint64_t arg3 { 0ULL };
};

/// @brief Captured side-effecting or non-deterministic kernel syscall replayed by standby `posix.elf`.
/// @satisfies VICTORIOS-REDUND-007-01
struct PosixSyscallRecord {
    /// @brief Syscall number identifier.
    uint64_t syscallNumber { 0ULL };
    /// @brief First syscall argument discriminator (`arg0`).
    uint64_t arg0 { 0ULL };
    /// @brief Second syscall argument discriminator (`arg1`).
    uint64_t arg1 { 0ULL };
    /// @brief Third syscall argument discriminator (`arg2`).
    uint64_t arg2 { 0ULL };
    /// @brief Fourth syscall argument discriminator (`arg3`).
    uint64_t arg3 { 0ULL };
    /// @brief Recorded signed kernel return value.
    int64_t retVal { 0LL };
    /// @brief Companion byte-pool slot index, or `-1` when no out-buffer bytes were saved.
    int16_t dataSlot { static_cast<int16_t>(-1) };
    /// @brief Valid byte count stored in `dataSlot`.
    uint16_t dataLen { 0U };

    /// @brief Reset every field explicitly.
    constexpr void clear() noexcept
    {
        syscallNumber = 0ULL;
        arg0          = 0ULL;
        arg1          = 0ULL;
        arg2          = 0ULL;
        arg3          = 0ULL;
        retVal        = 0LL;
        dataSlot      = static_cast<int16_t>(-1);
        dataLen       = 0U;
    }
};

/// @brief Bounded per-round kernel syscall replay log keeping leader and standby `posix.elf` deterministic.
/// @tparam MaxEntries Maximum intercepted syscalls recorded in one round.
/// @tparam MaxDataSlots Maximum out-buffer byte slots allocated in the companion kernel pool.
/// @satisfies VICTORIOS-REDUND-007-01
template <size_t MaxEntries = 64U, size_t MaxDataSlots = 32U> class PosixSyscallReplayLog {
public:
    /// @brief Construct an empty syscall replay log.
    constexpr PosixSyscallReplayLog() noexcept = default;

    /// @brief Reset all recorded syscalls and replay cursor for a new round.
    constexpr void reset() noexcept
    {
        m_count        = 0U;
        m_replayCursor = 0U;
        m_dataUsed     = 0U;
        m_overflowed   = false;
    }

    /// @brief Return total recorded syscalls in the current round.
    /// @return Recorded syscall count.
    constexpr size_t count() const noexcept
    {
        return m_count;
    }

    /// @brief Return current replay cursor position.
    /// @return Replay cursor index.
    constexpr size_t replayCursor() const noexcept
    {
        return m_replayCursor;
    }

    /// @brief Return true when entry or out-buffer capacity overflowed.
    /// @return Overflow status flag.
    constexpr bool overflowed() const noexcept
    {
        return m_overflowed;
    }

    /// @brief Record one leader syscall outcome and optionally allocate an out-buffer slot.
    /// @param args Syscall identifier and discriminating arguments `arg0..arg3`.
    /// @param retVal Signed return value produced by the kernel handler.
    /// @param dataLen Number of out-buffer bytes to store (`<= kMaxPosixSyscallDataBytes`).
    /// @param outDataSlot Allocated companion pool slot index, or `-1`.
    /// @return True when stored cleanly within bounds.
    constexpr bool record(const PosixSyscallArgs& args, int64_t retVal, size_t dataLen, int16_t& outDataSlot) noexcept
    {
        outDataSlot = static_cast<int16_t>(-1);
        if ((m_count >= MaxEntries) || (dataLen > kMaxPosixSyscallDataBytes)) {
            m_overflowed = true;
            return false;
        }
        int16_t slot = static_cast<int16_t>(-1);
        if (dataLen > 0U) {
            if (m_dataUsed >= MaxDataSlots) {
                m_overflowed = true;
                return false;
            }
            slot = static_cast<int16_t>(m_dataUsed++);
        }
        PosixSyscallRecord& rec = m_entries[m_count++];
        rec.clear();
        rec.syscallNumber = args.syscallNumber;
        rec.arg0          = args.arg0;
        rec.arg1          = args.arg1;
        rec.arg2          = args.arg2;
        rec.arg3          = args.arg3;
        rec.retVal        = retVal;
        rec.dataSlot      = slot;
        rec.dataLen       = static_cast<uint16_t>(dataLen);
        outDataSlot       = slot;
        return true;
    }

    /// @brief Match and consume the next recorded syscall for the standby replica.
    /// @param args Expected syscall identifier and discriminating arguments `arg0..arg3`.
    /// @param outRec Output matched record containing `retVal`, `dataSlot`, and `dataLen`.
    /// @return True when the next recorded syscall matches strictly.
    constexpr bool matchReplay(const PosixSyscallArgs& args, PosixSyscallRecord& outRec) noexcept
    {
        outRec.clear();
        if (m_overflowed || (m_replayCursor >= m_count)) {
            return false;
        }
        const PosixSyscallRecord& rec = m_entries[m_replayCursor];
        if ((rec.syscallNumber != args.syscallNumber) || (rec.arg0 != args.arg0) || (rec.arg1 != args.arg1)
            || (rec.arg2 != args.arg2) || (rec.arg3 != args.arg3)) {
            return false;
        }
        ++m_replayCursor;
        outRec = rec;
        return true;
    }

private:
    /// @brief Fixed storage of captured syscall outcomes.
    PosixSyscallRecord m_entries[MaxEntries] {};
    /// @brief Number of valid records written by the leader.
    size_t m_count { 0U };
    /// @brief Next record index consumed by the standby replica.
    size_t m_replayCursor { 0U };
    /// @brief Number of companion out-buffer slots consumed in this round.
    size_t m_dataUsed { 0U };
    /// @brief True once any capacity bound overflowed.
    bool m_overflowed { false };
};

/// @brief Lifecycle state for one Active-Standby `posix.elf` replica slot (`0` or `1`).
/// @satisfies VICTORIOS-REDUND-007-01
enum class PosixReplicaState : uint8_t {
    /// @brief Slot is not provisioned.
    Unused = 0U,
    /// @brief Active primary leader executing real side effects.
    ActiveLeader = 1U,
    /// @brief Synchronised hot standby replaying leader side effects.
    HotStandby = 2U,
    /// @brief Permanently quarantined after `EDAC UE`, crash, or divergence.
    Quarantined = 3U
};

/// @brief Pure freestanding Active-Standby `(1, 1, 1)` state machine for `posix.elf`.
/// @satisfies VICTORIOS-REDUND-007-01
class VotedPosixProxy {
public:
    /// @brief Construct an unconfigured `VotedPosixProxy`.
    constexpr VotedPosixProxy() noexcept = default;

    /// @brief Reset all replica slots and telemetry counters.
    constexpr void reset() noexcept
    {
        for (uint8_t s = 0U; s < kMaxPosixReplicas; ++s) {
            m_states[s] = PosixReplicaState::Unused;
        }
        m_serviceId       = 0U;
        m_simplexFallback = false;
        m_rounds          = 0ULL;
        m_failovers       = 0ULL;
        m_divergences     = 0ULL;
        m_configured      = false;
    }

    /// @brief Configure Active-Standby `(1, 1, 1)` replication for `posix.elf`.
    /// @param serviceId Logical service ID (`5` for `posix.elf`).
    /// @param voters Configured voter count (must be `1`).
    /// @param quorum Configured quorum count (must be `1`).
    /// @param standbys Configured standby count (must be `>= 1`).
    /// @param simplexFallback True when a surviving leader continues alone after failover.
    /// @return True when configuration is valid and armed.
    constexpr bool configure(
        uint32_t serviceId, uint8_t voters, uint8_t quorum, uint8_t standbys, bool simplexFallback) noexcept
    {
        reset();
        if ((serviceId == 0U) || (voters != 1U) || (quorum != 1U) || (standbys < 1U)) {
            return false;
        }
        m_serviceId       = serviceId;
        m_simplexFallback = simplexFallback;
        m_states[0]       = PosixReplicaState::ActiveLeader;
        m_states[1]       = PosixReplicaState::HotStandby;
        m_configured      = true;
        return true;
    }

    /// @brief Return the current state of replica slot `slot`.
    /// @param slot Replica slot index (`0` or `1`).
    /// @return Slot lifecycle state.
    constexpr PosixReplicaState stateOf(uint8_t slot) const noexcept
    {
        return slot < kMaxPosixReplicas ? m_states[slot] : PosixReplicaState::Unused;
    }

    /// @brief Return the current active leader slot index, or `kInvalidPosixReplicaSlot`.
    /// @return Active leader slot index.
    constexpr uint8_t leaderSlot() const noexcept
    {
        for (uint8_t s = 0U; s < kMaxPosixReplicas; ++s) {
            if (m_states[s] == PosixReplicaState::ActiveLeader) {
                return s;
            }
        }
        return kInvalidPosixReplicaSlot;
    }

    /// @brief Return the current hot-standby slot index, or `kInvalidPosixReplicaSlot`.
    /// @return Hot-standby slot index.
    constexpr uint8_t standbySlot() const noexcept
    {
        for (uint8_t s = 0U; s < kMaxPosixReplicas; ++s) {
            if (m_states[s] == PosixReplicaState::HotStandby) {
                return s;
            }
        }
        return kInvalidPosixReplicaSlot;
    }

    /// @brief Return the count of non-quarantined active/standby replicas (`0..2`).
    /// @return Live replica count.
    constexpr uint8_t activeReplicaCount() const noexcept
    {
        uint8_t count = 0U;
        for (uint8_t s = 0U; s < kMaxPosixReplicas; ++s) {
            if ((m_states[s] == PosixReplicaState::ActiveLeader) || (m_states[s] == PosixReplicaState::HotStandby)) {
                ++count;
            }
        }
        return count;
    }

    /// @brief Quarantine `slot`, promoting the surviving standby when the leader fails.
    /// @param slot Replica slot index (`0` or `1`).
    /// @param outPromoted Set true when a hot standby promoted to `ActiveLeader`.
    /// @return True when `slot` transitioned into `Quarantined`.
    constexpr bool quarantineSlot(uint8_t slot, bool& outPromoted) noexcept
    {
        outPromoted = false;
        if (!m_configured || (slot >= kMaxPosixReplicas) || (m_states[slot] == PosixReplicaState::Unused)
            || (m_states[slot] == PosixReplicaState::Quarantined)) {
            return false;
        }
        const bool wasLeader = (m_states[slot] == PosixReplicaState::ActiveLeader);
        m_states[slot]       = PosixReplicaState::Quarantined;
        if (wasLeader) {
            const uint8_t other = static_cast<uint8_t>(1U - slot);
            if (m_states[other] == PosixReplicaState::HotStandby) {
                m_states[other] = PosixReplicaState::ActiveLeader;
                ++m_failovers;
                outPromoted = true;
            }
        }
        return true;
    }

    /// @brief Record one completed synchronous round.
    constexpr void recordRoundCompleted() noexcept
    {
        ++m_rounds;
    }

    /// @brief Record one standby reply divergence event.
    constexpr void recordDivergence() noexcept
    {
        ++m_divergences;
    }

    /// @brief Return completed synchronous round count.
    /// @return Completed round count.
    constexpr uint64_t completedRounds() const noexcept
    {
        return m_rounds;
    }

    /// @brief Return total leader-to-standby promotion count.
    /// @return Promotion counter.
    constexpr uint64_t failovers() const noexcept
    {
        return m_failovers;
    }

    /// @brief Return total detected standby divergence count.
    /// @return Divergence counter.
    constexpr uint64_t divergences() const noexcept
    {
        return m_divergences;
    }

    /// @brief Return true when simplex continuation is permitted after quarantine.
    /// @return Simplex fallback permission flag.
    constexpr bool allowsSimplexFallback() const noexcept
    {
        return m_simplexFallback;
    }

    /// @brief Return true when a sender badge maps to the 128-slot `M6` client buffer pool.
    /// @param badge Sender capability badge.
    /// @return True when the caller is a pooled Milestone 6 client.
    static constexpr bool isPooledClientBadge(uint64_t badge) noexcept
    {
        return (badge >= 0x100ULL) && (badge < (0x100ULL + 128ULL));
    }

    /// @brief Classify active `SharedIpcBuffer` regions for an incoming `PosixOp` request.
    /// @param req Incoming `PosixOp` request message.
    /// @param isM6Caller True when the sender uses a pooled Milestone 6 badge.
    /// @return Minimal `IpcBufSlice` covering all request bytes read by `posix.elf`.
    static constexpr IpcBufSlice classifyPosixReqSlice(const victorios::abi::IpcMessage& req, bool isM6Caller) noexcept
    {
        using victorios::ipc::PosixOp;
        const PosixOp op = static_cast<PosixOp>(req.label);
        constexpr PosixOp kEmptyReq[] { PosixOp::GetPid, PosixOp::GetPpid, PosixOp::GetCreds, PosixOp::Close,
            PosixOp::Dup, PosixOp::Dup2, PosixOp::Pipe, PosixOp::Lseek, PosixOp::Fcntl, PosixOp::Isatty, PosixOp::Fstat,
            PosixOp::Read, PosixOp::Pread, PosixOp::Fchdir, PosixOp::Fchmod, PosixOp::Fchown, PosixOp::Fsync,
            PosixOp::Fork, PosixOp::WaitPid, PosixOp::Kill, PosixOp::ExitProc, PosixOp::RegisterTid,
            PosixOp::ReportReaped, PosixOp::Umask, PosixOp::SetCreds, PosixOp::PollFd, PosixOp::Socket, PosixOp::Listen,
            PosixOp::Accept, PosixOp::SockRecv, PosixOp::SockShutdown, PosixOp::SockName, PosixOp::PeerName,
            PosixOp::SocketPair, PosixOp::Sync, PosixOp::GetCwd, PosixOp::GetFdPath, PosixOp::GetHostname,
            PosixOp::MqClose, PosixOp::SemClose, PosixOp::PosixSemCtl, PosixOp::MqNotify, PosixOp::MqWaiter,
            PosixOp::SigQueueVal, PosixOp::SetNoCldWait, PosixOp::SetWallClock, PosixOp::PollEpochMap,
            PosixOp::FbGetMapCap, PosixOp::Shutdown };
        if (isPosixOpIn(op, kEmptyReq))
            return IpcBufSlice {};
        constexpr PosixOp kPathReq[] { PosixOp::Open, PosixOp::Stat, PosixOp::Lstat, PosixOp::Mkdir, PosixOp::Unlink,
            PosixOp::Rmdir, PosixOp::Chdir, PosixOp::Readlink, PosixOp::Chmod, PosixOp::Chown, PosixOp::Mkfifo,
            PosixOp::Chroot, PosixOp::Bind, PosixOp::Connect, PosixOp::SetHostname, PosixOp::ShmOpen,
            PosixOp::ShmUnlink, PosixOp::MqUnlink, PosixOp::SemUnlink, PosixOp::Umount };
        if (isPosixOpIn(op, kPathReq))
            return IpcBufSlice { true, false, 0U };
        if ((op == PosixOp::Write) || (op == PosixOp::Pwrite))
            return IpcBufSlice { false, false, isM6Caller ? clampData(req.regs[2]) : victorios::ipc::kIpcDataMax };
        if (op == PosixOp::SockSend) {
            return IpcBufSlice { isM6Caller ? (req.regs[3] != 0ULL) : true, false,
                isM6Caller ? clampData(req.regs[2]) : victorios::ipc::kIpcDataMax };
        }
        return IpcBufSlice { true, false, victorios::ipc::kIpcDataMax };
    }

    /// @brief Classify active `SharedIpcBuffer` regions for a completed `PosixOp` reply.
    /// @param req Original `PosixOp` request message.
    /// @param rep Completed `PosixOp` reply message.
    /// @param isM6Caller True when the sender uses a pooled Milestone 6 badge.
    /// @return Minimal `IpcBufSlice` covering all reply bytes written by `posix.elf`.
    static constexpr IpcBufSlice classifyPosixReplySlice(
        const victorios::abi::IpcMessage& req, const victorios::abi::IpcMessage& rep, bool isM6Caller) noexcept
    {
        using victorios::ipc::PosixOp;
        const PosixOp op = static_cast<PosixOp>(req.label);
        if ((op == PosixOp::GetCreds) && isM6Caller && (req.regs[1] == 1ULL))
            return IpcBufSlice {};
        constexpr PosixOp kEmptyRep[] { PosixOp::GetPid, PosixOp::GetPpid, PosixOp::Open, PosixOp::Close,
            PosixOp::Write, PosixOp::Pwrite, PosixOp::Lseek, PosixOp::Dup, PosixOp::Dup2, PosixOp::Pipe, PosixOp::Fcntl,
            PosixOp::Isatty, PosixOp::Mkdir, PosixOp::Unlink, PosixOp::Rmdir, PosixOp::Chdir, PosixOp::Fchdir,
            PosixOp::Chmod, PosixOp::Fchmod, PosixOp::Chown, PosixOp::Fchown, PosixOp::Fsync, PosixOp::Sync,
            PosixOp::Fork, PosixOp::WaitPid, PosixOp::Kill, PosixOp::ExitProc, PosixOp::RegisterTid,
            PosixOp::ReportReaped, PosixOp::Umask, PosixOp::SetCreds, PosixOp::PollFd, PosixOp::Socket, PosixOp::Listen,
            PosixOp::Connect, PosixOp::SockSend, PosixOp::SockShutdown, PosixOp::SocketPair, PosixOp::SetHostname,
            PosixOp::Chroot, PosixOp::ShmOpen, PosixOp::ShmUnlink, PosixOp::MqClose, PosixOp::MqUnlink,
            PosixOp::SemClose, PosixOp::SemUnlink, PosixOp::PosixSemCtl, PosixOp::MqNotify, PosixOp::MqWaiter,
            PosixOp::SigQueueVal, PosixOp::SetNoCldWait, PosixOp::SetWallClock, PosixOp::PollEpochMap,
            PosixOp::FbGetMapCap, PosixOp::Umount, PosixOp::Shutdown };
        if (isPosixOpIn(op, kEmptyRep))
            return IpcBufSlice {};
        return classifyPosixPathReply(op, rep.regs[0]);
    }

    /// @brief Classify active `SharedIpcBuffer` regions for an outbound `posix.elf` request.
    /// @param target Downstream target (`Vfs`, `Net`, or `Init`).
    /// @param req Outbound request message.
    /// @return Minimal `IpcBufSlice` covering request bytes read by the downstream server.
    static constexpr IpcBufSlice classifyOutboundReqSlice(
        PosixOutboundTarget target, const victorios::abi::IpcMessage& req) noexcept
    {
        if (target == PosixOutboundTarget::Vfs)
            return VotedVfsProxy::classifyVfsReqSlice(req);
        if (target == PosixOutboundTarget::Net)
            return VotedIpcProxy::classifyNetReqSlice(req);
        return IpcBufSlice {};
    }

    /// @brief Classify active `SharedIpcBuffer` regions for an outbound `posix.elf` reply.
    /// @param target Downstream target (`Vfs`, `Net`, or `Init`).
    /// @param opLabel Original outbound opcode label.
    /// @param repReg0 First reply register (`rep.regs[0]`).
    /// @return Minimal `IpcBufSlice` covering reply bytes written by the downstream server.
    static constexpr IpcBufSlice classifyOutboundReplySlice(
        PosixOutboundTarget target, uint64_t opLabel, int64_t repReg0) noexcept
    {
        if (target == PosixOutboundTarget::Vfs)
            return VotedVfsProxy::classifyVfsReplySlice(opLabel, repReg0);
        if (target == PosixOutboundTarget::Net)
            return VotedIpcProxy::classifyNetReplySlice(opLabel, repReg0);
        return IpcBufSlice {};
    }

    /// @brief Compute a deterministic `CRC32C` digest over reply registers and client buffer digest.
    /// @param reply Outgoing `IPC` reply message.
    /// @param bufCrc `CRC32C` digest of reply payload bytes inside `clientBuf`.
    /// @return 32-bit digest comparing leader and standby outcomes.
    static uint32_t computeReplyDigest(const victorios::abi::IpcMessage& reply, uint32_t bufCrc) noexcept
    {
        uint64_t words[6] { reply.label, reply.regs[0], reply.regs[1], reply.regs[2], reply.regs[3],
            static_cast<uint64_t>(bufCrc) };
        return victorios::mm::Crc32c::compute(
            __builtin_bit_cast(const uint8_t*, static_cast<const uint64_t*>(words)), sizeof(words));
    }

private:
    /// @brief Clamp a raw byte length to `kIpcDataMax`.
    /// @param raw Unclamped byte count.
    /// @return Clamped byte count.
    static constexpr size_t clampData(uint64_t raw) noexcept
    {
        return raw < victorios::ipc::kIpcDataMax ? static_cast<size_t>(raw) : victorios::ipc::kIpcDataMax;
    }

    /// @brief Return true when `op` appears in a fixed `PosixOp` table.
    /// @tparam N Table element count.
    /// @param op Candidate opcode.
    /// @param table Fixed list of matching opcodes.
    /// @return True when matched.
    template <size_t N>
    static constexpr bool isPosixOpIn(victorios::ipc::PosixOp op, const victorios::ipc::PosixOp (&table)[N]) noexcept
    {
        for (size_t i = 0U; i < N; ++i) {
            if (table[i] == op)
                return true;
        }
        return false;
    }

    /// @brief Classify data-bearing, path-bearing, or unknown `PosixOp` replies.
    /// @param op Decoded `PosixOp` opcode.
    /// @param reg0 Raw first reply register.
    /// @return Minimal `IpcBufSlice` covering reply bytes written by `posix.elf`.
    static constexpr IpcBufSlice classifyPosixPathReply(victorios::ipc::PosixOp op, uint64_t reg0) noexcept
    {
        using victorios::ipc::PosixOp;
        const int64_t rc0 = static_cast<int64_t>(reg0);
        constexpr PosixOp kStatRep[] { PosixOp::Stat, PosixOp::Lstat, PosixOp::Fstat };
        if (isPosixOpIn(op, kStatRep))
            return IpcBufSlice { false, false, (rc0 == 0LL) ? sizeof(victorios::ipc::StatExtMeta) : 0U };
        constexpr PosixOp kReadRep[] { PosixOp::Read, PosixOp::Pread, PosixOp::Readlink };
        if (isPosixOpIn(op, kReadRep))
            return IpcBufSlice { false, false, (rc0 > 0LL) ? clampData(reg0) : 0U };
        if (op == PosixOp::SockRecv)
            return IpcBufSlice { rc0 >= 0LL, false, (rc0 > 0LL) ? clampData(reg0) : 0U };
        if (op == PosixOp::Bind)
            return IpcBufSlice { rc0 == 0LL, false, 0U };
        constexpr PosixOp kPathRep[] {
            PosixOp::Accept,
            PosixOp::SockName,
            PosixOp::PeerName,
            PosixOp::GetCwd,
            PosixOp::GetFdPath,
            PosixOp::GetHostname,
        };
        if (isPosixOpIn(op, kPathRep))
            return IpcBufSlice { rc0 >= 0LL, false, 0U };
        return IpcBufSlice { true, false, victorios::ipc::kIpcDataMax };
    }

    /// @brief Per-slot replication lifecycle state.
    PosixReplicaState m_states[kMaxPosixReplicas] {};
    /// @brief Configured logical service identifier.
    uint32_t m_serviceId { 0U };
    /// @brief True when surviving leader continues in simplex mode.
    bool m_simplexFallback { false };
    /// @brief Completed synchronous rounds counter.
    uint64_t m_rounds { 0ULL };
    /// @brief Leader-to-standby promotion counter.
    uint64_t m_failovers { 0ULL };
    /// @brief Standby reply divergence counter.
    uint64_t m_divergences { 0ULL };
    /// @brief True once `configure()` succeeded.
    bool m_configured { false };
};

} // namespace victorios::sys
