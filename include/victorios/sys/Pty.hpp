#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/sys/PtyLineDiscipline.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Pseudo-Terminal (`PTY`) pair table tracking Process Identifier (`PID`) sessions and descriptors.
namespace victorios::sys {

/// @brief Fixed-capacity Pseudo-Terminal (`PTY`) table and POSIX line discipline engine.
/// @satisfies VICTORIOS-SRV-POSIX-001-06
class PtyTable {
public:
    /// @brief Construct an empty inactive PtyTable without dynamic constructors.
    constexpr PtyTable() noexcept = default;

    /// @brief Allocate the lowest unused PTY pair as a locked master slot.
    /// @param outId Output zero-based PTY minor index on success.
    /// @param ownerUid Owner effective user identifier for the slave device.
    /// @param ownerGid Owner effective group identifier for the slave device.
    /// @return Zero on success, or `kErrNoMem` when all `kMaxPtys` slots are busy.
    constexpr int64_t openMaster(int32_t& outId, uint32_t ownerUid = 0U, uint32_t ownerGid = 0U) noexcept
    {
        for (size_t i = 0U; i < kMaxPtys; ++i) {
            if (!m_slots[i].active) {
                m_slots[i].reset();
                m_slots[i].active     = true;
                m_slots[i].locked     = true;
                m_slots[i].masterRefs = 1U;
                m_slots[i].uid        = ownerUid;
                m_slots[i].gid        = ownerGid;
                m_slots[i].mode       = 0x190U;
                outId                 = static_cast<int32_t>(i);
                return 0LL;
            }
        }
        return victorios::abi::kErrNoMem;
    }

    /// @brief Unlock `/dev/pts/N` so processes can open the slave device.
    /// @param id PTY slot index.
    /// @return Zero on success, or `kErrBadCap` when `id` is invalid or inactive.
    constexpr int64_t unlock(int32_t id) noexcept
    {
        PtySlot* s = getSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrBadCap;
        s->locked = false;
        return 0LL;
    }

    /// @brief Open the slave side `/dev/pts/N` when active, unlocked, and permitted.
    /// @param id PTY slot index.
    /// @param creds Optional caller credentials for `DAC` validation.
    /// @param accessMask Requested `kAccessRead` / `kAccessWrite` bits.
    /// @return Zero on success, `kErrNoEnt`, `kErrIo`, or `kErrPermission`.
    constexpr int64_t openSlave(
        int32_t id, const ProcessCredentials* creds = nullptr, uint32_t accessMask = 0U) noexcept
    {
        PtySlot* s = getSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrNoEnt;
        if (s->locked)
            return victorios::abi::kErrIo;
        if ((creds != nullptr) && (accessMask != 0U) && !checkFileAccess(*creds, s->mode, s->uid, s->gid, accessMask))
            return victorios::abi::kErrPermission;
        ++s->slaveRefs;
        s->slaveEverOpened = true;
        return 0LL;
    }

    /// @brief Query ownership and permission mode bits for an active PTY slave.
    /// @param id PTY slot index.
    /// @param outUid Output owner user identifier.
    /// @param outGid Output owner group identifier.
    /// @param outMode Output Unix permission mode bits.
    /// @return True when `id` names an active slot.
    constexpr bool statSlot(int32_t id, uint32_t& outUid, uint32_t& outGid, uint32_t& outMode) const noexcept
    {
        const PtySlot* s = getConstSlot(id);
        if (s == nullptr)
            return false;
        outUid  = s->uid;
        outGid  = s->gid;
        outMode = s->mode;
        return true;
    }

    /// @brief Increment master or slave reference count on `dup` or `fork`.
    /// @param id PTY slot index.
    /// @param isMaster True for master FD, false for slave FD.
    constexpr void addRef(int32_t id, bool isMaster) noexcept
    {
        PtySlot* s = getSlot(id);
        if (s == nullptr)
            return;
        if (isMaster)
            ++s->masterRefs;
        else
            ++s->slaveRefs;
    }

    /// @brief Decrement master reference count and reclaim slot when both sides close.
    /// @param id PTY slot index.
    constexpr void closeMaster(int32_t id) noexcept
    {
        PtySlot* s = getSlot(id);
        if (s == nullptr)
            return;
        if (s->masterRefs > 0U)
            --s->masterRefs;
        if ((s->masterRefs == 0U) && (s->slaveRefs == 0U))
            s->reset();
    }

    /// @brief Decrement slave reference count and reclaim slot when both sides close.
    /// @param id PTY slot index.
    constexpr void closeSlave(int32_t id) noexcept
    {
        PtySlot* s = getSlot(id);
        if (s == nullptr)
            return;
        if (s->slaveRefs > 0U)
            --s->slaveRefs;
        if ((s->masterRefs == 0U) && (s->slaveRefs == 0U))
            s->reset();
    }

    /// @brief Check whether a PTY slot index is active.
    /// @param id PTY slot index.
    /// @return True when allocated and active.
    constexpr bool isActive(int32_t id) const noexcept
    {
        return getConstSlot(id) != nullptr;
    }

    /// @brief Check whether `/dev/pts/N` remains locked against slave opens.
    /// @param id PTY slot index.
    /// @return True when locked or invalid.
    constexpr bool isLocked(int32_t id) const noexcept
    {
        const PtySlot* s = getConstSlot(id);
        return (s == nullptr) || s->locked;
    }

    /// @brief Return controlling session PID attached to this PTY.
    /// @param id PTY slot index.
    /// @return Positive session PID, or zero when unattached.
    constexpr int32_t sessionId(int32_t id) const noexcept
    {
        const PtySlot* s = getConstSlot(id);
        return s != nullptr ? s->sessionId : 0;
    }

    /// @brief Update owner `uid` and `gid` on an active PTY slave device.
    /// @param id PTY slot index.
    /// @param uid New owner user identifier, or `kNoId` to preserve current owner.
    /// @param gid New owner group identifier, or `kNoId` to preserve current group.
    /// @param creds Caller credentials used for ownership authorisation.
    /// @return Zero on success, `kErrNoEnt` when inactive, or `kErrPerm` when denied.
    constexpr int64_t chownSlot(int32_t id, uint32_t uid, uint32_t gid, const ProcessCredentials& creds) noexcept
    {
        PtySlot* s = getSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrNoEnt;
        if ((uid != kNoId) && !creds.isRoot() && !((uid == s->uid) && (creds.euid == s->uid)))
            return victorios::abi::kErrPerm;
        if ((gid != kNoId) && !creds.isRoot() && ((creds.euid != s->uid) || !creds.inGroup(gid)))
            return victorios::abi::kErrPerm;
        if (uid != kNoId)
            s->uid = uid;
        if (gid != kNoId)
            s->gid = gid;
        return 0LL;
    }

    /// @brief Return foreground process group PID attached to this PTY.
    /// @param id PTY slot index.
    /// @return Positive foreground PID, or zero when unassigned.
    constexpr int32_t fgPgid(int32_t id) const noexcept
    {
        const PtySlot* s = getConstSlot(id);
        return s != nullptr ? s->fgPgid : 0;
    }

    /// @brief Update foreground process group PID (`TIOCSPGRP`).
    /// @param id PTY slot index.
    /// @param pgid New positive process group PID.
    /// @return Zero on success, or negative errno on invalid ID or non-positive `pgid`.
    constexpr int64_t setFgPgid(int32_t id, int32_t pgid) noexcept
    {
        PtySlot* s = getSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrBadCap;
        if (pgid <= 0)
            return victorios::abi::kErrInvalidArg;
        s->fgPgid = pgid;
        return 0LL;
    }

    /// @brief Attach this PTY as the controlling terminal of a session (`TIOCSCTTY`).
    /// @param id PTY slot index.
    /// @param sid Session leader PID.
    /// @param pgid Initial foreground process group PID.
    /// @return Zero on success, or `kErrBadCap` when inactive.
    constexpr int64_t setControllingSession(int32_t id, int32_t sid, int32_t pgid) noexcept
    {
        PtySlot* s = getSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrBadCap;
        s->sessionId = sid;
        if (s->fgPgid == 0)
            s->fgPgid = pgid;
        return 0LL;
    }

    /// @brief Read `PtyTermios` configuration for an active PTY.
    /// @param id PTY slot index.
    /// @param out Destination structure receiving current settings.
    /// @return Zero on success, or `kErrBadCap` when inactive.
    constexpr int64_t getTermios(int32_t id, PtyTermios& out) const noexcept
    {
        const PtySlot* s = getConstSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrBadCap;
        out = s->termios;
        return 0LL;
    }

    /// @brief Update `PtyTermios` configuration on an active PTY.
    /// @param id PTY slot index.
    /// @param in New terminal attribute settings.
    /// @param flushInput True to flush queued unread input bytes (`TCSAFLUSH`).
    /// @return Zero on success, or `kErrBadCap` when inactive.
    constexpr int64_t setTermios(int32_t id, const PtyTermios& in, bool flushInput = false) noexcept
    {
        PtySlot* s = getSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrBadCap;
        const bool wasCanon = (s->termios.c_lflag & kICanon) != 0U;
        const bool nowCanon = (in.c_lflag & kICanon) != 0U;
        s->termios          = in;
        if (flushInput) {
            s->m2s.clear();
            s->canonCount = 0U;
            s->eofPending = false;
        } else if (wasCanon && !nowCanon && (s->canonCount > 0U)) {
            flushCanonical(*s);
        }
        // else: intentionally unhandled
        return 0LL;
    }

    /// @brief Read current window size dimensions (`TIOCGWINSZ`).
    /// @param id PTY slot index.
    /// @param out Destination window size structure.
    /// @return Zero on success, or `kErrBadCap` when inactive.
    constexpr int64_t getWinsize(int32_t id, PtyWinsize& out) const noexcept
    {
        const PtySlot* s = getConstSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrBadCap;
        out = s->winsize;
        return 0LL;
    }

    /// @brief Update terminal window size dimensions (`TIOCSWINSZ`).
    /// @param id PTY slot index.
    /// @param in New row and column geometry.
    /// @return Zero on success, or `kErrBadCap` when inactive.
    constexpr int64_t setWinsize(int32_t id, const PtyWinsize& in) noexcept
    {
        PtySlot* s = getSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrBadCap;
        s->winsize = in;
        return 0LL;
    }

    /// @brief Process bytes written by master through input line discipline into slave read queue.
    /// @param id PTY slot index.
    /// @param src Input byte slice from the master controller.
    /// @param outSignal Output signal number triggered by `ISIG` (`2`, `3`, `20`), or zero.
    /// @return Consumed byte count, or `kErrBadCap` when inactive.
    int64_t writeMaster(int32_t id, victorios::types::Span<const uint8_t> src, uint32_t& outSignal) noexcept
    {
        outSignal  = 0U;
        PtySlot* s = getSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrBadCap;
        if (src.empty())
            return 0LL;

        for (size_t i = 0U; i < src.size(); ++i) {
            bool drop        = false;
            const uint8_t ch = translateMasterInput(*s, src[i], drop);
            if (drop)
                continue;
            if (handleMasterSignal(*s, ch, outSignal))
                continue;
            if ((s->termios.c_lflag & kICanon) != 0U) {
                handleCanonicalByte(*s, ch);
            } else {
                (void)s->m2s.push(ch);
                if ((s->termios.c_lflag & kEcho) != 0U)
                    pushSlaveOutput(*s, ch);
            }
        }
        return static_cast<int64_t>(src.size());
    }

public:
    /// @brief Process bytes written by slave through `OPOST` translations into master read queue.
    /// @param id PTY slot index.
    /// @param src Output byte slice written by slave application.
    /// @return Written byte count, `kErrIo` when master closed, or `kErrBadCap` when inactive.
    int64_t writeSlave(int32_t id, victorios::types::Span<const uint8_t> src) noexcept
    {
        PtySlot* s = getSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrBadCap;
        if (s->masterRefs == 0U)
            return victorios::abi::kErrIo;
        for (size_t i = 0U; i < src.size(); ++i)
            pushSlaveOutput(*s, src[i]);
        return static_cast<int64_t>(src.size());
    }

    /// @brief Drain post-processed output bytes from master read queue (`s2m`).
    /// @param id PTY slot index.
    /// @param dst Destination master buffer.
    /// @return Bytes read, `kErrAgain` when empty, or `kErrIo` after closed slave drains.
    int64_t readMaster(int32_t id, victorios::types::Span<uint8_t> dst) noexcept
    {
        PtySlot* s = getSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrBadCap;
        if (s->s2m.count == 0U) {
            if (s->slaveEverOpened && (s->slaveRefs == 0U))
                return victorios::abi::kErrIo;
            return victorios::abi::kErrAgain;
        }
        // else: intentionally unhandled
        if (dst.empty())
            return 0LL;
        return static_cast<int64_t>(s->s2m.pop(dst, false));
    }

    /// @brief Drain line-disciplined input bytes from slave read queue (`m2s`).
    /// @param id PTY slot index.
    /// @param dst Destination slave buffer.
    /// @return Bytes read, zero on End-Of-File (`EOF`) or `VMIN=0`, or `kErrAgain` when empty.
    int64_t readSlave(int32_t id, victorios::types::Span<uint8_t> dst) noexcept
    {
        PtySlot* s = getSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrBadCap;
        if (s->m2s.count == 0U) {
            if (s->eofPending) {
                s->eofPending = false;
                return 0LL;
            }
            if (s->masterRefs == 0U)
                return 0LL;
            if (((s->termios.c_lflag & kICanon) == 0U) && (s->termios.c_cc[kVMin] == 0U))
                return 0LL;
            return victorios::abi::kErrAgain;
        }
        if (dst.empty())
            return 0LL;
        const bool stopAtNl = (s->termios.c_lflag & kICanon) != 0U;
        return static_cast<int64_t>(s->m2s.pop(dst, stopAtNl));
    }

    /// @brief Compute `poll()` readiness bits for a PTY master descriptor.
    /// @param id PTY slot index.
    /// @param outEvents Output readiness bitmask combining `kPtyPoll*` flags.
    /// @return Zero on success, or `kErrBadCap` when inactive.
    constexpr int64_t pollMaster(int32_t id, uint32_t& outEvents) const noexcept
    {
        outEvents        = 0U;
        const PtySlot* s = getConstSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrBadCap;
        if (s->s2m.count > 0U)
            outEvents |= kPtyPollIn;
        if (s->masterRefs > 0U)
            outEvents |= kPtyPollOut;
        if (s->slaveEverOpened && (s->slaveRefs == 0U))
            outEvents |= (kPtyPollHup | kPtyPollIn);
        return 0LL;
    }

    /// @brief Compute `poll()` readiness bits for a PTY slave descriptor.
    /// @param id PTY slot index.
    /// @param outEvents Output readiness bitmask combining `kPtyPoll*` flags.
    /// @return Zero on success, or `kErrBadCap` when inactive.
    constexpr int64_t pollSlave(int32_t id, uint32_t& outEvents) const noexcept
    {
        outEvents        = 0U;
        const PtySlot* s = getConstSlot(id);
        if (s == nullptr)
            return victorios::abi::kErrBadCap;
        if ((s->m2s.count > 0U) || s->eofPending || (s->masterRefs == 0U))
            outEvents |= kPtyPollIn;
        if (s->masterRefs > 0U)
            outEvents |= kPtyPollOut;
        if (s->masterRefs == 0U)
            outEvents |= kPtyPollHup;
        return 0LL;
    }

    /// @brief Format `/dev/pts/N` null-terminated path into `out` for a valid PTY slot.
    /// @param id PTY minor index (`0..kMaxPtys - 1`).
    /// @param out Destination character buffer.
    /// @param cap Byte capacity of `out`.
    /// @return Written byte count excluding null terminator, or zero on error.
    static size_t formatPtsPath(int32_t id, char* out, size_t cap) noexcept
    {
        if ((out == nullptr) || (id < 0) || (static_cast<size_t>(id) >= kMaxPtys))
            return 0U;
        constexpr char kPrefix[] = "/dev/pts/";
        const size_t prefixLen   = sizeof(kPrefix) - 1U;
        const size_t digits      = (id >= 10) ? 2U : 1U;
        if (cap < prefixLen + digits + 1U)
            return 0U;
        for (size_t i = 0U; i < prefixLen; ++i)
            out[i] = kPrefix[i];
        if (id >= 10) {
            out[prefixLen]      = static_cast<char>('0' + (id / 10));
            out[prefixLen + 1U] = static_cast<char>('0' + (id % 10));
        } else {
            out[prefixLen] = static_cast<char>('0' + id);
        }
        out[prefixLen + digits] = '\0';
        return prefixLen + digits;
    }

    /// @brief Parse a normalised `/dev/pts/N` path into a PTY slot index.
    /// @param path Normalised input path slice.
    /// @param outId Output PTY index in `[0, kMaxPtys)` on match.
    /// @return True when `path` strictly matches `/dev/pts/<digits>`.
    static bool parsePtsPath(victorios::types::StringView path, int32_t& outId) noexcept
    {
        constexpr char kPrefix[] = "/dev/pts/";
        const size_t prefixLen   = sizeof(kPrefix) - 1U;
        if (path.size() <= prefixLen)
            return false;
        for (size_t i = 0U; i < prefixLen; ++i) {
            if (path[i] != kPrefix[i])
                return false;
        }
        uint32_t val = 0U;
        for (size_t i = prefixLen; i < path.size(); ++i) {
            const char ch = path[i];
            if ((ch < '0') || (ch > '9'))
                return false;
            val = val * 10U + static_cast<uint32_t>(ch - '0');
            if (val >= kMaxPtys)
                return false;
        }
        outId = static_cast<int32_t>(val);
        return true;
    }

private:
    /// @brief Return mutable pointer to an active `PtySlot`, or `nullptr` when invalid.
    /// @param id Candidate PTY index.
    /// @return Pointer to active `PtySlot`, or `nullptr`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    constexpr PtySlot* getSlot(int32_t id) noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPtys))
            return nullptr;
        PtySlot& s = m_slots[static_cast<size_t>(id)];
        return s.active ? &s : nullptr;
    }

    /// @brief Return read-only pointer to an active `PtySlot`, or `nullptr` when invalid.
    /// @param id Candidate PTY index.
    /// @return Pointer to active `PtySlot`, or `nullptr`.
    constexpr const PtySlot* getConstSlot(int32_t id) const noexcept
    {
        if ((id < 0) || (static_cast<size_t>(id) >= kMaxPtys))
            return nullptr;
        const PtySlot& s = m_slots[static_cast<size_t>(id)];
        return s.active ? &s : nullptr;
    }

    /// @brief Forward one byte to `PtyLineDiscipline::pushSlaveOutput`.
    /// @param s Active PTY slot.
    /// @param ch Byte value emitted from slave write or echo.
    static constexpr void pushSlaveOutput(PtySlot& s, uint8_t ch) noexcept
    {
        PtyLineDiscipline::pushSlaveOutput(s, ch);
    }

    /// @brief Forward canonical flush to `PtyLineDiscipline::flushCanonical`.
    /// @param s Active PTY slot.
    static constexpr void flushCanonical(PtySlot& s) noexcept
    {
        PtyLineDiscipline::flushCanonical(s);
    }

    /// @brief Forward input translation to `PtyLineDiscipline::translateMasterInput`.
    /// @param s Active PTY slot.
    /// @param ch Raw byte written by the master.
    /// @param drop Output set true when the caller discards the byte.
    /// @return Translated input byte.
    static uint8_t translateMasterInput(const PtySlot& s, uint8_t ch, bool& drop) noexcept
    {
        return PtyLineDiscipline::translateMasterInput(s, ch, drop);
    }

    /// @brief Forward signal handling to `PtyLineDiscipline::handleMasterSignal`.
    /// @param s Active PTY slot.
    /// @param ch Translated input byte.
    /// @param outSignal Output signal number updated when a signal matches.
    /// @return True when `ch` was consumed as a signal character.
    static bool handleMasterSignal(PtySlot& s, uint8_t ch, uint32_t& outSignal) noexcept
    {
        return PtyLineDiscipline::handleMasterSignal(s, ch, outSignal);
    }

    /// @brief Forward canonical byte handling to `PtyLineDiscipline::handleCanonicalByte`.
    /// @param s Active PTY slot.
    /// @param ch Translated input byte.
    static void handleCanonicalByte(PtySlot& s, uint8_t ch) noexcept
    {
        PtyLineDiscipline::handleCanonicalByte(s, ch);
    }

    /// @brief Fixed array of allocated and free Pseudo-Terminal (`PTY`) pair slots.
    PtySlot m_slots[kMaxPtys] {};
};

} // namespace victorios::sys
