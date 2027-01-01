#pragma once

#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/mm/EdacCodecs.hpp"
#include "victorios/sys/RedundancyGroup.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Runtime state tracked per replica slot inside `VotedIpcProxy`.
/// @satisfies VICTORIOS-REDUND-004-01
enum class VotedReplicaState : uint8_t {
    Unused      = 0U, ///< Unused replica slot.
    ActiveVoter = 1U, ///< Active voting replica participating in quorum rounds.
    HotStandby  = 2U, ///< State-synchronised hot standby awaiting promotion.
    SimplexSafe = 3U, ///< Sole surviving safety replica after Simplex fallback.
    Quarantined = 4U ///< Quarantined replica removed from future IPC rounds.
};

/// @brief Fault-injection mode triggering synthetic silent data corruption on one voter reply.
/// @satisfies VICTORIOS-REDUND-004-01
enum class VotedFaultInjectKind : uint8_t {
    None        = 0U, ///< No synthetic voter corruption armed.
    LockstepSdc = 1U, ///< Corrupt voter index `1` once in Lockstep `(2, 2, 1)` mode.
    TmrSdc      = 2U ///< Corrupt voter index `1` once in `TMR` `(3, 2, 1)` mode.
};

/// @brief Per-socket metadata tracked by `VotedIpcProxy` for hardware-owner passthrough.
/// @satisfies VICTORIOS-REDUND-004-01
struct VotedSocketMeta {
    int32_t domain { 0 }; ///< Socket address family (for example, `AF_INET` or `AF_UNIX`).
    int32_t type { 0 }; ///< Socket type (`SOCK_STREAM`, `SOCK_DGRAM`, `SOCK_RAW`).
    int32_t protocol { 0 }; ///< Socket protocol number.
    uint64_t credFlags { 0ULL }; ///< Credential word passed in `req.regs[3]` on socket creation.
    int32_t hwOwnerSockId { -1 }; ///< Descriptor on hardware owner slot, or `-1` when not opened.
    bool open { false }; ///< True while the socket descriptor is open.
    bool external { false }; ///< True when external wire traffic must bypass voting and hit owner.

    /// @brief Reset every socket metadata field explicitly without synthesised assignment.
    constexpr void clear() noexcept
    {
        domain        = 0;
        type          = 0;
        protocol      = 0;
        credFlags     = 0ULL;
        hwOwnerSockId = -1;
        open          = false;
        external      = false;
    }
};

/// @brief Active byte regions inside an 8 kB `SharedIpcBuffer` for one IPC operation.
/// @satisfies VICTORIOS-REDUND-004-01
struct IpcBufSlice {
    /// @brief Byte size of `MountCompletedEnvelope` immediately preceding `VfsCallerCreds`.
    static constexpr size_t kMountEnvBytes = 312U;
    /// @brief Offset of `MountCompletedEnvelope` inside `SharedIpcBuffer::data`.
    static constexpr size_t kVfsTailOffset = victorios::ipc::kIpcPayloadMax - kMountEnvBytes;
    /// @brief Combined byte size of `MountCompletedEnvelope` and `VfsCallerCreds`.
    static constexpr size_t kVfsTailBytes = victorios::ipc::kVfsCallerCredsBytes + kMountEnvBytes;
    /// @brief True when the 256-byte `SharedIpcBuffer::path` region is used.
    bool usePath { false };
    /// @brief True when the `VfsCallerCreds` and mount completion envelope tail is used.
    bool copyCredsTail { false };
    /// @brief Leading byte count in `SharedIpcBuffer::data` (`0..kIpcDataMax`).
    size_t dataBytes { 0U };

    /// @brief Return true when neither `path`, credentials tail, nor `data` bytes are active.
    /// @return True when zero buffer bytes are used.
    constexpr bool empty() const noexcept
    {
        return !usePath && !copyCredsTail && (dataBytes == 0U);
    }

    /// @brief Copy active regions of `src` into `dst` without touching inactive payload bytes.
    /// @param dst Destination shared IPC buffer.
    /// @param src Source shared IPC buffer.
    void copyBetween(victorios::ipc::SharedIpcBuffer& dst, const victorios::ipc::SharedIpcBuffer& src) const noexcept
    {
        if (usePath)
            __builtin_memcpy(dst.path, src.path, victorios::ipc::kIpcPathMax);
        const size_t cap = copyCredsTail ? victorios::ipc::kIpcPayloadMax : victorios::ipc::kIpcDataMax;
        const size_t n   = dataBytes < cap ? dataBytes : cap;
        if (n > 0U)
            __builtin_memcpy(dst.data, src.data, n);
        if (copyCredsTail)
            __builtin_memcpy(dst.data + kVfsTailOffset, src.data + kVfsTailOffset, kVfsTailBytes);
    }

    /// @brief Compute a deterministic `CRC32C` digest over active regions of `buf`.
    /// @param buf Source shared IPC buffer.
    /// @return Combined 32-bit digest, or `0` when the slice is empty.
    uint32_t computeDigest(const victorios::ipc::SharedIpcBuffer& buf) const noexcept
    {
        if (empty())
            return 0U;
        uint32_t crc = 0xFFFFFFFFU;
        if (usePath)
            crc = victorios::mm::Crc32c::stepWord32(crc,
                victorios::mm::Crc32c::compute(__builtin_bit_cast(const uint8_t*, static_cast<const char*>(buf.path)),
                    victorios::ipc::kIpcPathMax));
        const size_t cap = copyCredsTail ? victorios::ipc::kIpcPayloadMax : victorios::ipc::kIpcDataMax;
        const size_t n   = dataBytes < cap ? dataBytes : cap;
        if (n > 0U)
            crc = victorios::mm::Crc32c::stepWord32(crc, victorios::mm::Crc32c::compute(buf.data, n));
        if (copyCredsTail)
            crc = victorios::mm::Crc32c::stepWord32(
                crc, victorios::mm::Crc32c::compute(buf.data + kVfsTailOffset, kVfsTailBytes));
        return ~crc;
    }

    /// @brief Return true when `op` appears in a fixed `VfsOp` table.
    /// @tparam N Table element count.
    /// @param op Candidate opcode.
    /// @param table Fixed list of matching opcodes.
    /// @return True when matched.
    template <size_t N>
    static constexpr bool isVfsOpIn(victorios::ipc::VfsOp op, const victorios::ipc::VfsOp (&table)[N]) noexcept
    {
        for (size_t i = 0U; i < N; ++i) {
            if (table[i] == op)
                return true;
        }
        return false;
    }

    /// @brief Classify active `SharedIpcBuffer` regions for an incoming `VfsOp` request.
    /// @param req Incoming `VfsOp` request message.
    /// @return Minimal `IpcBufSlice` preserving the 400-byte mount and credentials tail.
    static constexpr IpcBufSlice forVfsReq(const victorios::abi::IpcMessage& req) noexcept
    {
        using victorios::ipc::VfsOp;
        const VfsOp op = static_cast<VfsOp>(req.label);
        constexpr VfsOp kCredsOnly[] { VfsOp::Read, VfsOp::Close, VfsOp::PipeCreate, VfsOp::PipeRead, VfsOp::PipeClose,
            VfsOp::Fstat, VfsOp::ReadDir, VfsOp::ConsoleRead, VfsOp::PipeRef, VfsOp::AddRef, VfsOp::Fchmod,
            VfsOp::Truncate, VfsOp::GetPath, VfsOp::PipePoll, VfsOp::Sync, VfsOp::RtcRead, VfsOp::Fchown,
            VfsOp::ConsolePoll, VfsOp::ConsoleSetMode, VfsOp::ConsoleGetWinsize, VfsOp::FbGetInfo, VfsOp::FbSetMode,
            VfsOp::FbGetMapCap, VfsOp::FbRelease, VfsOp::InputRead, VfsOp::InputPoll, VfsOp::Shutdown };
        if (isVfsOpIn(op, kCredsOnly))
            return IpcBufSlice { false, true, 0U };
        constexpr VfsOp kPathOps[] { VfsOp::Open, VfsOp::Stat, VfsOp::Mkdir, VfsOp::Unlink, VfsOp::Lstat,
            VfsOp::Readlink, VfsOp::Rmdir, VfsOp::Chmod, VfsOp::Mkfifo, VfsOp::StatFs, VfsOp::Chown, VfsOp::SetChroot,
            VfsOp::MountUnregister };
        if (isVfsOpIn(op, kPathOps))
            return IpcBufSlice { true, true, 0U };
        constexpr VfsOp kDualPath[] { VfsOp::Symlink, VfsOp::Rename, VfsOp::Link };
        if (isVfsOpIn(op, kDualPath))
            return IpcBufSlice { true, true, victorios::ipc::kIpcPathMax };
        if ((op == VfsOp::Write) || (op == VfsOp::PipeWrite)) {
            const uint64_t raw = (op == VfsOp::Write) ? req.regs[2] : req.regs[1];
            const size_t n = raw > victorios::ipc::kIpcDataMax ? victorios::ipc::kIpcDataMax : static_cast<size_t>(raw);
            return IpcBufSlice { false, true, n };
        }
        if (op == VfsOp::RtcWrite)
            return IpcBufSlice { false, true, 12U };
        if ((op == VfsOp::Utimens) || (op == VfsOp::Futimens))
            return IpcBufSlice { op == VfsOp::Utimens, true, sizeof(victorios::ipc::UtimensPayload) };
        return IpcBufSlice { true, true, victorios::ipc::kIpcPayloadMax };
    }
};

/// @brief Execution plan describing how a single `net.elf` IPC call fans out across replicas.
/// @satisfies VICTORIOS-REDUND-004-01
struct VotedIpcPlan {
    uint8_t voterSlots[kMaxRedundancyReplicas] {}; ///< Physical voter slots (or sole `SimplexSafe`).
    uint8_t voterCount { 0U }; ///< Count of entries populated inside `voterSlots`.
    uint8_t standbySlots[kMaxRedundancyReplicas] {}; ///< State-synchronised hot-standby slots.
    uint8_t standbyCount { 0U }; ///< Count of entries populated inside `standbySlots`.
    bool hardwarePassthrough { false }; ///< True when routed directly to hardware owner.
    bool simplexMode { false }; ///< True when operating in sole-survivor `SimplexSafe` mode.
    uint8_t hardwareOwnerSlot { 0U }; ///< Replica slot owning external `NIC` hardware capabilities.
    int32_t hwCloseSockId { -1 }; ///< Owner shadow descriptor to close after a voted `Close`, or `-1`.
};

/// @brief Pure state machine governing live `(V, K, S)` voted IPC fan-out and dissenter tracking.
/// @satisfies VICTORIOS-REDUND-004-01
class VotedIpcProxy {
public:
    /// @brief Construct an unconfigured voted IPC proxy.
    constexpr VotedIpcProxy() noexcept = default;

    /// @brief Reset all replica states, socket tracking masks, and counters.
    constexpr void reset() noexcept
    {
        m_serviceId         = 0U;
        m_voters            = 0U;
        m_quorum            = 0U;
        m_standbys          = 0U;
        m_replicaCount      = 0U;
        m_hardwareOwnerSlot = 0U;
        m_simplexFallback   = false;
        m_inSimplexMode     = false;
        m_active            = false;
        m_sdcInjected       = false;
        m_votedRounds       = 0ULL;
        for (size_t i = 0U; i < kMaxRedundancyReplicas; ++i) {
            m_states[i] = VotedReplicaState::Unused;
        }
        for (size_t s = 0U; s < kMaxTrackedSockets; ++s) {
            m_sockets[s].clear();
        }
    }

    /// @brief Configure a multi-replica voted group (`V >= 2`).
    /// @param serviceId Target logical service identifier.
    /// @param voters Active voter count (`2..4`).
    /// @param quorum Strict-majority threshold (`2 * K > V`).
    /// @param standbys Hot-standby shadow count (`V + S <= 4`).
    /// @param simplexFallback True to permit Simplex degradation when quorum collapses.
    /// @return True when configured cleanly.
    constexpr bool configure(
        uint32_t serviceId, uint8_t voters, uint8_t quorum, uint8_t standbys, bool simplexFallback) noexcept
    {
        reset();
        if ((serviceId == 0U) || (voters < 2U) || !RedundancyConfigParser::isValidTuple(voters, quorum, standbys)) {
            return false;
        }
        m_serviceId       = serviceId;
        m_voters          = voters;
        m_quorum          = quorum;
        m_standbys        = standbys;
        m_replicaCount    = static_cast<uint8_t>(voters + standbys);
        m_simplexFallback = simplexFallback;
        m_active          = true;
        for (uint8_t i = 0U; i < m_replicaCount; ++i) {
            m_states[i] = (i < voters) ? VotedReplicaState::ActiveVoter : VotedReplicaState::HotStandby;
        }
        return true;
    }

    /// @brief Return true when `op` appears in a fixed `NetOp` table.
    /// @tparam N Table element count.
    /// @param op Candidate opcode.
    /// @param table Fixed list of matching opcodes.
    /// @return True when matched.
    template <size_t N>
    static constexpr bool isNetOpIn(victorios::ipc::NetOp op, const victorios::ipc::NetOp (&table)[N]) noexcept
    {
        for (size_t i = 0U; i < N; ++i) {
            if (table[i] == op)
                return true;
        }
        return false;
    }

    /// @brief Classify active `SharedIpcBuffer` regions for an incoming `NetOp` request.
    /// @param req Outbound or front-door `NetOp` request message.
    /// @return Minimal `IpcBufSlice` covering all request bytes read by `net.elf`.
    static constexpr IpcBufSlice classifyNetReqSlice(const victorios::abi::IpcMessage& req) noexcept
    {
        using victorios::ipc::NetOp;
        const NetOp op = static_cast<NetOp>(req.label);
        if ((op == NetOp::Bind) || (op == NetOp::Connect))
            return IpcBufSlice { true, false, 0U };
        if (op == NetOp::SendTo) {
            const size_t n = req.regs[1] < victorios::ipc::kIpcDataMax ? static_cast<size_t>(req.regs[1])
                                                                       : victorios::ipc::kIpcDataMax;
            return IpcBufSlice { req.regs[2] != 0ULL, false, n };
        }
        constexpr NetOp kEmptyReqOps[] {
            NetOp::Socket,
            NetOp::Listen,
            NetOp::Accept,
            NetOp::RecvFrom,
            NetOp::Shutdown,
            NetOp::Close,
            NetOp::AddRef,
            NetOp::PollFd,
            NetOp::SockName,
            NetOp::PeerName,
            NetOp::GetSockOpt,
            NetOp::SetSockOpt,
            NetOp::SocketPair,
            NetOp::NicStatus,
            NetOp::ServerShutdown,
        };
        if (isNetOpIn(op, kEmptyReqOps))
            return IpcBufSlice {};
        return IpcBufSlice { true, false, victorios::ipc::kIpcDataMax };
    }

    /// @brief Classify active `SharedIpcBuffer` regions for a completed `NetOp` reply.
    /// @param opLabel Original `NetOp` opcode value.
    /// @param repReg0 First reply register (`rep.regs[0]`).
    /// @return Minimal `IpcBufSlice` covering all reply bytes written by `net.elf`.
    static constexpr IpcBufSlice classifyNetReplySlice(uint64_t opLabel, int64_t repReg0) noexcept
    {
        using victorios::ipc::NetOp;
        const NetOp op = static_cast<NetOp>(opLabel);
        if (op == NetOp::Bind)
            return IpcBufSlice { repReg0 == 0LL, false, 0U };
        if ((op == NetOp::Accept) || (op == NetOp::SockName) || (op == NetOp::PeerName))
            return IpcBufSlice { repReg0 >= 0LL, false, 0U };
        if (op == NetOp::RecvFrom) {
            const size_t n = repReg0 > 0LL
                ? (static_cast<uint64_t>(repReg0) < victorios::ipc::kIpcDataMax ? static_cast<size_t>(repReg0)
                                                                                : victorios::ipc::kIpcDataMax)
                : 0U;
            return IpcBufSlice { repReg0 >= 0LL, false, n };
        }
        constexpr NetOp kEmptyRepOps[] {
            NetOp::Socket,
            NetOp::Listen,
            NetOp::Connect,
            NetOp::SendTo,
            NetOp::Shutdown,
            NetOp::Close,
            NetOp::AddRef,
            NetOp::PollFd,
            NetOp::GetSockOpt,
            NetOp::SetSockOpt,
            NetOp::SocketPair,
            NetOp::NicStatus,
            NetOp::ServerShutdown,
        };
        if (isNetOpIn(op, kEmptyRepOps))
            return IpcBufSlice {};
        return IpcBufSlice { true, false, victorios::ipc::kIpcDataMax };
    }

    /// @brief Build the fan-out plan for an incoming `NetOp` IPC request.
    /// @param opLabel Incoming `NetOp` opcode value.
    /// @param pathBytes Pointer to `SharedIpcBuffer::path` bytes, or null.
    /// @param pathLen Available byte count inside `pathBytes`.
    /// @param sockId Target socket slot index from `req.regs[0]`.
    /// @param hasDstAddr True when `NetOp::SendTo` carries an explicit destination address.
    /// @return Populated `VotedIpcPlan`.
    constexpr VotedIpcPlan buildCallPlan(
        uint64_t opLabel, const uint8_t* pathBytes, size_t pathLen, int32_t sockId, bool hasDstAddr) const noexcept
    {
        VotedIpcPlan plan {};
        plan.hardwareOwnerSlot = m_hardwareOwnerSlot;
        plan.simplexMode       = m_inSimplexMode;
        for (uint8_t i = 0U; i < m_replicaCount; ++i) {
            if ((m_states[i] == VotedReplicaState::ActiveVoter) || (m_states[i] == VotedReplicaState::SimplexSafe)) {
                plan.voterSlots[plan.voterCount++] = i;
            } else if (m_states[i] == VotedReplicaState::HotStandby) {
                plan.standbySlots[plan.standbyCount++] = i;
            } else {
                // Quarantined or unused slot excluded from IPC fan-out.
            }
        }
        plan.hardwarePassthrough = isHardwarePassthroughOp(opLabel, pathBytes, pathLen, sockId, hasDstAddr);
        if ((static_cast<victorios::ipc::NetOp>(opLabel) == victorios::ipc::NetOp::Close) && (sockId >= 0)
            && (static_cast<size_t>(sockId) < kMaxTrackedSockets)
            && (m_states[m_hardwareOwnerSlot] == VotedReplicaState::Quarantined)) {
            plan.hwCloseSockId = m_sockets[sockId].hwOwnerSockId;
        }
        return plan;
    }

    /// @brief Track socket creation metadata and close events for hardware-owner passthrough.
    /// @param opLabel Completed `NetOp` opcode value.
    /// @param req Original `NetOp` request carrying socket parameters.
    /// @param replyReg0 Reply register zero (new `sockId` for `Socket`, status for `Close`).
    constexpr void trackSocketOp(uint64_t opLabel, const victorios::abi::IpcMessage& req, int64_t replyReg0) noexcept
    {
        const auto op = static_cast<victorios::ipc::NetOp>(opLabel);
        if ((op == victorios::ipc::NetOp::Socket) && (replyReg0 >= 0LL)
            && (static_cast<size_t>(replyReg0) < kMaxTrackedSockets)) {
            const size_t id             = static_cast<size_t>(replyReg0);
            const int32_t domain        = static_cast<int32_t>(static_cast<int64_t>(req.regs[0]));
            const int32_t type          = static_cast<int32_t>(static_cast<int64_t>(req.regs[1]));
            const int32_t proto         = static_cast<int32_t>(static_cast<int64_t>(req.regs[2]));
            const bool ownerLive        = m_states[m_hardwareOwnerSlot] != VotedReplicaState::Quarantined;
            m_sockets[id].domain        = domain;
            m_sockets[id].type          = type;
            m_sockets[id].protocol      = proto;
            m_sockets[id].credFlags     = req.regs[3];
            m_sockets[id].hwOwnerSockId = ownerLive ? static_cast<int32_t>(id) : -1;
            m_sockets[id].open          = true;
            m_sockets[id].external      = (domain == kProtoAfInet) && (type == kProtoSockRaw);
            return;
        }
        if (op == victorios::ipc::NetOp::Close) {
            const int32_t sockId = static_cast<int32_t>(static_cast<int64_t>(req.regs[0]));
            if ((sockId >= 0) && (static_cast<size_t>(sockId) < kMaxTrackedSockets)) {
                m_sockets[sockId].clear();
            }
        }
    }

    /// @brief Return tracked metadata for socket slot `sockId`.
    /// @param sockId Socket slot index.
    /// @return Copy of `VotedSocketMeta`, or closed default when out of range.
    constexpr VotedSocketMeta socketMeta(int32_t sockId) const noexcept
    {
        return ((sockId >= 0) && (static_cast<size_t>(sockId) < kMaxTrackedSockets)) ? m_sockets[sockId]
                                                                                     : VotedSocketMeta {};
    }

    /// @brief Record the lazily opened descriptor on quarantined slot `0` for `sockId`.
    /// @param sockId Voted logical socket slot index.
    /// @param hwSockId Descriptor returned by slot `0`.
    constexpr void setHwOwnerSocket(int32_t sockId, int32_t hwSockId) noexcept
    {
        if ((sockId >= 0) && (static_cast<size_t>(sockId) < kMaxTrackedSockets) && m_sockets[sockId].open) {
            m_sockets[sockId].hwOwnerSockId = hwSockId;
        }
    }

    /// @brief Mark an external `AF_INET` socket descriptor for hardware passthrough.
    /// @param sockId Socket slot index.
    constexpr void markExternalSocket(int32_t sockId) noexcept
    {
        if ((sockId >= 0) && (static_cast<size_t>(sockId) < kMaxTrackedSockets)) {
            m_sockets[sockId].external = true;
        }
    }

    /// @brief Compute a deterministic `VoteDigest` combining reply registers and payload `CRC32C`.
    /// @param rep Completed IPC reply message from one replica.
    /// @param payloadData Optional shared-buffer payload bytes to checksum.
    /// @param payloadBytes Byte count inside `payloadData`.
    /// @param replicaId Physical replica slot index.
    /// @return Populated valid `VoteDigest`.
    static VoteDigest makeReplyDigest(const victorios::abi::IpcMessage& rep, const uint8_t* payloadData,
        size_t payloadBytes, uint32_t replicaId) noexcept
    {
        VoteDigest digest {};
        digest.label = rep.label;
        for (size_t i = 0U; i < 4U; ++i) {
            digest.regs[i] = rep.regs[i];
        }
        digest.payloadCrc32c = (payloadData != nullptr) && (payloadBytes > 0U)
            ? victorios::mm::Crc32c::compute(payloadData, payloadBytes)
            : 0U;
        digest.replicaId     = replicaId;
        digest.valid         = true;
        return digest;
    }

    /// @brief Compute a `VoteDigest` for `RecvFrom` covering both `buf->path` and `buf->data`.
    /// @param rep Completed `RecvFrom` reply message from one replica.
    /// @param pathData Peer endpoint bytes (`kIpcPathMax` bytes) or null.
    /// @param bodyData Received payload bytes or null.
    /// @param bodyBytes Valid received payload byte count.
    /// @param replicaId Physical replica slot index.
    /// @return Populated valid `VoteDigest`.
    static VoteDigest makeRecvFromDigest(const victorios::abi::IpcMessage& rep, const uint8_t* pathData,
        const uint8_t* bodyData, size_t bodyBytes, uint32_t replicaId) noexcept
    {
        VoteDigest digest {};
        digest.label = rep.label;
        for (size_t i = 0U; i < 4U; ++i) {
            digest.regs[i] = rep.regs[i];
        }
        uint32_t crc = 0xFFFFFFFFU;
        if (pathData != nullptr) {
            for (size_t i = 0U; i < victorios::ipc::kIpcPathMax; ++i) {
                crc = victorios::mm::Crc32c::stepByte(crc, pathData[i]);
            }
        }
        if ((bodyData != nullptr) && (bodyBytes > 0U)) {
            for (size_t i = 0U; i < bodyBytes; ++i) {
                crc = victorios::mm::Crc32c::stepByte(crc, bodyData[i]);
            }
        }
        digest.payloadCrc32c = ((pathData != nullptr) || ((bodyData != nullptr) && (bodyBytes > 0U))) ? ~crc : 0U;
        digest.replicaId     = replicaId;
        digest.valid         = true;
        return digest;
    }

    /// @brief Return true once on round `3` when silent data corruption injection is armed.
    /// @param kind Active voted fault-injection kind.
    /// @return True when the caller must corrupt voter index `1` before digest evaluation.
    constexpr bool shouldInjectSdc(VotedFaultInjectKind kind) noexcept
    {
        ++m_votedRounds;
        if ((kind == VotedFaultInjectKind::None) || m_sdcInjected) {
            return false;
        }
        if (m_votedRounds == 3ULL) {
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
                // Remaining active voters still meet quorum or Simplex fallback is disabled.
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

    /// @brief Return the physical replica slot currently owning `NIC` hardware capabilities.
    /// @return Hardware owner slot index.
    constexpr uint8_t hardwareOwnerSlot() const noexcept
    {
        return m_hardwareOwnerSlot;
    }

    /// @brief Return the first healthy `ActiveVoter` or `SimplexSafe` slot, or `kMaxRedundancyReplicas`.
    /// @return Candidate slot index eligible to assume `NIC` hardware ownership.
    constexpr uint8_t selectHealthyOwnerCandidate() const noexcept
    {
        for (uint8_t i = 0U; (i < m_replicaCount) && (i < kMaxRedundancyReplicas); ++i) {
            if ((m_states[i] == VotedReplicaState::ActiveVoter) || (m_states[i] == VotedReplicaState::SimplexSafe)) {
                return i;
            }
        }
        return static_cast<uint8_t>(kMaxRedundancyReplicas);
    }

    /// @brief Transfer `NIC` hardware ownership to a live healthy replica slot.
    /// @param newOwnerSlot Target replica slot index.
    /// @return True when ownership moved to a valid `ActiveVoter` or `SimplexSafe` slot.
    constexpr bool transferHardwareOwner(uint8_t newOwnerSlot) noexcept
    {
        if ((newOwnerSlot >= m_replicaCount) || (newOwnerSlot >= kMaxRedundancyReplicas)
            || ((m_states[newOwnerSlot] != VotedReplicaState::ActiveVoter)
                && (m_states[newOwnerSlot] != VotedReplicaState::SimplexSafe))) {
            return false;
        }
        m_hardwareOwnerSlot = newOwnerSlot;
        for (size_t s = 0U; s < kMaxTrackedSockets; ++s) {
            if (m_sockets[s].open) {
                m_sockets[s].hwOwnerSockId = static_cast<int32_t>(s);
            }
        }
        return true;
    }

    /// @brief Return total configured replica count (`V + S`).
    /// @return Configured replica count.
    constexpr uint8_t replicaCount() const noexcept
    {
        return m_replicaCount;
    }

    /// @brief Return true when the proxy is active and supervising a voted group.
    /// @return Active flag.
    constexpr bool isActive() const noexcept
    {
        return m_active;
    }

    /// @brief Return true when quorum loss shifted the group into `SimplexSafe` mode.
    /// @return Simplex mode flag.
    constexpr bool inSimplexMode() const noexcept
    {
        return m_inSimplexMode;
    }

    /// @brief Return total voted rounds evaluated through `shouldInjectSdc()`.
    /// @return Cumulative round counter.
    constexpr uint64_t votedRounds() const noexcept
    {
        return m_votedRounds;
    }

private:
    /// @brief Maximum tracked logical socket descriptors per voted proxy.
    static inline constexpr size_t kMaxTrackedSockets = 64U;
    /// @brief Protocol constant matching `victorios::net::kAfInet`.
    static inline constexpr int32_t kProtoAfInet = 2;
    /// @brief Protocol constant matching `victorios::net::kSockRaw`.
    static inline constexpr int32_t kProtoSockRaw = 3;
    /// @brief Host-order IPv4 loopback address matching `victorios::net::kLoopbackIp`.
    static inline constexpr uint32_t kProtoLoopbackIp = 0x7F000001U;

    /// @brief Pair of slot bitmasks returned by `applySimplexVoteDecision()`.
    /// @satisfies VICTORIOS-REDUND-004-01
    struct VoteMaskDelta {
        /// @brief Newly quarantined physical replica slot bitmask.
        uint8_t quarantined { 0U };
        /// @brief Newly promoted physical replica slot bitmask.
        uint8_t promoted { 0U };
    };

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
        for (uint8_t i = 0U; i < m_replicaCount; ++i) {
            if (m_states[i] == VotedReplicaState::ActiveVoter) {
                ++count;
            }
        }
        return count;
    }

    /// @brief Return true when a serialised `NetEndpointAddr` buffer carries a non-loopback `AF_INET` address.
    /// @param pathBytes Serialised endpoint buffer pointer.
    /// @param pathLen Available byte length (must be `>= 8`).
    /// @return True for external non-zero, non-loopback IPv4 addresses.
    static constexpr bool isExternalIpv4Address(const uint8_t* pathBytes, size_t pathLen) noexcept
    {
        if ((pathBytes == nullptr) || (pathLen < 8U)) {
            return false;
        }
        const unsigned int lo = static_cast<unsigned int>(pathBytes[0]);
        const unsigned int hi = static_cast<unsigned int>(pathBytes[1]);
        const uint16_t family = static_cast<uint16_t>(lo | (hi << 8U));
        const uint32_t ipv4   = static_cast<uint32_t>(pathBytes[4]) | (static_cast<uint32_t>(pathBytes[5]) << 8U)
            | (static_cast<uint32_t>(pathBytes[6]) << 16U) | (static_cast<uint32_t>(pathBytes[7]) << 24U);
        return (family == static_cast<uint16_t>(kProtoAfInet)) && (ipv4 != 0U) && (ipv4 != kProtoLoopbackIp);
    }

    /// @brief Return true when `op` targets a non-loopback `AF_INET` address.
    /// @param op Decoded `NetOp` opcode.
    /// @param pathBytes Serialised endpoint buffer pointer.
    /// @param pathLen Available byte count inside `pathBytes`.
    /// @param hasDstAddr True when `NetOp::SendTo` provides an explicit destination address.
    /// @return True for external IPv4 `Connect` or `SendTo` operations.
    static constexpr bool isExternalAddrOp(
        victorios::ipc::NetOp op, const uint8_t* pathBytes, size_t pathLen, bool hasDstAddr) noexcept
    {
        if ((op != victorios::ipc::NetOp::Connect) && !((op == victorios::ipc::NetOp::SendTo) && hasDstAddr)) {
            return false;
        }
        return isExternalIpv4Address(pathBytes, pathLen);
    }

    /// @brief Return true when `op` operates on an existing socket descriptor.
    /// @param op Decoded `NetOp` opcode.
    /// @return True when `sockId` selects hardware-passthrough routing.
    static constexpr bool isSocketScopedOp(victorios::ipc::NetOp op) noexcept
    {
        switch (op) {
        case victorios::ipc::NetOp::SendTo:
        case victorios::ipc::NetOp::RecvFrom:
        case victorios::ipc::NetOp::PollFd:
        case victorios::ipc::NetOp::Shutdown:
        case victorios::ipc::NetOp::GetSockOpt:
        case victorios::ipc::NetOp::SetSockOpt:
        case victorios::ipc::NetOp::SockName:
        case victorios::ipc::NetOp::PeerName:
            return true;
        default:
            return false;
        }
    }

    /// @brief Classify whether a `NetOp` request requires hardware-owning replica passthrough.
    /// @param opLabel Incoming `NetOp` opcode value.
    /// @param pathBytes Serialised endpoint buffer pointer.
    /// @param pathLen Available byte count inside `pathBytes`.
    /// @param sockId Target socket slot index.
    /// @param hasDstAddr True when `NetOp::SendTo` provides an explicit destination address.
    /// @return True when the request must bypass voting and hit `m_hardwareOwnerSlot`.
    constexpr bool isHardwarePassthroughOp(
        uint64_t opLabel, const uint8_t* pathBytes, size_t pathLen, int32_t sockId, bool hasDstAddr) const noexcept
    {
        const victorios::ipc::NetOp op = static_cast<victorios::ipc::NetOp>(opLabel);
        if ((op == victorios::ipc::NetOp::NicStatus) || isExternalAddrOp(op, pathBytes, pathLen, hasDstAddr)) {
            return true;
        }
        return isSocketScopedOp(op) && (sockId >= 0) && (static_cast<size_t>(sockId) < kMaxTrackedSockets)
            && m_sockets[sockId].external;
    }

    /// @brief Locate the first `HotStandby` slot index, or `m_replicaCount` when none remain.
    /// @return Standby slot index.
    constexpr uint8_t findFirstStandby() const noexcept
    {
        for (uint8_t i = 0U; i < m_replicaCount; ++i) {
            if (m_states[i] == VotedReplicaState::HotStandby) {
                return i;
            }
        }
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

    uint32_t m_serviceId { 0U }; ///< Logical service identifier supervised by this proxy.
    uint8_t m_voters { 0U }; ///< Configured active voter count `V`.
    uint8_t m_quorum { 0U }; ///< Configured strict-majority quorum threshold `K`.
    uint8_t m_standbys { 0U }; ///< Configured hot-standby count `S`.
    uint8_t m_replicaCount { 0U }; ///< Configured total replica count (`V + S`).
    uint8_t m_hardwareOwnerSlot { 0U }; ///< Slot index owning external `NIC` hardware capabilities.
    bool m_simplexFallback { false }; ///< True when Simplex degradation is enabled by policy.
    bool m_inSimplexMode { false }; ///< True once quorum collapse activated `SimplexSafe` mode.
    bool m_active { false }; ///< True when configured for a live multi-replica group.
    bool m_sdcInjected { false }; ///< True once synthetic one-shot silent data corruption injection fired.
    VotedSocketMeta m_sockets[kMaxTrackedSockets] {}; ///< Per-socket creation metadata and hardware-owner mapping.
    uint64_t m_votedRounds { 0ULL }; ///< Monotonic count of voted rounds observed by `shouldInjectSdc()`.
    VotedReplicaState m_states[kMaxRedundancyReplicas] {}; ///< Per-slot replica states indexed by physical slot.
};

} // namespace victorios::sys
