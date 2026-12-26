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
/// @satisfies VICTORIOS-SRV-POSIX-001-19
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
/// @satisfies VICTORIOS-SRV-POSIX-001-19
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
    uint8_t c_cc[kPtyNccs] {};
    /// @brief Configured input baud rate code.
    uint32_t c_ibaud { 15U };
    /// @brief Configured output baud rate code.
    uint32_t c_obaud { 15U };

    /// @brief Return canonical POSIX terminal defaults (`8N1`, `ICRNL`, `OPOST | ONLCR`, `ECHO | ICANON | ISIG`).
    /// @return Initialised PtyTermios instance.
    static constexpr PtyTermios defaults() noexcept
    {
        PtyTermios t {};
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
/// @satisfies VICTORIOS-SRV-POSIX-001-19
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
/// @satisfies VICTORIOS-SRV-POSIX-001-19
struct PtyRing {
    /// @brief Circular byte storage array.
    uint8_t data[kPtyBufCapacity] {};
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
/// @satisfies VICTORIOS-SRV-POSIX-001-19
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
    PtyTermios termios {};
    /// @brief Terminal window dimensions for this PTY pair.
    PtyWinsize winsize {};
    /// @brief Master-to-slave byte queue carrying cooked or raw terminal input.
    PtyRing m2s {};
    /// @brief Slave-to-master byte queue carrying post-processed output and echo bytes.
    PtyRing s2m {};
    /// @brief Canonical line-editing staging buffer flushed on newline, `VEOL`, or `VEOF`.
    uint8_t canon[kPtyCanonCapacity] {};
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
        winsize         = PtyWinsize {};
        m2s.clear();
        s2m.clear();
        canonCount = 0U;
    }
};

/// @brief Stateless line-discipline helpers for Pseudo-Terminal (`PTY`) input and output.
/// @satisfies VICTORIOS-SRV-POSIX-001-19
struct PtyLineDiscipline {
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
};

} // namespace victorios::sys
