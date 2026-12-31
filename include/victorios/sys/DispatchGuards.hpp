#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Page size constant used by dispatch guard calculations.
inline constexpr uint64_t kDispatchPageSize = 4096ULL;

/// @brief Raw socket type constant matching `SOCK_RAW`.
inline constexpr int32_t kDispatchSockRaw = 3;

/// @brief Lowest unprivileged Internet port number.
inline constexpr uint16_t kDispatchPrivilegedPortLimit = 1024U;

/// @brief `VmProtect` extension flag sealing `PT_GNU_RELRO` pages permanently read-only.
inline constexpr uint64_t kVmProtSealRelro = 0x8ULL;

/// @brief Check whether a caller can signal or reschedule a target thread.
/// @satisfies `VICTORIOS-SEC-DISP-001-01`
/// @param isPosixServer True when the caller is `posix.elf`.
/// @param callerTgid Caller thread-group identifier.
/// @param targetTgid Target thread-group identifier.
/// @param targetIsUser True when the target runs in Ring 3.
/// @param targetIsSystemServer True when the target runs a protected Ring-3 system server.
/// @return True when the request is authorised.
constexpr bool canCallerTargetTid(bool isPosixServer, uint64_t callerTgid, uint64_t targetTgid, bool targetIsUser,
    bool targetIsSystemServer = false) noexcept
{
    if (!targetIsUser || targetIsSystemServer)
        return false;
    return isPosixServer || ((callerTgid != 0ULL) && (callerTgid == targetTgid));
}

/// @brief Check whether normalised `candidate` lies strictly beneath normalised `ancestor`.
/// @satisfies `VICTORIOS-SEC-DISP-001-01`
/// @param candidate Candidate normalised destination path.
/// @param ancestor Normalised source directory path.
/// @return True when `candidate` is a strict subdirectory path beneath `ancestor`.
constexpr bool isStrictDescendantPath(
    victorios::types::StringView candidate, victorios::types::StringView ancestor) noexcept
{
    if (ancestor.empty() || (candidate.size() <= ancestor.size()))
        return false;
    if ((ancestor.size() == 1U) && (ancestor[0] == '/'))
        return candidate[0] == '/';
    for (size_t i = 0U; i < ancestor.size(); ++i) {
        if (candidate[i] != ancestor[i])
            return false;
    }
    return candidate[ancestor.size()] == '/';
}

/// @brief Validate an anonymous `VmMap` size and `W^X` protection mask.
/// @satisfies `VICTORIOS-SEC-DISP-001-01`
/// @param sizeBytes Requested mapping size in bytes.
/// @param prot Protection bitmask (`1=R`, `2=W`, `4=X`).
/// @param maxBytes Maximum allowed mapping size in bytes.
/// @return True when the size and protection flags obey `W^X`.
constexpr bool isValidVmMapRequest(uint64_t sizeBytes, uint64_t prot, uint64_t maxBytes) noexcept
{
    if ((sizeBytes == 0ULL) || (sizeBytes > maxBytes))
        return false;
    if ((prot & ~7ULL) != 0ULL)
        return false;
    return (prot & 6ULL) != 6ULL;
}

/// @brief Validate a `VmProtect` span and `W^X` protection mask.
/// @satisfies `VICTORIOS-SEC-DISP-001-01`
/// @param sizeBytes Requested range length in bytes.
/// @param prot Protection bitmask (`1=R`, `2=W`, `4=X`, `0=NONE`, `0x9=R|SEAL_RELRO`).
/// @param maxSpan Maximum allowed range span in bytes.
/// @return True when the range and protection mask obey `W^X` and sealing rules.
constexpr bool isValidVmProtectRequest(uint64_t sizeBytes, uint64_t prot, uint64_t maxSpan) noexcept
{
    if ((sizeBytes == 0ULL) || (sizeBytes > maxSpan))
        return false;
    if ((prot & kVmProtSealRelro) != 0ULL)
        return prot == (1ULL | kVmProtSealRelro);
    if ((prot & ~7ULL) != 0ULL)
        return false;
    return (prot & 6ULL) != 6ULL;
}

/// @brief Validate a Ring-0 `RLIMIT_AS` or `RLIMIT_MEMLOCK` update against its hard ceiling.
/// @satisfies `VICTORIOS-SEC-DISP-001-01`
/// @param newCur Requested soft limit.
/// @param newMax Requested hard limit.
/// @param hardCeiling Existing Ring-0 hard-limit ceiling for the target process.
/// @param isPosixServer True when `posix.elf` authoritatively applies a validated update.
/// @return True when the update obeys ordering and hard-ceiling authorisation.
constexpr bool canApplyKernelRlimit(uint64_t newCur, uint64_t newMax, uint64_t hardCeiling, bool isPosixServer) noexcept
{
    if (newCur > newMax)
        return false;
    return isPosixServer || (newMax <= hardCeiling);
}

/// @brief Check whether `callerIsRoot` can select scheduler `policy`.
/// @satisfies `VICTORIOS-SEC-DISP-001-01`
/// @param policy Requested scheduling policy identifier.
/// @param callerIsRoot True when caller holds root credentials.
/// @return True when the policy is valid and authorised.
constexpr bool isValidSchedulerPolicy(uint32_t policy, bool callerIsRoot) noexcept
{
    if (policy == 0U)
        return true;
    if ((policy == 1U) || (policy == 2U) || (policy == 4U))
        return callerIsRoot;
    return false;
}

/// @brief Compute 4 kB backing pages for `SHM` growth without integer wraparound.
/// @satisfies `VICTORIOS-SEC-DISP-001-01`
/// @param newLen Requested object size in bytes.
/// @param maxPages Maximum allowed backing page count.
/// @param outPages Output required 4 kB page count.
/// @return True when `newLen` fits within `maxPages * 4096`.
constexpr bool computeShmBackingPages(uint64_t newLen, uint64_t maxPages, uint64_t& outPages) noexcept
{
    outPages = 0ULL;
    if (maxPages > UINT64_MAX / kDispatchPageSize)
        return false;
    if (newLen > maxPages * kDispatchPageSize)
        return false;
    outPages = (newLen / kDispatchPageSize) + ((newLen % kDispatchPageSize) != 0ULL ? 1ULL : 0ULL);
    return true;
}

/// @brief Check whether a caller can inspect `/proc/<targetPid>` entries.
/// @satisfies `VICTORIOS-SEC-DISP-001-01`
/// @param callerPid Caller process identifier.
/// @param targetPid Target process identifier.
/// @param callerIsRoot True when caller holds root credentials.
/// @return True when access is allowed.
constexpr bool canAccessProcPid(uint32_t callerPid, uint32_t targetPid, bool callerIsRoot) noexcept
{
    return callerIsRoot || ((callerPid != 0U) && (callerPid == targetPid));
}

/// @brief Check whether a caller can create a socket of type `sockType`.
/// @satisfies `VICTORIOS-SEC-DISP-001-01`
/// @param sockType Base socket type without `SOCK_NONBLOCK`/`SOCK_CLOEXEC` flags.
/// @param callerIsRoot True when caller holds root credentials.
/// @return True when creation is authorised.
constexpr bool canCreateSocketType(int32_t sockType, bool callerIsRoot) noexcept
{
    return (sockType != kDispatchSockRaw) || callerIsRoot;
}

/// @brief Check whether a caller can bind an `AF_INET` port number.
/// @satisfies `VICTORIOS-SEC-DISP-001-03`
/// @param port Host-order `AF_INET` port number (`0` requests ephemeral allocation).
/// @param callerIsRoot True when caller holds root credentials.
/// @return True when binding is authorised.
constexpr bool canBindInetPort(uint16_t port, bool callerIsRoot) noexcept
{
    return (port == 0U) || (port >= kDispatchPrivilegedPortLimit) || callerIsRoot;
}

/// @brief Validate a `setrlimit` transition for soft and hard limits.
/// @satisfies `VICTORIOS-SEC-DISP-001-03`
/// @param newCur Requested soft limit (`rlim_cur`).
/// @param newMax Requested hard limit (`rlim_max`).
/// @param oldMax Existing hard limit (`rlim_max`).
/// @param callerIsRoot True when caller holds root credentials.
/// @return True when the transition is valid and authorised.
constexpr bool canUpdateRlimit(uint64_t newCur, uint64_t newMax, uint64_t oldMax, bool callerIsRoot) noexcept
{
    if (newCur > newMax)
        return false;
    return callerIsRoot || (newMax <= oldMax);
}

/// @brief Compute overflow-safe page bounds for `PT_GNU_RELRO` protection.
/// @satisfies `VICTORIOS-SEC-DISP-001-03`
/// @param relroVaddr Unbiased `PT_GNU_RELRO` virtual start address.
/// @param relroMemsz `PT_GNU_RELRO` memory size in bytes.
/// @param exactLoadMatch True when a dedicated `PT_LOAD` matches `[vaddr, memsz)`.
/// @param outStart Output page-aligned starting virtual offset.
/// @param outEnd Output page-aligned exclusive ending virtual offset.
/// @return True when bounds do not overflow; `outStart >= outEnd` means empty range.
constexpr bool computeRelroProtectionBounds(
    uint64_t relroVaddr, uint64_t relroMemsz, bool exactLoadMatch, uint64_t& outStart, uint64_t& outEnd) noexcept
{
    outStart = 0ULL;
    outEnd   = 0ULL;
    if (relroMemsz == 0ULL)
        return true;
    if (relroVaddr > UINT64_MAX - relroMemsz)
        return false;
    const uint64_t end = relroVaddr + relroMemsz;
    if (exactLoadMatch && (end > UINT64_MAX - (kDispatchPageSize - 1ULL)))
        return false;
    const uint64_t pageMask = kDispatchPageSize - 1ULL;
    outStart                = relroVaddr & ~pageMask;
    outEnd                  = exactLoadMatch ? ((end + pageMask) & ~pageMask) : (end & ~pageMask);
    return true;
}

/// @brief Check whether absolute normalised `path` stays confined inside `rootDir`.
/// @satisfies `VICTORIOS-SEC-DISP-001-03`
/// @param path Absolute normalised path to validate.
/// @param rootDir Process `chroot` root directory prefix.
/// @return True when `path` equals `rootDir` or lies strictly beneath it.
constexpr bool isPathWithinRoot(victorios::types::StringView path, victorios::types::StringView rootDir) noexcept
{
    if (rootDir.empty() || ((rootDir.size() == 1U) && (rootDir[0] == '/')))
        return true;
    if (path.size() < rootDir.size())
        return false;
    for (size_t i = 0U; i < rootDir.size(); ++i) {
        if (path[i] != rootDir[i])
            return false;
    }
    return (path.size() == rootDir.size()) || (path[rootDir.size()] == '/');
}

/// @brief Check whether a `ProcSpawn` `IA32_FS_BASE` address is canonical for Ring 3.
/// @satisfies `VICTORIOS-SEC-DISP-001-03`
/// @param fsBase Candidate user `FS` base register value.
/// @param canonicalLimit Exclusive upper canonical user address limit.
/// @return True when `fsBase` lies strictly below `canonicalLimit`.
constexpr bool isValidUserFsBase(uint64_t fsBase, uint64_t canonicalLimit) noexcept
{
    return fsBase < canonicalLimit;
}

/// @brief Map a Ring-3 CPU exception vector (`0..31`) to a POSIX signal and code.
/// @satisfies `VICTORIOS-SEC-DISP-001-03`
/// @param vector Hardware exception vector number.
/// @param outSig Output POSIX signal number.
/// @param outCode Output signal code (`si_code`).
/// @return True when `vector` is a CPU exception (`< 32`).
constexpr bool mapUserExceptionToSignal(uint64_t vector, int32_t& outSig, int32_t& outCode) noexcept
{
    constexpr uint32_t kFatalSystemMask = (1U << 2U) | (1U << 8U) | (1U << 18U);
    if ((vector >= 32ULL) || ((kFatalSystemMask & (1U << static_cast<uint32_t>(vector))) != 0U)) {
        outSig  = 0;
        outCode = 0;
        return false;
    }
    if ((vector >= 4ULL) && (vector <= 7ULL)) {
        outSig  = 4;
        outCode = 1;
        return true;
    }
    switch (vector) {
    case 0ULL:
    case 16ULL:
    case 19ULL:
        outSig  = 8;
        outCode = 1;
        return true;
    case 1ULL:
        outSig  = 5;
        outCode = 2;
        return true;
    case 3ULL:
        outSig  = 5;
        outCode = 1;
        return true;
    case 17ULL:
        outSig  = 7;
        outCode = 1;
        return true;
    default:
        outSig  = 11;
        outCode = 1;
        return true;
    }
}

} // namespace victorios::sys
