#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/sys/FdTable.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Ancillary `AF_UNIX` `SCM_RIGHTS` validation, encoding, and bounded queue helpers.
namespace victorios::net {

/// @brief Maximum file descriptors transferred inside one `SCM_RIGHTS` control message.
/// @satisfies VICTORIOS-CORE-002-04
inline constexpr size_t kMaxScmRightsFds = 8U;

/// @brief Maximum queued ancillary descriptor bundles held across all local Unix sockets.
/// @satisfies VICTORIOS-CORE-002-04
inline constexpr size_t kMaxScmQueueDepth = 64U;

/// @brief Maximum wire control buffer bytes reserved inside `SharedIpcBuffer::data`.
/// @satisfies VICTORIOS-CORE-002-04
inline constexpr size_t kMaxScmWireControlBytes = 256U;

/// @brief Wire payload byte capacity following the control prefix inside `SharedIpcBuffer::data`.
inline constexpr size_t kMaxScmWirePayloadBytes = 7680U;

/// @brief Wire byte alignment matching `CMSG_ALIGN(sizeof(struct cmsghdr))` on `x86_64`.
inline constexpr size_t kScmCmsgDataOffset = 16U;

/// @brief Wire `SOL_SOCKET` protocol level constant.
inline constexpr int32_t kWireSolSocket = 1;

/// @brief Wire `SCM_RIGHTS` ancillary control message type constant.
inline constexpr int32_t kWireScmRights = 1;

/// @brief Wire `MSG_PEEK` flag leaving payload and ancillary rights queued.
inline constexpr uint32_t kWireMsgPeek = 0x02U;

/// @brief Wire `MSG_CTRUNC` flag indicating ancillary control truncation.
inline constexpr uint32_t kWireMsgCtrunc = 0x08U;

/// @brief Wire `MSG_CMSG_CLOEXEC` flag marking received descriptors close-on-exec.
inline constexpr uint32_t kWireMsgCmsgCloexec = 0x40000000U;

/// @brief Wire `MSG_CMSG_CLOFORK` flag marking received descriptors close-on-fork.
inline constexpr uint32_t kWireMsgCmsgClofork = 0x80000000U;

/// @brief ABI-stable wire layout matching `struct cmsghdr` in `<sys/socket.h>`.
/// @satisfies VICTORIOS-CORE-002-04
struct ScmWireCmsgHdr {
    /// @brief Total message length in bytes including header and payload.
    uint32_t cmsgLen { 0U };
    /// @brief Originating protocol level (`kWireSolSocket`).
    int32_t cmsgLevel { 0 };
    /// @brief Control message type (`kWireScmRights`).
    int32_t cmsgType { 0 };
};

static_assert(sizeof(ScmWireCmsgHdr) == 12U, "ScmWireCmsgHdr must match struct cmsghdr layout");

/// @brief Align a control message length up to an 8-byte `size_t` boundary.
/// @param len Raw unaligned length in bytes.
/// @return Length rounded up to a multiple of `sizeof(size_t)`.
/// @satisfies VICTORIOS-CORE-002-09
constexpr size_t alignScmLength(size_t len) noexcept
{
    constexpr size_t kMask = sizeof(size_t) - 1U;
    if (len > (SIZE_MAX - kMask))
        return SIZE_MAX;
    return (len + kMask) & ~kMask;
}

/// @brief Copy `count` validated descriptor numbers from a control record payload into `outFds`.
/// @param payload Pointer to the first descriptor byte inside the control record.
/// @param count Number of `int32_t` descriptor values to extract.
/// @param outFds Output array accumulating parsed sender descriptor numbers.
/// @param outFdCount In/out count of descriptors written into `outFds`.
/// @return Zero on success, or `kErrBadCap` when any descriptor is negative.
/// @satisfies VICTORIOS-CORE-002-09
inline int64_t appendScmFdsFromRecord(
    const uint8_t* payload, size_t count, int32_t (&outFds)[kMaxScmRightsFds], size_t& outFdCount) noexcept
{
    for (size_t i = 0U; i < count; ++i) {
        int32_t fd = -1;
        __builtin_memcpy(&fd, payload + (i * sizeof(int32_t)), sizeof(fd));
        if (fd < 0)
            return victorios::abi::kErrBadCap;
        outFds[outFdCount++] = fd;
    }
    return 0LL;
}

/// @brief Parse and validate one `SCM_RIGHTS` record at `ioOffset` inside `ctrlBuf`.
/// @param ctrlBuf Raw wire control buffer pointer.
/// @param ctrlLen Total byte length of `ctrlBuf`.
/// @param ioOffset In/out byte cursor advanced to the next aligned control record.
/// @param outFds Output array accumulating parsed sender descriptor numbers.
/// @param outFdCount In/out count of descriptors written into `outFds`.
/// @return Zero on success, `kErrBadCap` for negative descriptors, or `kErrInvalidArg`.
/// @satisfies VICTORIOS-CORE-002-09
inline int64_t parseOneScmCmsg(const uint8_t* ctrlBuf, size_t ctrlLen, size_t& ioOffset,
    int32_t (&outFds)[kMaxScmRightsFds], size_t& outFdCount) noexcept
{
    const size_t rem = ctrlLen - ioOffset;
    if (rem < kScmCmsgDataOffset)
        return victorios::abi::kErrInvalidArg;
    ScmWireCmsgHdr hdr {};
    __builtin_memcpy(&hdr, ctrlBuf + ioOffset, sizeof(hdr));
    const size_t msgLen = static_cast<size_t>(hdr.cmsgLen);
    if ((msgLen < kScmCmsgDataOffset) || (msgLen > rem) || (hdr.cmsgLevel != kWireSolSocket)
        || (hdr.cmsgType != kWireScmRights)) {
        return victorios::abi::kErrInvalidArg;
    }
    const size_t payloadBytes = msgLen - kScmCmsgDataOffset;
    const size_t count        = payloadBytes / sizeof(int32_t);
    if (((payloadBytes % sizeof(int32_t)) != 0U) || (count > (kMaxScmRightsFds - outFdCount)))
        return victorios::abi::kErrInvalidArg;
    const int64_t appendRc = appendScmFdsFromRecord(ctrlBuf + ioOffset + kScmCmsgDataOffset, count, outFds, outFdCount);
    if (appendRc != 0LL)
        return appendRc;
    const size_t step = alignScmLength(msgLen);
    if ((step >= msgLen) && (step <= rem)) {
        ioOffset += step;
        return 0LL;
    }
    if (msgLen == rem) {
        ioOffset = ctrlLen;
        return 0LL;
    }
    return victorios::abi::kErrInvalidArg;
}

/// @brief Parse and validate one control buffer containing `SCM_RIGHTS` descriptors.
/// @satisfies VICTORIOS-CORE-002-04
/// @param ctrlBuf Pointer to raw wire control bytes.
/// @param ctrlLen Byte length of `ctrlBuf` (`<= kMaxScmWireControlBytes`).
/// @param outFds Destination array receiving parsed sender descriptor numbers.
/// @param outFdCount Output count of descriptors written to `outFds`.
/// @return Zero on success, `kErrBadCap` for negative descriptors, or `kErrInvalidArg`.
inline int64_t validateScmCmsg(
    const uint8_t* ctrlBuf, size_t ctrlLen, int32_t (&outFds)[kMaxScmRightsFds], size_t& outFdCount) noexcept
{
    outFdCount = 0U;
    if (ctrlLen == 0U)
        return 0LL;
    if ((ctrlBuf == nullptr) || (ctrlLen > kMaxScmWireControlBytes))
        return victorios::abi::kErrInvalidArg;
    size_t offset = 0U;
    while (offset < ctrlLen) {
        const int64_t rc = parseOneScmCmsg(ctrlBuf, ctrlLen, offset, outFds, outFdCount);
        if (rc != 0LL)
            return rc;
    }
    return 0LL;
}

/// @brief Reject closed descriptors and `AF_UNIX` sockets to prevent reference cycles.
/// @satisfies VICTORIOS-CORE-002-04
/// @param entry Open descriptor table entry under consideration.
/// @param isAfUnixSocket True when `entry` refers to an `AF_UNIX` socket descriptor.
/// @return True when `entry` can safely transfer across `SCM_RIGHTS`.
constexpr bool isTransferableScmEntry(const victorios::sys::FdEntry& entry, bool isAfUnixSocket) noexcept
{
    if (entry.kind == victorios::sys::FdKind::Closed)
        return false;
    if ((entry.kind == victorios::sys::FdKind::Socket) && isAfUnixSocket)
        return false;
    return true;
}

/// @brief Compute how many descriptors fit in `maxCtrlBytes` and report truncation.
/// @satisfies VICTORIOS-CORE-002-04
/// @param bundleFdCount Total descriptors waiting in the queued bundle.
/// @param maxCtrlBytes Caller control buffer capacity in bytes.
/// @param outTruncated Output flag set true when one or more descriptors do not fit.
/// @return Count of descriptors to install into the receiving process (`<= bundleFdCount`).
constexpr size_t computeScmDeliverCount(size_t bundleFdCount, size_t maxCtrlBytes, bool& outTruncated) noexcept
{
    outTruncated = false;
    if (bundleFdCount == 0U)
        return 0U;
    if (maxCtrlBytes < (kScmCmsgDataOffset + sizeof(int32_t))) {
        outTruncated = true;
        return 0U;
    }
    const size_t fit = (maxCtrlBytes - kScmCmsgDataOffset) / sizeof(int32_t);
    if (fit < bundleFdCount) {
        outTruncated = true;
        return fit;
    }
    return bundleFdCount;
}

/// @brief Serialise installed `SCM_RIGHTS` descriptors into a wire control buffer.
/// @satisfies VICTORIOS-CORE-002-04
/// @param outCtrl Destination control buffer.
/// @param maxCtrlBytes Byte capacity of `outCtrl`.
/// @param deliveredFds Array of newly allocated receiver descriptor numbers.
/// @param deliveredCount Number of valid entries in `deliveredFds`.
/// @return Total encoded byte length written to `outCtrl`, or zero when empty.
inline size_t encodeScmCmsg(
    uint8_t* outCtrl, size_t maxCtrlBytes, const int32_t* deliveredFds, size_t deliveredCount) noexcept
{
    if ((outCtrl == nullptr) || (deliveredFds == nullptr) || (deliveredCount == 0U))
        return 0U;
    const size_t totalBytes = kScmCmsgDataOffset + (deliveredCount * sizeof(int32_t));
    if (totalBytes > maxCtrlBytes)
        return 0U;
    for (size_t i = 0U; i < totalBytes; ++i)
        outCtrl[i] = 0U;
    const ScmWireCmsgHdr hdr {
        .cmsgLen   = static_cast<uint32_t>(totalBytes),
        .cmsgLevel = kWireSolSocket,
        .cmsgType  = kWireScmRights,
    };
    __builtin_memcpy(outCtrl, &hdr, sizeof(hdr));
    for (size_t i = 0U; i < deliveredCount; ++i) {
        __builtin_memcpy(outCtrl + kScmCmsgDataOffset + (i * sizeof(int32_t)), &deliveredFds[i], sizeof(int32_t));
    }
    return totalBytes;
}

/// @brief One queued bundle of duplicated descriptor entries awaiting `recvmsg()`.
/// @satisfies VICTORIOS-CORE-002-04
struct ScmRightsBundle {
    /// @brief Receiving `AF_UNIX` backend socket identifier.
    int32_t targetBackendId { -1 };
    /// @brief Number of valid descriptor entries in `entries`.
    size_t fdCount { 0U };
    /// @brief Monotonic enqueue sequence number enforcing first-in, first-out delivery order.
    uint64_t sequence { 0ULL };
    /// @brief Duplicated descriptor entries retained while in flight.
    victorios::sys::FdEntry entries[kMaxScmRightsFds] {};
    /// @brief True when this slot holds a live queued bundle.
    bool active { false };
};

/// @brief Fixed-capacity first-in, first-out queue of in-flight `SCM_RIGHTS` descriptor bundles.
/// @satisfies VICTORIOS-CORE-002-04
class ScmRightsQueue {
public:
    /// @brief Construct an empty ancillary descriptor queue.
    constexpr ScmRightsQueue() noexcept = default;

    /// @brief Enqueue a bundle of duplicated descriptor entries for `targetBackendId`.
    /// @param targetBackendId Non-negative receiving `AF_UNIX` backend identifier.
    /// @param entries Array of duplicated descriptor entries to queue.
    /// @param fdCount Number of entries (`1..kMaxScmRightsFds`).
    /// @return True when queued cleanly, or false on invalid arguments or full queue.
    bool enqueue(int32_t targetBackendId, const victorios::sys::FdEntry* entries, size_t fdCount) noexcept
    {
        if ((targetBackendId < 0) || (entries == nullptr) || (fdCount == 0U) || (fdCount > kMaxScmRightsFds))
            return false;
        for (size_t i = 0U; i < kMaxScmQueueDepth; ++i) {
            if (m_slots[i].active)
                continue;
            ScmRightsBundle& slot = m_slots[i];
            slot.targetBackendId  = targetBackendId;
            slot.fdCount          = fdCount;
            slot.sequence         = m_nextSeq++;
            for (size_t j = 0U; j < fdCount; ++j)
                slot.entries[j] = entries[j];
            for (size_t j = fdCount; j < kMaxScmRightsFds; ++j)
                slot.entries[j] = victorios::sys::FdEntry {};
            slot.active = true;
            ++m_activeCount;
            return true;
        }
        return false;
    }

    /// @brief Return true when at least one bundle awaits `targetBackendId`.
    /// @param targetBackendId Receiving `AF_UNIX` backend identifier.
    /// @return True when a matching active bundle exists.
    bool hasPendingForTarget(int32_t targetBackendId) const noexcept
    {
        size_t idx = kMaxScmQueueDepth;
        return findOldestIndex(targetBackendId, idx);
    }

    /// @brief Copy the oldest queued bundle for `targetBackendId` without removing it.
    /// @param targetBackendId Receiving `AF_UNIX` backend identifier.
    /// @param outBundle Output bundle copy populated on success.
    /// @return True when a matching active bundle was found.
    bool peekOldestForTarget(int32_t targetBackendId, ScmRightsBundle& outBundle) const noexcept
    {
        size_t idx = kMaxScmQueueDepth;
        if (!findOldestIndex(targetBackendId, idx))
            return false;
        outBundle = m_slots[idx];
        return true;
    }

    /// @brief Remove and return the oldest queued bundle for `targetBackendId`.
    /// @param targetBackendId Receiving `AF_UNIX` backend identifier.
    /// @param outBundle Output bundle copy populated on success.
    /// @return True when a matching active bundle was popped.
    bool popOldestForTarget(int32_t targetBackendId, ScmRightsBundle& outBundle) noexcept
    {
        size_t idx = kMaxScmQueueDepth;
        if (!findOldestIndex(targetBackendId, idx))
            return false;
        outBundle    = m_slots[idx];
        m_slots[idx] = ScmRightsBundle {};
        --m_activeCount;
        return true;
    }

    /// @brief Return the total count of active queued bundles.
    /// @return Active bundle count (`0..kMaxScmQueueDepth`).
    constexpr size_t activeCount() const noexcept
    {
        return m_activeCount;
    }

private:
    /// @brief Locate the slot holding the lowest-sequence bundle for `targetBackendId`.
    /// @param targetBackendId Receiving `AF_UNIX` backend identifier.
    /// @param outIdx Output slot index populated when found.
    /// @return True when at least one matching bundle is active.
    bool findOldestIndex(int32_t targetBackendId, size_t& outIdx) const noexcept
    {
        bool found     = false;
        uint64_t best  = UINT64_MAX;
        size_t bestIdx = kMaxScmQueueDepth;
        for (size_t i = 0U; i < kMaxScmQueueDepth; ++i) {
            if (!m_slots[i].active || (m_slots[i].targetBackendId != targetBackendId))
                continue;
            if (!found || (m_slots[i].sequence < best)) {
                found   = true;
                best    = m_slots[i].sequence;
                bestIdx = i;
            }
        }
        outIdx = bestIdx;
        return found;
    }

    /// @brief Fixed pool of queued descriptor bundle slots.
    ScmRightsBundle m_slots[kMaxScmQueueDepth] {};
    /// @brief Count of currently active slots in `m_slots`.
    size_t m_activeCount { 0U };
    /// @brief Monotonic sequence counter enforcing first-in, first-out order per target socket.
    uint64_t m_nextSeq { 1ULL };
};

} // namespace victorios::net
