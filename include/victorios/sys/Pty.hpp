#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Maximum simultaneous Pseudo-Terminal (`PTY`) pairs managed by `posix.elf`.
inline constexpr size_t kMaxPtys = 16U;

/// @brief Circular byte buffer capacity per direction inside each `PTY` slot.
inline constexpr size_t kPtyBufCapacity = 4096U;

/// @brief Canonical line-editing buffer capacity per `PTY` slot.
inline constexpr size_t kPtyCanonCapacity = 512U;

/// @brief Number of control character entries inside `PtyTermios::c_cc`.
inline constexpr size_t kPtyNccs = 32U;

/// @brief Input flag ignoring carriage return bytes (`IGNCR`).
inline constexpr uint32_t kIgnCr = 0x80U;

/// @brief Input flag translating newline to carriage return (`INLCR`).
inline constexpr uint32_t kInlCr = 0x40U;

/// @brief Input flag translating carriage return to newline (`ICRNL`).
inline constexpr uint32_t kIcrNl = 0x100U;

/// @brief Input flag enabling start/stop output flow control (`IXON`).
inline constexpr uint32_t kIxon = 0x400U;

/// @brief Output flag enabling implementation-defined output post-processing (`OPOST`).
inline constexpr uint32_t kOPost = 0x1U;

/// @brief Output flag mapping newline to carriage return plus newline (`ONLCR`).
inline constexpr uint32_t kONlCr = 0x4U;

/// @brief Output flag mapping carriage return to newline (`OCRNL`).
inline constexpr uint32_t kOCrNl = 0x8U;

/// @brief Control flag selecting 8-bit character size (`CS8`).
inline constexpr uint32_t kCs8 = 0x30U;

/// @brief Control flag enabling receiver (`CREAD`).
inline constexpr uint32_t kCRead = 0x80U;

/// @brief Local flag enabling signal generation on interrupt characters (`ISIG`).
inline constexpr uint32_t kISig = 0x1U;

/// @brief Local flag enabling canonical line-buffered input mode (`ICANON`).
inline constexpr uint32_t kICanon = 0x2U;

/// @brief Local flag echoing received input characters (`ECHO`).
inline constexpr uint32_t kEcho = 0x8U;

/// @brief Local flag echoing erase as backspace-space-backspace (`ECHOE`).
inline constexpr uint32_t kEchoE = 0x10U;

/// @brief Local flag echoing newline after line kill (`ECHOK`).
inline constexpr uint32_t kEchoK = 0x20U;

/// @brief Local flag echoing newline even when `ECHO` is clear (`ECHONL`).
inline constexpr uint32_t kEchoNl = 0x40U;

/// @brief Local flag disabling queue flush after signal characters (`NOFLSH`).
inline constexpr uint32_t kNoFlsh = 0x80U;

/// @brief Local flag enabling extended input processing (`IEXTEN`).
inline constexpr uint32_t kIExten = 0x8000U;

/// @brief Control character index for interrupt (`VINTR`, defaults to `3`).
inline constexpr size_t kVIntr = 0U;

/// @brief Control character index for quit (`VQUIT`, defaults to `28`).
inline constexpr size_t kVQuit = 1U;

/// @brief Control character index for erase (`VERASE`, defaults to `127`).
inline constexpr size_t kVErase = 2U;

/// @brief Control character index for line kill (`VKILL`, defaults to `21`).
inline constexpr size_t kVKill = 3U;

/// @brief Control character index for End-Of-File (`EOF`) (`VEOF`, defaults to `4`).
inline constexpr size_t kVEof = 4U;

/// @brief Control character index for non-canonical read timeout (`VTIME`).
inline constexpr size_t kVTime = 5U;

/// @brief Control character index for non-canonical minimum read count (`VMIN`).
inline constexpr size_t kVMin = 6U;

/// @brief Control character index for suspend (`VSUSP`, defaults to `26`).
inline constexpr size_t kVSusp = 10U;

/// @brief Control character index for alternate line delimiter (`VEOL`).
inline constexpr size_t kVEol = 11U;

/// @brief Poll readiness bit indicating readable input bytes.
inline constexpr uint32_t kPtyPollIn = 0x01U;

/// @brief Poll readiness bit indicating writable output capacity.
inline constexpr uint32_t kPtyPollOut = 0x04U;

/// @brief Poll readiness bit indicating device error condition.
inline constexpr uint32_t kPtyPollErr = 0x08U;

/// @brief Poll readiness bit indicating peer hangup after last close.
inline constexpr uint32_t kPtyPollHup = 0x10U;

/// @brief Sub-operations handled by `PosixOp::PtyCtl` between `mlibc` and `posix.elf`.
enum class PtyCtlOp : uint64_t {
    /// @brief Format `/dev/pts/N` slave path into `SharedIpcBuffer::data` for a master descriptor.
    Ptsname = 1ULL,
    /// @brief Clear the slave lock on a `/dev/ptmx` master descriptor (`unlockpt` / `TIOCSPTLCK`).
    Unlockpt = 2ULL,
    /// @brief Read `PtyTermios` settings into `SharedIpcBuffer::data`.
    Tcgetattr = 3ULL,
    /// @brief Write `PtyTermios` settings from `SharedIpcBuffer::data`.
    Tcsetattr = 4ULL,
    /// @brief Read `PtyWinsize` dimensions into `SharedIpcBuffer::data`.
    Tcgetwinsize = 5ULL,
    /// @brief Write `PtyWinsize` dimensions from `SharedIpcBuffer::data` and notify `SIGWINCH`.
    Tcsetwinsize = 6ULL,
    /// @brief Attach the target terminal as controlling Teletype (`TTY`) for the caller process.
    Tiocsctty = 7ULL,
    /// @brief Query foreground process group identifier (`TIOCGPGRP`).
    Tcgetpgrp = 8ULL,
    /// @brief Update foreground process group identifier (`TIOCSPGRP`).
    Tcsetpgrp = 9ULL,
    /// @brief Copy device path string into `SharedIpcBuffer::data` (`ttyname_r`).
    Ttyname = 10ULL,
    /// @brief Return numeric pseudo-terminal index (`TIOCGPTN`).
    GetPtn = 11ULL
};

/// @brief ABI-compatible `struct termios` wire layout matching `mlibc` `abi-bits/termios.h`.
struct PtyTermios {
    /// @brief Input mode bitmask (`ICRNL`, `INLCR`, `IGNCR`, `IXON`).
    uint32_t c_iflag { 0U };
    /// @brief Output mode bitmask (`OPOST`, `ONLCR`, `OCRNL`).
    uint32_t c_oflag { 0U };
    /// @brief Control mode bitmask (`CS8`, `CREAD`).
    uint32_t c_cflag { 0U };
    /// @brief Local mode bitmask (`ISIG`, `ICANON`, `ECHO`, `ECHOE`, `ECHOK`).
    uint32_t c_lflag { 0U };
    /// @brief Line discipline index byte.
    uint8_t c_line { 0U };
    /// @brief Control character array indexed by `kVIntr` through `kVEol`.
    uint8_t c_cc[kPtyNccs] { };
    /// @brief Configured input baud rate code.
    uint32_t c_ibaud { 15U };
    /// @brief Configured output baud rate code.
    uint32_t c_obaud { 15U };

    /// @brief Return canonical POSIX terminal defaults (`8N1`, `ICRNL`, `OPOST | ONLCR`, `ECHO | ICANON | ISIG`).
    /// @return Initialised PtyTermios instance.
    static constexpr PtyTermios defaults() noexcept
    {
        PtyTermios t { };
        t.c_iflag       = kIcrNl | kIxon;
        t.c_oflag       = kOPost | kONlCr;
        t.c_cflag       = kCs8 | kCRead;
        t.c_lflag       = kISig | kICanon | kEcho | kEchoE | kEchoK;
        t.c_line        = 0U;
        t.c_cc[kVIntr]  = 3U;
        t.c_cc[kVQuit]  = 28U;
        t.c_cc[kVErase] = 127U;
        t.c_cc[kVKill]  = 21U;
        t.c_cc[kVEof]   = 4U;
        t.c_cc[kVTime]  = 0U;
        t.c_cc[kVMin]   = 1U;
        t.c_cc[kVSusp]  = 26U;
        t.c_cc[kVEol]   = 0U;
        t.c_ibaud       = 15U;
        t.c_obaud       = 15U;
        return t;
    }
};

static_assert(sizeof(PtyTermios) == 60U, "PtyTermios must match struct termios ABI layout");

/// @brief ABI-compatible `struct winsize` wire layout (`8` bytes).
struct PtyWinsize {
    /// @brief Visible terminal height in character rows.
    uint16_t ws_row { 24U };
    /// @brief Visible terminal width in character columns.
    uint16_t ws_col { 80U };
    /// @brief Horizontal pixel width hint.
    uint16_t ws_xpixel { 0U };
    /// @brief Vertical pixel height hint.
    uint16_t ws_ypixel { 0U };
};

static_assert(sizeof(PtyWinsize) == 8U, "PtyWinsize must match struct winsize ABI layout");

/// @brief Bounded circular byte queue used inside each Pseudo-Terminal (`PTY`) direction.
struct PtyRing {
    /// @brief Circular byte storage array.
    uint8_t data[kPtyBufCapacity] { };
    /// @brief Index of next readable byte inside `data`.
    size_t head { 0U };
    /// @brief Count of queued unread bytes inside `data`.
    size_t count { 0U };

    /// @brief Clear all queued bytes and reset read head.
    constexpr void clear() noexcept
    {
        head  = 0U;
        count = 0U;
    }

    /// @brief Append a single byte when capacity remains.
    /// @param byte Byte value to enqueue.
    /// @return True when enqueued cleanly, or false when full.
    constexpr bool push(uint8_t byte) noexcept
    {
        if (count >= kPtyBufCapacity)
            return false;
        const size_t tail = (head + count) % kPtyBufCapacity;
        data[tail]        = byte;
        ++count;
        return true;
    }

    /// @brief Pop queued bytes into `dst`, optionally stopping after the first newline.
    /// @param dst Output span receiving popped bytes.
    /// @param stopAtNewline True in canonical mode to deliver one line per read.
    /// @return Count of bytes copied into `dst`.
    size_t pop(victorios::types::Span<uint8_t> dst, bool stopAtNewline) noexcept
    {
        const size_t limit = dst.size() < count ? dst.size() : count;
        size_t copied      = 0U;
        for (size_t i = 0U; i < limit; ++i) {
            const uint8_t b = data[head];
            head            = (head + 1U) % kPtyBufCapacity;
            --count;
            dst[copied++] = b;
            if (stopAtNewline && (b == static_cast<uint8_t>('\n')))
                break;
        }
        return copied;
    }
};

/// @brief Complete runtime state for one allocated `/dev/ptmx` + `/dev/pts/N` pair.
struct PtySlot {
    /// @brief True while either master or slave reference count remains non-zero.
    bool active { false };
    /// @brief True until `unlockpt()` or `TIOCSPTLCK(0)` unlocks `/dev/pts/N`.
    bool locked { true };
    /// @brief True once at least one slave open has completed on this slot.
    bool slaveEverOpened { false };
    /// @brief True when canonical `VEOF` awaits consumption on an empty read queue.
    bool eofPending { false };
    /// @brief Open File Descriptor (`FD`) reference count for the master side.
    uint32_t masterRefs { 0U };
    /// @brief Open FD reference count for the slave side.
    uint32_t slaveRefs { 0U };
    /// @brief Owner effective user identifier recorded when master opened.
    uint32_t uid { 0U };
    /// @brief Owner effective group identifier recorded when master opened.
    uint32_t gid { 0U };
    /// @brief Unix permission mode bits for `/dev/pts/N` (`0620`).
    uint32_t mode { 0x190U };
    /// @brief Controlling session Process Identifier (`PID`), or zero when unattached.
    int32_t sessionId { 0 };
    /// @brief Foreground process group PID receiving `ISIG` and `SIGWINCH` signals.
    int32_t fgPgid { 0 };
    /// @brief Line discipline settings for this PTY pair.
    PtyTermios termios { };
    /// @brief Terminal window dimensions for this PTY pair.
    PtyWinsize winsize { };
    /// @brief Master-to-slave byte queue carrying cooked or raw terminal input.
    PtyRing m2s { };
    /// @brief Slave-to-master byte queue carrying post-processed output and echo bytes.
    PtyRing s2m { };
    /// @brief Canonical line-editing staging buffer flushed on newline, `VEOL`, or `VEOF`.
    uint8_t canon[kPtyCanonCapacity] { };
    /// @brief Current byte count staged inside `canon`.
    size_t canonCount { 0U };

    /// @brief Reset all queues, flags, and counters to an inactive state.
    constexpr void reset() noexcept
    {
        active          = false;
        locked          = true;
        slaveEverOpened = false;
        eofPending      = false;
        masterRefs      = 0U;
        slaveRefs       = 0U;
        uid             = 0U;
        gid             = 0U;
        mode            = 0x190U;
        sessionId       = 0;
        fgPgid          = 0;
        termios         = PtyTermios::defaults();
        winsize         = PtyWinsize { };
        m2s.clear();
        s2m.clear();
        canonCount = 0U;
    }
};

/// @brief Fixed-capacity Pseudo-Terminal (`PTY`) table and POSIX line discipline engine.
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

private:
    /// @brief Apply `IGNCR`, `ICRNL`, and `INLCR` translations to one master input byte.
    /// @param s Active PTY slot.
    /// @param ch Raw byte written by the master.
    /// @param drop Output set true when the caller discards the byte.
    /// @return Translated input byte.
    static uint8_t translateMasterInput(const PtySlot& s, uint8_t ch, bool& drop) noexcept
    {
        drop = false;
        if (ch == static_cast<uint8_t>('\r')) {
            if ((s.termios.c_iflag & kIgnCr) != 0U) {
                drop = true;
                return ch;
            }
            if ((s.termios.c_iflag & kIcrNl) != 0U)
                return static_cast<uint8_t>('\n');
        } else if ((ch == static_cast<uint8_t>('\n')) && ((s.termios.c_iflag & kInlCr) != 0U)) {
            return static_cast<uint8_t>('\r');
        }
        // else: intentionally unhandled
        return ch;
    }

    /// @brief Check whether `ch` matches an active `ISIG` control character and emit its signal.
    /// @param s Active PTY slot.
    /// @param ch Translated input byte.
    /// @param outSignal Output signal number updated when a signal matches.
    /// @return True when `ch` was consumed as a signal character.
    static bool handleMasterSignal(PtySlot& s, uint8_t ch, uint32_t& outSignal) noexcept
    {
        if (((s.termios.c_lflag & kISig) == 0U) || (ch == 0U))
            return false;
        uint32_t sig = 0U;
        if (ch == s.termios.c_cc[kVIntr])
            sig = 2U;
        else if (ch == s.termios.c_cc[kVQuit])
            sig = 3U;
        else if (ch == s.termios.c_cc[kVSusp])
            sig = 20U;
        if (sig == 0U)
            return false;
        outSignal = sig;
        if ((s.termios.c_lflag & kEcho) != 0U) {
            (void)s.s2m.push(static_cast<uint8_t>('^'));
            (void)s.s2m.push(static_cast<uint8_t>('@' + ch));
        }
        // else: intentionally unhandled
        if ((s.termios.c_lflag & kNoFlsh) == 0U) {
            s.canonCount = 0U;
            s.m2s.clear();
            s.eofPending = false;
        }
        return true;
    }

    /// @brief Erase the last buffered canonical byte and emit `ECHOE` erasure when enabled.
    /// @param s Active PTY slot.
    static void applyCanonicalErase(PtySlot& s) noexcept
    {
        if (s.canonCount == 0U)
            return;
        --s.canonCount;
        if ((s.termios.c_lflag & (kEcho | kEchoE)) == (kEcho | kEchoE)) {
            (void)s.s2m.push(static_cast<uint8_t>('\b'));
            (void)s.s2m.push(static_cast<uint8_t>(' '));
            (void)s.s2m.push(static_cast<uint8_t>('\b'));
        }
    }

    /// @brief Process canonical erase, kill, and end-of-file control bytes.
    /// @param s Active PTY slot.
    /// @param ch Translated input byte.
    /// @return True when `ch` was consumed as a canonical control byte.
    static bool handleCanonicalControl(PtySlot& s, uint8_t ch) noexcept
    {
        if (((ch == s.termios.c_cc[kVErase]) && (ch != 0U)) || (ch == static_cast<uint8_t>('\b'))) {
            applyCanonicalErase(s);
            return true;
        }
        if ((ch == s.termios.c_cc[kVKill]) && (ch != 0U)) {
            if (s.canonCount > 0U) {
                s.canonCount = 0U;
                if ((s.termios.c_lflag & (kEcho | kEchoK)) == (kEcho | kEchoK))
                    pushSlaveOutput(s, static_cast<uint8_t>('\n'));
            }
            return true;
        }
        if ((ch == s.termios.c_cc[kVEof]) && (ch != 0U)) {
            if (s.canonCount > 0U)
                flushCanonical(s);
            else
                s.eofPending = true;
            return true;
        }
        return false;
    }

    /// @brief Buffer, echo, and flush one canonical-mode input byte.
    /// @param s Active PTY slot.
    /// @param ch Translated input byte.
    static void handleCanonicalByte(PtySlot& s, uint8_t ch) noexcept
    {
        if (handleCanonicalControl(s, ch))
            return;
        if (s.canonCount < kPtyCanonCapacity)
            s.canon[s.canonCount++] = ch;
        if ((s.termios.c_lflag & kEcho) != 0U)
            pushSlaveOutput(s, ch);
        else if ((ch == static_cast<uint8_t>('\n')) && ((s.termios.c_lflag & kEchoNl) != 0U))
            pushSlaveOutput(s, ch);
        if ((ch == static_cast<uint8_t>('\n')) || ((s.termios.c_cc[kVEol] != 0U) && (ch == s.termios.c_cc[kVEol])))
            flushCanonical(s);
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

    /// @brief Emit one byte through output processing (`OPOST`/`ONLCR`/`OCRNL`) into `s2m`.
    /// @param s Active PTY slot.
    /// @param ch Byte value emitted from slave write or echo.
    static constexpr void pushSlaveOutput(PtySlot& s, uint8_t ch) noexcept
    {
        if ((s.termios.c_oflag & kOPost) != 0U) {
            if ((ch == static_cast<uint8_t>('\n')) && ((s.termios.c_oflag & kONlCr) != 0U)) {
                (void)s.s2m.push(static_cast<uint8_t>('\r'));
                (void)s.s2m.push(static_cast<uint8_t>('\n'));
                return;
            }
            if ((ch == static_cast<uint8_t>('\r')) && ((s.termios.c_oflag & kOCrNl) != 0U))
                ch = static_cast<uint8_t>('\n');
        }
        (void)s.s2m.push(ch);
    }

    /// @brief Flush staged canonical line bytes into the slave input ring `m2s`.
    /// @param s Active PTY slot.
    static constexpr void flushCanonical(PtySlot& s) noexcept
    {
        for (size_t i = 0U; i < s.canonCount; ++i)
            (void)s.m2s.push(s.canon[i]);
        s.canonCount = 0U;
    }

    /// @brief Fixed array of allocated and free Pseudo-Terminal (`PTY`) pair slots.
    PtySlot m_slots[kMaxPtys] { };
};

} // namespace victorios::sys
