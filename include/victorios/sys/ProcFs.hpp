#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/ipc/PlatformProtocol.hpp"
#include "victorios/sys/ProcessTable.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Virtual `/proc` node target classification.
/// @satisfies VICTORIOS-SRV-VFS-001-07
enum class ProcPathKind : uint8_t {
    /// @brief Path does not reside beneath `/proc`.
    None = 0U,
    /// @brief Root `/proc` directory.
    RootDir = 1U,
    /// @brief Global `/proc/stat` CPU counters file.
    Stat = 2U,
    /// @brief Global `/proc/meminfo` memory counters file.
    MemInfo = 3U,
    /// @brief Global `/proc/loadavg` run queue averages file.
    LoadAvg = 4U,
    /// @brief Global `/proc/uptime` elapsed seconds file.
    Uptime = 5U,
    /// @brief Per-process `/proc/<pid>` directory.
    PidDir = 6U,
    /// @brief Per-process `/proc/<pid>/stat` accounting file.
    PidStat = 7U,
    /// @brief Per-process `/proc/<pid>/status` metadata file.
    PidStatus = 8U,
    /// @brief Per-process `/proc/<pid>/cmdline` invocation file.
    PidCmdline = 9U,
    /// @brief Per-process `/proc/<pid>/cwd` symbolic link.
    PidCwd = 10U,
    /// @brief Self-referential `/proc/self` symbolic link.
    SelfLink = 11U,
    /// @brief Per-process `/proc/<pid>/fd` or `/dev/fd` directory.
    PidFdDir = 12U,
    /// @brief Per-process `/proc/<pid>/fd/<n>` or `/dev/fd/<n>` descriptor link.
    PidFdEntry = 13U,
    /// @brief Global `/proc/edac` software `EDAC` telemetry file.
    /// @satisfies VICTORIOS-EDAC-003-03
    Edac = 14U,
    /// @brief Global `/proc/redundancy` redundancy group telemetry file.
    /// @satisfies VICTORIOS-REDUND-003-03
    Redundancy = 15U,
    /// @brief Global `/proc/edac_badram` persisted bad-RAM quarantine list.
    /// @satisfies VICTORIOS-EDAC-004-05
    EdacBadRam = 16U,
    /// @brief Global `/proc/ras` platform `RAS`, `ECAM`, `MSI`, and failover telemetry file.
    /// @satisfies VICTORIOS-SRV-VFS-001-07
    Ras = 17U,
    /// @brief Global `/proc/services` userspace service manager telemetry file.
    /// @satisfies VICTORIOS-SRV-VFS-001-07
    Services = 18U
};

/// @brief Freestanding `/proc` path parser and text formatter for `top`, `ps`, `free`, and `uptime`.
/// @satisfies VICTORIOS-SRV-VFS-001-07
class ProcFs {
public:
    /// @brief Append a null-terminated text slice into `dst` without overflowing `cap`.
    /// @param dst Output character buffer.
    /// @param cap Capacity of `dst` in bytes.
    /// @param pos Current write offset updated in place.
    /// @param text Null-terminated source string.
    static constexpr void appendText(char* dst, size_t cap, size_t& pos, const char* text) noexcept
    {
        if ((dst == nullptr) || (cap == 0U) || (text == nullptr))
            return;
        for (size_t i = 0U; (text[i] != '\0') && ((pos + 1U) < cap); ++i)
            dst[pos++] = text[i];
        dst[pos] = '\0';
    }

    /// @brief Append an unsigned 64-bit integer in base 10 into `dst`.
    /// @param dst Output character buffer.
    /// @param cap Capacity of `dst` in bytes.
    /// @param pos Current write offset updated in place.
    /// @param value Unsigned integer to format.
    static constexpr void appendU64(char* dst, size_t cap, size_t& pos, uint64_t value) noexcept
    {
        if ((dst == nullptr) || (cap == 0U))
            return;
        char rev[24] {};
        size_t len = 0U;
        if (value == 0ULL) {
            rev[len++] = '0';
        } else {
            while ((value > 0ULL) && (len < sizeof(rev))) {
                rev[len++] = static_cast<char>(static_cast<unsigned long long>('0') + (value % 10ULL));
                value /= 10ULL;
            }
        }
        while ((len > 0U) && ((pos + 1U) < cap))
            dst[pos++] = rev[--len];
        dst[pos] = '\0';
    }

    /// @brief Append a signed 64-bit integer in base 10 into `dst`.
    /// @param dst Output character buffer.
    /// @param cap Capacity of `dst` in bytes.
    /// @param pos Current write offset updated in place.
    /// @param value Signed integer to format.
    static constexpr void appendI64(char* dst, size_t cap, size_t& pos, int64_t value) noexcept
    {
        if ((dst == nullptr) || (cap == 0U))
            return;
        if (value < 0LL) {
            appendText(dst, cap, pos, "-");
            const uint64_t mag = static_cast<uint64_t>(-(value + 1LL)) + 1ULL;
            appendU64(dst, cap, pos, mag);
            return;
        }
        appendU64(dst, cap, pos, static_cast<uint64_t>(value));
    }

    /// @brief Append a 16-digit zero-padded lowercase hexadecimal 64-bit value into `dst`.
    /// @param dst Output character buffer.
    /// @param cap Capacity of `dst` in bytes.
    /// @param pos Current write offset updated in place.
    /// @param value 64-bit bitmask to format.
    static constexpr void appendHex64Padded16(char* dst, size_t cap, size_t& pos, uint64_t value) noexcept
    {
        if ((dst == nullptr) || (cap == 0U))
            return;
        static constexpr char kHexDigits[] = "0123456789abcdef";
        for (int shift = 60; (shift >= 0) && ((pos + 1U) < cap); shift -= 4)
            dst[pos++] = kHexDigits[(value >> static_cast<uint32_t>(shift)) & 0xFULL];
        dst[pos] = '\0';
    }

    /// @brief Compare two `StringView` slices for byte-for-byte equality.
    /// @param a First string slice.
    /// @param b Second string slice.
    /// @return True when both views have matching length and bytes.
    static constexpr bool viewEquals(victorios::types::StringView a, victorios::types::StringView b) noexcept
    {
        if (a.size() != b.size())
            return false;
        for (size_t i = 0U; i < a.size(); ++i) {
            if (a[i] != b[i])
                return false;
        }
        return true;
    }

    /// @brief Parse a non-negative base-10 integer slice bounded by `maxVal`.
    /// @param text Input character slice.
    /// @param maxVal Exclusive upper bound for the parsed integer.
    /// @param outVal Output parsed integer value.
    /// @return True when `text` contains only digits and fits strictly below `maxVal`.
    static constexpr bool parseBoundedUint(victorios::types::StringView text, int32_t maxVal, int32_t& outVal) noexcept
    {
        if (text.empty())
            return false;
        int32_t val = 0;
        for (size_t i = 0U; i < text.size(); ++i) {
            const char ch = text[i];
            if ((ch < '0') || (ch > '9'))
                return false;
            val = val * 10 + static_cast<int32_t>(ch - '0');
            if (val >= maxVal)
                return false;
        }
        outVal = val;
        return true;
    }

    /// @brief Parse a `/dev/fd` or `/dev/fd/<n>` path for `callerPid`.
    /// @param normPath Canonical absolute path.
    /// @param callerPid Calling process identifier.
    /// @param outPid Output process identifier on match.
    /// @param outFd Output file descriptor index on match.
    /// @return Classified `ProcPathKind`, or `ProcPathKind::None`.
    static constexpr ProcPathKind parseDevFdPath(
        victorios::types::StringView normPath, int32_t callerPid, int32_t& outPid, int32_t& outFd) noexcept
    {
        if (callerPid <= 0)
            return ProcPathKind::None;
        if (viewEquals(normPath, "/dev/fd")) {
            outPid = callerPid;
            return ProcPathKind::PidFdDir;
        }
        if ((normPath.size() > 8U) && viewEquals(victorios::types::StringView(normPath.data(), 8U), "/dev/fd/")) {
            const victorios::types::StringView fdText(normPath.data() + 8U, normPath.size() - 8U);
            int32_t fdVal = -1;
            if (!parseBoundedUint(fdText, static_cast<int32_t>(kMaxFds), fdVal))
                return ProcPathKind::None;
            outPid = callerPid;
            outFd  = fdVal;
            return ProcPathKind::PidFdEntry;
        }
        return ProcPathKind::None;
    }

    /// @brief Match a global `/proc/<name>` virtual file.
    /// @param rel Path segment after `/proc/`.
    /// @return Matched global `ProcPathKind`, or `ProcPathKind::None`.
    static constexpr ProcPathKind parseProcGlobalPath(victorios::types::StringView rel) noexcept
    {
        if (viewEquals(rel, "stat"))
            return ProcPathKind::Stat;
        if (viewEquals(rel, "meminfo"))
            return ProcPathKind::MemInfo;
        if (viewEquals(rel, "loadavg"))
            return ProcPathKind::LoadAvg;
        if (viewEquals(rel, "uptime"))
            return ProcPathKind::Uptime;
        if (viewEquals(rel, "edac"))
            return ProcPathKind::Edac;
        if (viewEquals(rel, "redundancy"))
            return ProcPathKind::Redundancy;
        if (viewEquals(rel, "edac_badram"))
            return ProcPathKind::EdacBadRam;
        if (viewEquals(rel, "ras"))
            return ProcPathKind::Ras;
        if (viewEquals(rel, "services"))
            return ProcPathKind::Services;
        return ProcPathKind::None;
    }

    /// @brief Match a per-process `/proc/<pid>/<sub>` virtual node.
    /// @param sub Subpath following `/proc/<pid>/`.
    /// @param outFd Output file descriptor index for `fd/<n>` entries.
    /// @return Matched per-process `ProcPathKind`, or `ProcPathKind::None`.
    static constexpr ProcPathKind parseProcPidSubpath(victorios::types::StringView sub, int32_t& outFd) noexcept
    {
        if (viewEquals(sub, "stat"))
            return ProcPathKind::PidStat;
        if (viewEquals(sub, "status"))
            return ProcPathKind::PidStatus;
        if (viewEquals(sub, "cmdline"))
            return ProcPathKind::PidCmdline;
        if (viewEquals(sub, "cwd"))
            return ProcPathKind::PidCwd;
        if (viewEquals(sub, "fd"))
            return ProcPathKind::PidFdDir;
        if ((sub.size() > 3U) && viewEquals(victorios::types::StringView(sub.data(), 3U), "fd/")) {
            const victorios::types::StringView fdText(sub.data() + 3U, sub.size() - 3U);
            int32_t fdVal = -1;
            if (!parseBoundedUint(fdText, static_cast<int32_t>(kMaxFds), fdVal))
                return ProcPathKind::None;
            outFd = fdVal;
            return ProcPathKind::PidFdEntry;
        }
        return ProcPathKind::None;
    }

    /// @brief Resolve a `/proc/<pid>` or `/proc/self` path segment.
    /// @param pidSeg First path component under `/proc/`.
    /// @param callerPid Calling process identifier used for `self`.
    /// @param outPid Output resolved process identifier.
    /// @param outIsSelf Output true when `pidSeg` is `self`.
    /// @return True when `pidSeg` resolves to a positive process identifier.
    static constexpr bool resolveProcPidSegment(
        victorios::types::StringView pidSeg, int32_t callerPid, int32_t& outPid, bool& outIsSelf) noexcept
    {
        outIsSelf = false;
        if (viewEquals(pidSeg, "self")) {
            if (callerPid <= 0)
                return false;
            outPid    = callerPid;
            outIsSelf = true;
            return true;
        }
        int32_t pidVal = 0;
        if (!parseBoundedUint(pidSeg, 100001, pidVal) || (pidVal <= 0))
            return false;
        outPid = pidVal;
        return true;
    }

    /// @brief Parse a canonical `/proc` or `/dev/fd` path resolving `self` via `callerPid`.
    /// @param normPath Canonical absolute path starting with slash `/`.
    /// @param callerPid Calling process identifier used to resolve `/proc/self` and `/dev/fd`.
    /// @param outPid Output process identifier for per-process entries, or zero for global nodes.
    /// @param outFd Output file descriptor index for `PidFdEntry`, or `-1` otherwise.
    /// @return Classified `ProcPathKind`, or `ProcPathKind::None` when outside `/proc` and `/dev/fd`.
    static constexpr ProcPathKind parsePathWithCaller(
        victorios::types::StringView normPath, int32_t callerPid, int32_t& outPid, int32_t& outFd) noexcept
    {
        outPid                       = 0;
        outFd                        = -1;
        const ProcPathKind devFdKind = parseDevFdPath(normPath, callerPid, outPid, outFd);
        if (devFdKind != ProcPathKind::None)
            return devFdKind;
        if (viewEquals(normPath, "/proc"))
            return ProcPathKind::RootDir;
        if ((normPath.size() < 6U) || !viewEquals(victorios::types::StringView(normPath.data(), 6U), "/proc/"))
            return ProcPathKind::None;

        const victorios::types::StringView rel(normPath.data() + 6U, normPath.size() - 6U);
        const ProcPathKind globalKind = parseProcGlobalPath(rel);
        if (globalKind != ProcPathKind::None)
            return globalKind;

        size_t slash = 0U;
        while ((slash < rel.size()) && (rel[slash] != '/'))
            ++slash;
        if (slash == 0U)
            return ProcPathKind::None;

        bool isSelf = false;
        if (!resolveProcPidSegment(victorios::types::StringView(rel.data(), slash), callerPid, outPid, isSelf))
            return ProcPathKind::None;
        if (slash == rel.size())
            return isSelf ? ProcPathKind::SelfLink : ProcPathKind::PidDir;
        return parseProcPidSubpath(
            victorios::types::StringView(rel.data() + slash + 1U, rel.size() - slash - 1U), outFd);
    }

    /// @brief Parse a normalised canonical path into a `ProcPathKind` and optional process identifier.
    /// @param normPath Canonical absolute path starting with slash `/`.
    /// @param outPid Output process identifier for per-process entries, or zero for global nodes.
    /// @return Classified `ProcPathKind`, or `ProcPathKind::None` when outside `/proc`.
    static constexpr ProcPathKind parsePath(victorios::types::StringView normPath, int32_t& outPid) noexcept
    {
        int32_t unusedFd = -1;
        return parsePathWithCaller(normPath, 0, outPid, unusedFd);
    }

    /// @brief Maximum process identifier encodable inside a 24-bit `/proc` backend handle.
    static constexpr int32_t kMaxPackedProcPid = 0xFFFFFE;

    /// @brief Pack a `ProcPathKind` and target process identifier into a 32-bit descriptor backend key.
    /// @param kind Virtual entry kind.
    /// @param pid Process identifier (`0..0xFFFFFE`), or zero for global `/proc` nodes.
    /// @return Non-negative packed 32-bit backend handle stored on `FdEntry::backendId`.
    static constexpr int32_t packHandle(ProcPathKind kind, int32_t pid) noexcept
    {
        return static_cast<int32_t>(
            ((static_cast<uint32_t>(kind) & 0x7FU) << 24U) | (static_cast<uint32_t>(pid) & 0xFFFFFFU));
    }

    /// @brief Unpack a 32-bit `FdEntry::backendId` back into `ProcPathKind` and process identifier.
    /// @param handle Packed backend identifier.
    /// @param outKind Output `ProcPathKind`.
    /// @param outPid Output process identifier value (`0..0xFFFFFF`).
    static constexpr void unpackHandle(int32_t handle, ProcPathKind& outKind, int32_t& outPid) noexcept
    {
        const uint32_t raw = static_cast<uint32_t>(handle);
        outKind            = static_cast<ProcPathKind>((raw >> 24U) & 0x7FU);
        outPid             = static_cast<int32_t>(raw & 0xFFFFFFU);
    }

    /// @brief Format `/proc/stat` CPU counters derived from total ticks and process activity.
    /// @param totalTicks Elapsed monotonic timer ticks (`100` Hz).
    /// @param totalUserTicks Sum of active and exited process user ticks.
    /// @param totalSysTicks Sum of active and exited process kernel ticks.
    /// @param out Destination buffer.
    /// @param cap Capacity of `out` in bytes.
    /// @return Formatted byte length excluding null terminator.
    static size_t renderStat(
        uint64_t totalTicks, uint64_t totalUserTicks, uint64_t totalSysTicks, char* out, size_t cap) noexcept
    {
        size_t pos = 0U;
        const uint64_t idleTicks
            = totalTicks > (totalUserTicks + totalSysTicks) ? (totalTicks - totalUserTicks - totalSysTicks) : 0ULL;
        const char* prefixes[2] = { "cpu  ", "cpu0 " };
        for (size_t i = 0U; i < 2U; ++i) {
            appendText(out, cap, pos, prefixes[i]);
            appendU64(out, cap, pos, totalUserTicks);
            appendText(out, cap, pos, " 0 ");
            appendU64(out, cap, pos, totalSysTicks);
            appendText(out, cap, pos, " ");
            appendU64(out, cap, pos, idleTicks);
            appendText(out, cap, pos, " 0 0 0 0 0 0\n");
        }
        return pos;
    }

    /// @brief Format `/proc/meminfo` lines in kilobytes for `top` and `free`.
    /// @param activeProcs Active running process count estimating used memory.
    /// @param out Destination buffer.
    /// @param cap Capacity of `out` in bytes.
    /// @return Formatted byte length excluding null terminator.
    static size_t renderMemInfo(size_t activeProcs, char* out, size_t cap) noexcept
    {
        const uint64_t totalKb = 524288ULL;
        const uint64_t usedKb  = 32768ULL + static_cast<uint64_t>(activeProcs) * 2048ULL;
        const uint64_t freeKb  = totalKb > usedKb ? (totalKb - usedKb) : 4096ULL;
        size_t pos             = 0U;
        appendText(out, cap, pos, "MemTotal:       ");
        appendU64(out, cap, pos, totalKb);
        appendText(out, cap, pos, " kB\nMemFree:        ");
        appendU64(out, cap, pos, freeKb);
        appendText(out, cap, pos, " kB\nMemAvailable:   ");
        appendU64(out, cap, pos, freeKb);
        appendText(out, cap, pos,
            " kB\nBuffers:             0 kB\nCached:              0 kB\n"
            "SwapTotal:           0 kB\nSwapFree:            0 kB\n");
        return pos;
    }

    /// @brief Format `/proc/loadavg` with running task count and latest process identifier.
    /// @param activeProcs Number of running processes.
    /// @param lastPid Highest active process identifier.
    /// @param out Destination buffer.
    /// @param cap Capacity of `out` in bytes.
    /// @return Formatted byte length excluding null terminator.
    static size_t renderLoadAvg(size_t activeProcs, int32_t lastPid, char* out, size_t cap) noexcept
    {
        size_t pos     = 0U;
        const size_t n = activeProcs > 0U ? activeProcs : 1U;
        appendText(out, cap, pos, "0.00 0.00 0.00 1/");
        appendU64(out, cap, pos, n);
        appendText(out, cap, pos, " ");
        appendI64(out, cap, pos, lastPid > 0 ? lastPid : 1);
        appendText(out, cap, pos, "\n");
        return pos;
    }

    /// @brief Format `/proc/edac_badram` persisted bad-frame lines from quarantined physical addresses.
    /// @param frames Array of page-aligned bad physical frame addresses.
    /// @param count Number of entries in `frames`.
    /// @param out Destination character buffer.
    /// @param cap Byte capacity of `out`.
    /// @return Formatted byte length excluding null terminator.
    /// @satisfies VICTORIOS-EDAC-004-05
    static size_t formatEdacBadRam(const uint64_t* frames, size_t count, char* out, size_t cap) noexcept
    {
        if ((out == nullptr) || (cap == 0U))
            return 0U;
        size_t pos = 0U;
        appendText(out, cap, pos, "# VictoriOS persisted EDAC bad-RAM quarantine list\n");
        if (frames != nullptr) {
            for (size_t i = 0U; i < count; ++i) {
                appendText(out, cap, pos, "bad_frame = 0x");
                appendHex64Padded16(out, cap, pos, frames[i]);
                appendText(out, cap, pos, "\n");
            }
        }
        return pos;
    }

    /// @brief Format `/proc/edac` key-value lines from kernel `EdacTelemetry`.
    /// @param info Snapshot returned by `SyscallNumber::EdacInfo`.
    /// @param out Destination character buffer.
    /// @param cap Byte capacity of `out`.
    /// @return Formatted byte length excluding null terminator.
    /// @satisfies VICTORIOS-EDAC-003-03
    static size_t formatEdacInfo(const victorios::abi::EdacTelemetry& info, char* out, size_t cap) noexcept
    {
        size_t pos = 0U;
        appendText(out, cap, pos, "EdacFlags:          0x");
        appendHex64Padded16(out, cap, pos, info.activeFlags);
        appendText(out, cap, pos, "\nCorrectedErrors:    ");
        appendU64(out, cap, pos, info.totalCe);
        appendText(out, cap, pos, "\nUncorrectableErrors: ");
        appendU64(out, cap, pos, info.totalUe);
        appendText(out, cap, pos, "\nMigratedFrames:     ");
        appendU64(out, cap, pos, info.migratedFrames);
        appendText(out, cap, pos, "\nQuarantinedFrames:  ");
        appendU64(out, cap, pos, info.quarantinedFrames);
        appendText(out, cap, pos, "\nScrubbedPages:      ");
        appendU64(out, cap, pos, info.scrubbedPages);
        appendText(out, cap, pos, "\nTrackedPages:       ");
        appendU64(out, cap, pos, info.trackedPages);
        appendText(out, cap, pos, "\nBootScreenedFrames: ");
        appendU64(out, cap, pos, info.bootScreenedFrames);
        appendText(out, cap, pos, "\nBootBadFrames:      ");
        appendU64(out, cap, pos, info.bootBadFrames);
        appendText(out, cap, pos, "\nStrictTrapSteps:    ");
        appendU64(out, cap, pos, info.strictTrapSteps);
        appendText(out, cap, pos, "\n");
        return pos;
    }

    /// @brief Format `/proc/redundancy` key-value lines from kernel `RedundancyTelemetry`.
    /// @param info Snapshot returned by `SyscallNumber::RedundancyInfo`.
    /// @param out Destination character buffer.
    /// @param cap Byte capacity of `out`.
    /// @return Formatted byte length excluding null terminator.
    /// @satisfies VICTORIOS-REDUND-003-03
    static size_t formatRedundancyInfo(const victorios::abi::RedundancyTelemetry& info, char* out, size_t cap) noexcept
    {
        size_t pos = 0U;
        appendText(out, cap, pos, "RedundancyFlags:    0x");
        appendHex64Padded16(out, cap, pos, info.activeFlags);
        appendText(out, cap, pos, "\nGroupCount:         ");
        appendU64(out, cap, pos, info.groupCount);
        appendText(out, cap, pos, "\nActiveReplicas:     ");
        appendU64(out, cap, pos, info.activeReplicas);
        appendText(out, cap, pos, "\nStandbyReplicas:    ");
        appendU64(out, cap, pos, info.standbyReplicas);
        appendText(out, cap, pos, "\nVotedCommits:       ");
        appendU64(out, cap, pos, info.votedCommits);
        appendText(out, cap, pos, "\nQuorumFailures:     ");
        appendU64(out, cap, pos, info.quorumFailures);
        appendText(out, cap, pos, "\nDivergences:        ");
        appendU64(out, cap, pos, info.divergences);
        appendText(out, cap, pos, "\nFailovers:          ");
        appendU64(out, cap, pos, info.failovers);
        appendText(out, cap, pos, "\nEdacUeCutovers:     ");
        appendU64(out, cap, pos, info.edacUeCutovers);
        appendText(out, cap, pos, "\nSimplexFallbacks:   ");
        appendU64(out, cap, pos, info.simplexFallbacks);
        appendText(out, cap, pos, "\n");
        return pos;
    }

    /// @brief Format `/proc/ras` key-value lines from `PlatformRasSnapshot`.
    /// @param info Snapshot returned by `VfsOp::RasGetReport`.
    /// @param out Destination character buffer.
    /// @param cap Byte capacity of `out`.
    /// @return Formatted byte length excluding null terminator.
    /// @satisfies VICTORIOS-SRV-VFS-001-07
    static size_t formatRasInfo(const victorios::ipc::PlatformRasSnapshot& info, char* out, size_t cap) noexcept
    {
        size_t pos = 0U;
        appendText(out, cap, pos, "EcamBus0:           ");
        appendU64(out, cap, pos, info.ecamBus0);
        appendText(out, cap, pos, "\nEcamUncore:         ");
        appendU64(out, cap, pos, info.ecamUncore);
        appendText(out, cap, pos, "\nIioRasBound:        ");
        appendU64(out, cap, pos, info.iioRasBound);
        appendText(out, cap, pos, "\nPcuRasBound:        ");
        appendU64(out, cap, pos, info.pcuRasBound);
        appendText(out, cap, pos, "\nImcChannels:        ");
        appendU64(out, cap, pos, info.imcChannels);
        appendText(out, cap, pos, "\nIioSeverity:        ");
        appendU64(out, cap, pos, info.iioSeverity);
        appendText(out, cap, pos, "\nImcCorrErrors:      ");
        appendU64(out, cap, pos, info.imcCorrErrors);
        appendText(out, cap, pos, "\nImcMaxTempC:        ");
        appendU64(out, cap, pos, info.imcMaxTempC);
        appendText(out, cap, pos, "\nEhciCount:          ");
        appendU64(out, cap, pos, info.ehciCount);
        appendText(out, cap, pos, "\nGpuCount:           ");
        appendU64(out, cap, pos, info.gpuCount);
        appendText(out, cap, pos, "\nPlatformMsiMask:    0x");
        appendHex64Padded16(out, cap, pos, info.platformMsiMask);
        appendText(out, cap, pos, "\nIrqSlotMask:        0x");
        appendHex64Padded16(out, cap, pos, info.irqSlotMask);
        appendText(out, cap, pos, "\nPlatformIrqCount:   ");
        appendU64(out, cap, pos, info.platformIrqCount);
        appendText(out, cap, pos, "\nUsbHidEvents:       ");
        appendU64(out, cap, pos, info.usbHidEvents);
        appendText(out, cap, pos, "\nPlatformFailovers:  ");
        appendU64(out, cap, pos, info.platformFailovers);
        appendText(out, cap, pos, "\n");
        return pos;
    }

    /// @brief Format `/proc/uptime` as `<seconds>.<centisecs>` pairs from `kTimerHz` ticks.
    /// @param totalTicks Elapsed monotonic timer ticks (`kTimerHz` Hz).
    /// @param out Destination buffer.
    /// @param cap Capacity of `out` in bytes.
    /// @return Formatted byte length excluding null terminator.
    static size_t renderUptime(uint64_t totalTicks, char* out, size_t cap) noexcept
    {
        const uint64_t sec = totalTicks / victorios::abi::kTimerHz;
        const uint64_t cs  = (totalTicks % victorios::abi::kTimerHz) * 100ULL / victorios::abi::kTimerHz;
        size_t pos         = 0U;
        for (size_t i = 0U; i < 2U; ++i) {
            if (i == 1U)
                appendText(out, cap, pos, " ");
            appendU64(out, cap, pos, sec);
            appendText(out, cap, pos, ".");
            if (cs < 10ULL)
                appendText(out, cap, pos, "0");
            appendU64(out, cap, pos, cs);
        }
        appendText(out, cap, pos, "\n");
        return pos;
    }

    /// @brief Format `/proc/<pid>/stat` matching Linux `proc(5)` process scan format.
    /// @param proc Process entry metadata.
    /// @param userTicks User CPU ticks for `proc`.
    /// @param sysTicks Kernel CPU ticks for `proc`.
    /// @param out Destination buffer.
    /// @param cap Capacity of `out` in bytes.
    /// @return Formatted byte length excluding null terminator.
    static size_t renderPidStat(
        const ProcessEntry& proc, uint64_t userTicks, uint64_t sysTicks, char* out, size_t cap) noexcept
    {
        size_t pos = 0U;
        appendI64(out, cap, pos, proc.pid);
        appendText(out, cap, pos, " (");
        appendText(out, cap, pos, proc.comm[0] != '\0' ? proc.comm : "sh");
        appendText(out, cap, pos, proc.state == ProcessState::Zombie ? ") Z " : ") R ");
        appendI64(out, cap, pos, proc.ppid);
        appendText(out, cap, pos, " ");
        appendI64(out, cap, pos, proc.pid);
        appendText(out, cap, pos, " ");
        appendI64(out, cap, pos, proc.pid);
        appendText(out, cap, pos, " 0 0 0 0 0 0 0 ");
        appendU64(out, cap, pos, userTicks);
        appendText(out, cap, pos, " ");
        appendU64(out, cap, pos, sysTicks);
        appendText(out, cap, pos, " 0 0 20 ");
        appendI64(out, cap, pos, proc.niceValue);
        appendText(out, cap, pos, " 1 0 0 4194304 256\n");
        return pos;
    }

    /// @brief Format `/proc/<pid>/status` summary fields for diagnostic inspection.
    /// @param proc Process entry metadata.
    /// @param out Destination buffer.
    /// @param cap Capacity of `out` in bytes.
    /// @param sigIgnMask 64-bit bitmask of signals with disposition `SIG_IGN`.
    /// @return Formatted byte length excluding null terminator.
    static size_t renderPidStatus(const ProcessEntry& proc, char* out, size_t cap, uint64_t sigIgnMask = 0ULL) noexcept
    {
        size_t pos = 0U;
        appendText(out, cap, pos, "Name:\t");
        appendText(out, cap, pos, proc.comm[0] != '\0' ? proc.comm : "sh");
        appendText(out, cap, pos, "\nState:\t");
        appendText(out, cap, pos, proc.state == ProcessState::Zombie ? "Z (zombie)\nPid:\t" : "R (running)\nPid:\t");
        appendI64(out, cap, pos, proc.pid);
        appendText(out, cap, pos, "\nPPid:\t");
        appendI64(out, cap, pos, proc.ppid);
        appendText(out, cap, pos, "\nUid:\t");
        appendU64(out, cap, pos, proc.creds.uid);
        appendText(out, cap, pos, "\t");
        appendU64(out, cap, pos, proc.creds.euid);
        appendText(out, cap, pos, "\t");
        appendU64(out, cap, pos, proc.creds.suid);
        appendText(out, cap, pos, "\t");
        appendU64(out, cap, pos, proc.creds.euid);
        appendText(out, cap, pos, "\nGid:\t");
        appendU64(out, cap, pos, proc.creds.gid);
        appendText(out, cap, pos, "\t");
        appendU64(out, cap, pos, proc.creds.egid);
        appendText(out, cap, pos, "\t");
        appendU64(out, cap, pos, proc.creds.sgid);
        appendText(out, cap, pos, "\t");
        appendU64(out, cap, pos, proc.creds.egid);
        appendText(out, cap, pos, "\nVmSize:\t    4096 kB\nVmRSS:\t    1024 kB\nSigIgn:\t");
        appendHex64Padded16(out, cap, pos, sigIgnMask);
        appendText(out, cap, pos, "\n");
        return pos;
    }

    /// @brief Format `/proc/<pid>/cmdline` null-terminated command string.
    /// @param proc Process entry metadata.
    /// @param out Destination buffer.
    /// @param cap Capacity of `out` in bytes.
    /// @return Formatted byte length including trailing null byte.
    static size_t renderPidCmdline(const ProcessEntry& proc, char* out, size_t cap) noexcept
    {
        size_t pos = 0U;
        appendText(out, cap, pos, proc.comm[0] != '\0' ? proc.comm : "sh");
        if (pos + 1U < cap)
            out[pos++] = '\0';
        return pos;
    }

    /// @brief Output metadata for one `/proc` root directory entry.
    /// @satisfies VICTORIOS-SRV-VFS-001-07
    struct RootEntryOut {
        /// @brief Destination filename buffer.
        char* name { nullptr };
        /// @brief Byte capacity of `name`.
        size_t cap { 0U };
        /// @brief True when the entry represents a process directory.
        bool isDir { false };
        /// @brief Synthetic inode number for the entry.
        uint64_t inode { 0ULL };
    };

    /// @brief Return entry `entryIndex` inside `/proc` (fixed files and active PIDs).
    /// @param procs Active POSIX process table.
    /// @param entryIndex Zero-based directory cursor index.
    /// @param out Output buffer and metadata for the directory entry.
    /// @return Name byte length, zero at end of directory, or negative errno on error.
    static int64_t listRootEntry(const ProcessTable& procs, size_t entryIndex, RootEntryOut& out) noexcept
    {
        if ((out.name == nullptr) || (out.cap < 16U))
            return victorios::abi::kErrInvalidArg;
        static constexpr const char* kFixedNames[9]
            = { "stat", "meminfo", "loadavg", "uptime", "edac", "redundancy", "edac_badram", "ras", "services" };
        if (entryIndex < 9U) {
            size_t pos = 0U;
            appendText(out.name, out.cap, pos, kFixedNames[entryIndex]);
            out.isDir = false;
            out.inode = 9000ULL + entryIndex;
            return static_cast<int64_t>(pos);
        }

        size_t pidOrdinal = entryIndex - 9U;
        for (size_t i = 0U; i < kMaxProcesses; ++i) {
            const ProcessEntry* entry = procs.entryAt(i);
            if ((entry == nullptr)
                || ((entry->state != ProcessState::Running) && (entry->state != ProcessState::Zombie))) {
                continue;
            }
            if (pidOrdinal == 0U) {
                size_t pos = 0U;
                appendI64(out.name, out.cap, pos, entry->pid);
                out.isDir = true;
                out.inode = 10000ULL + static_cast<uint64_t>(entry->pid);
                return static_cast<int64_t>(pos);
            }
            --pidOrdinal;
        }
        return 0LL;
    }

    /// @brief Return entry `entryIndex` inside `/proc/<pid>` (`stat`, `status`, `cmdline`, `cwd`, `fd`).
    /// @param pid Owning process identifier.
    /// @param entryIndex Zero-based directory cursor index.
    /// @param outName Destination filename buffer.
    /// @param outCap Byte capacity of `outName`.
    /// @param outInode Output synthetic inode number.
    /// @return Name byte length, zero at end of directory, or negative errno on error.
    static int64_t listPidEntry(
        int32_t pid, size_t entryIndex, char* outName, size_t outCap, uint64_t& outInode) noexcept
    {
        if ((outName == nullptr) || (outCap < 16U))
            return victorios::abi::kErrInvalidArg;
        static constexpr const char* kPidFiles[5] = { "stat", "status", "cmdline", "cwd", "fd" };
        if (entryIndex >= 5U)
            return 0LL;
        size_t pos = 0U;
        appendText(outName, outCap, pos, kPidFiles[entryIndex]);
        outInode = 10000ULL + static_cast<uint64_t>(pid) * 16ULL + entryIndex;
        return static_cast<int64_t>(pos);
    }

    /// @brief Return entry `entryIndex` inside `/proc/<pid>/fd` or `/dev/fd`.
    /// @param fds Process open file descriptor table.
    /// @param entryIndex Zero-based cursor index across open descriptors.
    /// @param outName Destination filename buffer receiving the decimal descriptor number.
    /// @param outCap Byte capacity of `outName`.
    /// @param outInode Output synthetic inode number.
    /// @return Name byte length, zero at end of directory, or negative errno on error.
    static int64_t listPidFdEntry(
        const FdTable& fds, size_t entryIndex, char* outName, size_t outCap, uint64_t& outInode) noexcept
    {
        if ((outName == nullptr) || (outCap < 16U))
            return victorios::abi::kErrInvalidArg;
        size_t seen = 0U;
        for (int32_t fd = 0; fd < static_cast<int32_t>(kMaxFds); ++fd) {
            if (fds.getConst(fd) == nullptr)
                continue;
            if (seen == entryIndex) {
                size_t pos = 0U;
                appendI64(outName, outCap, pos, fd);
                outInode = 20000ULL + static_cast<uint64_t>(fd);
                return static_cast<int64_t>(pos);
            }
            ++seen;
        }
        return 0LL;
    }
};

} // namespace victorios::sys
