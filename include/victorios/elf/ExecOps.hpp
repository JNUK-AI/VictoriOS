#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/elf/AuxVector.hpp"
#include "victorios/fs/TarArchive.hpp"
#include "victorios/mm/Layout.hpp"
#include "victorios/mm/UserSpace.hpp"
#include "victorios/sched/Thread.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/sys/DispatchGuards.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Pure kernel `ExecImage`, `ForkProcess`, and `ProcSpawn` state transitions.
namespace victorios::elf {

/// @brief Maximum symlink resolution hops allowed during ramdisk `ELF` lookup.
inline constexpr size_t kMaxExecSymlinkHops = 5U;

/// @brief Fixed path buffer capacity for ramdisk `ELF` lookup.
inline constexpr size_t kExecPathCapacity = 256U;

/// @brief Fixed auxiliary vector entry capacity constructed by `buildExecAuxVector`.
inline constexpr size_t kMaxExecAuxEntries = 7U;

/// @brief Minimum `PCID` reserved for forked user processes above kernel and system servers.
inline constexpr uint16_t kForkPcidBase = 7U;

/// @brief Number of distinct `PCID` slots cycled across forked user processes.
inline constexpr uint32_t kForkPcidModulus = 128U;

/// @brief Select dynamic boot staging capacity up to `256 MB` from free memory.
/// @satisfies VICTORIOS-CXXABI-001-02
/// @param freeBytes Total free physical memory bytes reported at boot.
/// @return Selected staging buffer byte size, at least `kFallbackExecImageBytes`.
constexpr uint64_t selectExecStagingBytes(uint64_t freeBytes) noexcept
{
    constexpr uint64_t kTier1024Mb = 1073741824ULL;
    constexpr uint64_t kTier512Mb  = 536870912ULL;
    constexpr uint64_t kTier256Mb  = 268435456ULL;
    constexpr uint64_t kTier128Mb  = 134217728ULL;
    constexpr uint64_t kTier64Mb   = 67108864ULL;
    constexpr uint64_t kTier32Mb   = 33554432ULL;

    if (freeBytes >= kTier1024Mb) {
        return victorios::abi::kMaxExecImageBytes;
    }
    if (freeBytes >= kTier512Mb) {
        return kTier128Mb;
    }
    if (freeBytes >= kTier256Mb) {
        return kTier64Mb;
    }
    if (freeBytes >= kTier128Mb) {
        return kTier32Mb;
    }
    return victorios::abi::kFallbackExecImageBytes;
}

/// @brief Check whether `data` starts with the 4-byte `ELF` magic header and meets minimum length.
/// @satisfies `VICTORIOS-ELF-002-01`
/// @param data Candidate executable payload bytes.
/// @return True when `data` holds at least 64 bytes beginning with `0x7F 'E' 'L' 'F'`.
constexpr bool hasElfHeaderMagic(victorios::types::Span<const uint8_t> data) noexcept
{
    return (data.size() >= 64U) && (data[0] == 0x7FU) && (data[1] == 'E') && (data[2] == 'L') && (data[3] == 'F');
}

/// @brief Append `src` into `dst` without silent truncation, reserving one null-terminator byte.
/// @satisfies `VICTORIOS-ELF-002-01`
/// @param dst Destination path buffer.
/// @param dstLen In/out current byte length inside `dst`.
/// @param cap Total byte capacity of `dst`.
/// @param src Source path fragment to append.
/// @return True when the full fragment fits, or false on overflow or null buffer.
constexpr bool appendBoundedPathStrict(char* dst, size_t& dstLen, size_t cap, victorios::types::StringView src) noexcept
{
    if ((dst == nullptr) || (cap == 0U) || (dstLen >= cap) || (src.size() > (cap - 1U - dstLen)))
        return false;
    for (size_t i = 0U; i < src.size(); ++i)
        dst[dstLen++] = src[i];
    dst[dstLen] = '\0';
    return true;
}

/// @brief Resolve one symbolic-link target relative to `current` without silent truncation.
/// @satisfies `VICTORIOS-ELF-002-01`
/// @param target Symbolic-link target string view.
/// @param current In/out path buffer updated on success.
/// @param curLen In/out byte length of `current`.
/// @return True when the resolved path is non-empty and fits within `kExecPathCapacity`.
inline bool resolveExecSymlinkStep(
    victorios::types::StringView target, char (&current)[kExecPathCapacity], size_t& curLen) noexcept
{
    if (target.empty())
        return false;
    char next[kExecPathCapacity] {};
    size_t nextLen = 0U;
    if (target[0] == '/') {
        size_t tStart = 0U;
        while ((tStart < target.size()) && (target[tStart] == '/'))
            ++tStart;
        if (!appendBoundedPathStrict(next, nextLen, sizeof(next),
                victorios::types::StringView(target.data() + tStart, target.size() - tStart))) {
            return false;
        }
    } else {
        size_t slash = curLen;
        while ((slash > 0U) && (current[slash - 1U] != '/'))
            --slash;
        if (!appendBoundedPathStrict(next, nextLen, sizeof(next), victorios::types::StringView(current, slash))
            || !appendBoundedPathStrict(next, nextLen, sizeof(next), target)) {
            return false;
        }
    }
    if (nextLen == 0U)
        return false;
    for (size_t i = 0U; i < nextLen; ++i)
        current[i] = next[i];
    current[nextLen] = '\0';
    curLen           = nextLen;
    return true;
}

/// @brief Strip leading slashes from `rawPath` and copy the result strictly into `outPath`.
/// @satisfies `VICTORIOS-ELF-002-01`
/// @param rawPath Requested absolute or relative executable path.
/// @param outPath Destination fixed-capacity path buffer.
/// @param outLen Output copied byte length.
/// @return True when the normalised path is non-empty and fits within `kExecPathCapacity`.
constexpr bool copyStrippedExecPath(
    victorios::types::StringView rawPath, char (&outPath)[kExecPathCapacity], size_t& outLen) noexcept
{
    outLen       = 0U;
    size_t start = 0U;
    while ((start < rawPath.size()) && (rawPath[start] == '/'))
        ++start;
    const victorios::types::StringView trimmed(rawPath.data() + start, rawPath.size() - start);
    return !trimmed.empty() && appendBoundedPathStrict(outPath, outLen, kExecPathCapacity, trimmed);
}

/// @brief Resolve a ramdisk path to its embedded `ELF64` byte span within `kMaxExecSymlinkHops` hops.
/// @satisfies `VICTORIOS-ELF-002-01`
/// @param tarSpan Read-only ramdisk `TAR` archive bytes.
/// @param rawPath Requested absolute or relative executable path.
/// @param outSpan Output `ELF64` byte span on success.
/// @return True when a regular `ELF64` image exists at the resolved path.
inline bool resolveTarElfImage(victorios::types::Span<const uint8_t> tarSpan, victorios::types::StringView rawPath,
    victorios::types::Span<const uint8_t>& outSpan) noexcept
{
    char current[kExecPathCapacity] {};
    size_t curLen = 0U;
    if (tarSpan.empty() || !copyStrippedExecPath(rawPath, current, curLen))
        return false;

    for (size_t hop = 0U; hop < kMaxExecSymlinkHops; ++hop) {
        victorios::fs::TarEntryView entry {};
        if (!victorios::fs::TarArchive::findEntry(tarSpan, victorios::types::StringView(current, curLen), entry)
            || entry.isDirectory) {
            return false;
        }
        if (!entry.isSymlink) {
            if (!hasElfHeaderMagic(entry.data))
                return false;
            outSpan = entry.data;
            return true;
        }
        if (!resolveExecSymlinkStep(entry.linkTarget, current, curLen))
            return false;
    }
    return false;
}

/// @brief Arm or clear `pendingSecureExec` `SHA-256` verification state on `target`.
/// @satisfies `VICTORIOS-ELF-002-01`
/// @param target Target Ring-3 thread control block.
/// @param enable True to arm secure-exec with `digestBytes`, or false to disarm and zeroize.
/// @param digestBytes Optional 32-byte expected `SHA-256` digest when `enable` is true.
constexpr void armSecureExecState(
    victorios::sched::ThreadControlBlock& target, bool enable, const uint8_t* digestBytes) noexcept
{
    const bool armed         = enable && (digestBytes != nullptr);
    target.pendingSecureExec = armed;
    target.execVerified      = false;
    for (size_t i = 0U; i < victorios::sys::kSha256DigestBytes; ++i)
        target.expectedExecDigest[i] = static_cast<unsigned char>(armed ? digestBytes[i] : 0U);
}

/// @brief Verify `pendingSecureExec` against `actualDigest`, always zeroing `expectedExecDigest`.
/// @satisfies `VICTORIOS-ELF-002-01`
/// @param cur Active thread completing `ExecImage`.
/// @param needSecureDigest True when `actualDigest` holds a computed `SHA-256` digest.
/// @param actualDigest Computed `SHA-256` digest of the loaded `ELF64` image.
/// @return True when `AT_SECURE` evaluates to 1.
constexpr bool consumeSecureExecState(victorios::sched::ThreadControlBlock& cur, bool needSecureDigest,
    const victorios::sys::Sha256Digest& actualDigest) noexcept
{
    if (!cur.pendingSecureExec) {
        cur.execVerified = false;
        return false;
    }
    victorios::sys::Sha256Digest expected {};
    for (size_t i = 0U; i < victorios::sys::kSha256DigestBytes; ++i) {
        expected.bytes[i]         = cur.expectedExecDigest[i];
        cur.expectedExecDigest[i] = 0U;
    }
    const bool matched    = needSecureDigest && actualDigest.equals(expected);
    cur.execVerified      = matched;
    cur.pendingSecureExec = false;
    return matched;
}

/// @brief Populate the System V `AMD64` auxiliary vector entries for `ExecImage`.
/// @satisfies `VICTORIOS-ELF-002-01`
/// @param elfInfo Main `ELF64` program header and entry metadata.
/// @param interpBias Dynamic linker load bias (`0` for static executables).
/// @param isSecureExec True to set `AT_SECURE = 1`.
/// @param outAuxv Output fixed-capacity auxiliary vector array.
/// @return Number of populated entries (`6` or `7`).
constexpr size_t buildExecAuxVector(const victorios::mm::ElfLoadInfo& elfInfo, uint64_t interpBias, bool isSecureExec,
    AuxEntry (&outAuxv)[kMaxExecAuxEntries]) noexcept
{
    size_t count     = 0U;
    outAuxv[count++] = { kAtPhdr, elfInfo.phdrVaddr };
    outAuxv[count++] = { kAtPhent, elfInfo.phentSize };
    outAuxv[count++] = { kAtPhnum, elfInfo.phnum };
    outAuxv[count++] = { kAtPagesz, victorios::mm::kPageSize4K };
    outAuxv[count++] = { kAtEntry, elfInfo.entryAddress };
    outAuxv[count++] = { kAtSecure, isSecureExec ? 1ULL : 0ULL };
    if (interpBias != 0ULL)
        outAuxv[count++] = { kAtBase, interpBias };
    return count;
}

/// @brief Scrub callee-saved registers and install new `ExecImage` entry registers in `frame`.
/// @satisfies `VICTORIOS-ELF-002-01`
/// @param frame Saved syscall register frame updated in place.
/// @param entryPoint New Ring-3 instruction pointer.
/// @param initialRsp New Ring-3 stack pointer.
constexpr void resetExecReturnFrame(
    victorios::abi::SyscallFrame& frame, uint64_t entryPoint, uint64_t initialRsp) noexcept
{
    frame.userRip    = entryPoint;
    frame.userRsp    = initialRsp;
    frame.userRflags = victorios::abi::kUserRflagsForced;
    frame.rbx        = 0ULL;
    frame.rbp        = 0ULL;
    frame.r12        = 0ULL;
    frame.r13        = 0ULL;
    frame.r14        = 0ULL;
    frame.r15        = 0ULL;
    frame.arg2       = 0ULL;
}

/// @brief Compute the overflow-safe `mmap` cursor above a position-independent executable image.
/// @satisfies `VICTORIOS-ELF-002-02`
/// @param mainBias Base load bias of the main `ET_DYN` image.
/// @param spanSize Page-aligned byte span of the main image.
/// @param randomGapByte Entropy byte choosing a `1..256` page guard gap.
/// @return Next `mmap` cursor clamped to `kUserMmapLimit`.
constexpr uint64_t computeExecLoadCursor(uint64_t mainBias, uint64_t spanSize, uint64_t randomGapByte) noexcept
{
    const uint64_t gap = ((randomGapByte & 0xFFULL) + 1ULL) * victorios::mm::kPageSize4K;
    if ((mainBias >= victorios::mm::kUserMmapLimit) || (spanSize > (victorios::mm::kUserMmapLimit - mainBias)))
        return victorios::mm::kUserMmapLimit;
    const uint64_t imgEnd = mainBias + spanSize;
    if (gap > (victorios::mm::kUserMmapLimit - imgEnd))
        return victorios::mm::kUserMmapLimit;
    return imgEnd + gap;
}

/// @brief Compute a bounded `PCID` in `[7, 134]` for a forked user process.
/// @satisfies `VICTORIOS-ELF-002-02`
/// @param clientSlot Assigned client IPC pool slot index.
/// @return Non-zero `PCID` above reserved kernel and system-server `PCID`s.
constexpr uint16_t computeForkChildPcid(uint32_t clientSlot) noexcept
{
    return static_cast<uint16_t>(kForkPcidBase + (clientSlot % kForkPcidModulus));
}

/// @brief Choose a bounded initial `CPU` affinity for a newly forked or spawned user thread.
/// @satisfies `VICTORIOS-ELF-002-02`
/// @param apSchedEnabled True when application-processor scheduling is active.
/// @param onlineCpus Count of online logical `CPU` cores.
/// @param cpu0QueueCount Number of runnable threads queued on `CPU` 0.
/// @param currentCpu Executing logical `CPU` index.
/// @param rrTicket Monotonic round-robin ticket value.
/// @return Target logical `CPU` index (`0` or strictly smaller than `onlineCpus`).
constexpr uint32_t selectUserThreadAffinityCpu(
    bool apSchedEnabled, uint32_t onlineCpus, size_t cpu0QueueCount, uint32_t currentCpu, uint32_t rrTicket) noexcept
{
    if (!apSchedEnabled || (onlineCpus <= 1U))
        return 0U;
    if ((cpu0QueueCount == 0U) && (currentCpu == 0U))
        return 0U;
    return 1U + (rrTicket % (onlineCpus - 1U));
}

/// @brief Validate Ring-3 `ProcSpawn` entry pointer, stack pointer, and `IA32_FS_BASE` register.
/// @satisfies `VICTORIOS-ELF-002-02`
/// @param callerIsUser True when the calling thread runs in Ring 3.
/// @param entryAddr Requested Ring-3 instruction pointer.
/// @param stackAddr Requested Ring-3 stack pointer.
/// @param fsBase Requested Ring-3 `IA32_FS_BASE` value.
/// @return True when all `ProcSpawn` pointers satisfy canonical user-space bounds.
constexpr bool validateProcSpawnArgs(
    bool callerIsUser, uint64_t entryAddr, uint64_t stackAddr, uint64_t fsBase) noexcept
{
    return callerIsUser && victorios::abi::isCanonicalUserAddress(entryAddr)
        && victorios::abi::isCanonicalUserAddress(stackAddr)
        && victorios::sys::isValidUserFsBase(fsBase, victorios::mm::kUserCanonicalLimit);
}

} // namespace victorios::elf
