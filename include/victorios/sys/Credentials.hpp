#pragma once

#include "victorios/abi/Syscall.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Maximum supplementary group identifiers tracked per process (`NGROUPS_MAX` bound).
inline constexpr uint32_t kMaxGroups = 16U;

/// @brief Root user identifier that bypasses Discretionary Access Control (`DAC`) checks.
inline constexpr uint32_t kRootUid = 0U;

/// @brief Sentinel identifier meaning "preserve current value" in ownership calls.
inline constexpr uint32_t kNoId = 0xFFFFFFFFU;

/// @brief Read access bit used by `access()` and `faccessat()` masks.
inline constexpr uint32_t kAccessRead = 4U;

/// @brief Write access bit used by `access()` and `faccessat()` masks.
inline constexpr uint32_t kAccessWrite = 2U;

/// @brief Execute access bit used by `access()` and `faccessat()` masks.
inline constexpr uint32_t kAccessExec = 1U;

/// @brief Set-user-ID mode bit (`S_ISUID`).
inline constexpr uint32_t kModeSetUid = 04000U;

/// @brief Set-group-ID mode bit (`S_ISGID`).
inline constexpr uint32_t kModeSetGid = 02000U;

/// @brief Sticky bit mode bit (`S_ISVTX`) restricting directory removal.
inline constexpr uint32_t kModeSticky = 01000U;

/// @brief Per-process POSIX credentials: real, effective, and saved user and group identifiers.
struct ProcessCredentials {
    /// @brief Real user identifier set at login.
    uint32_t uid { kRootUid };
    /// @brief Effective user identifier used for access checks.
    uint32_t euid { kRootUid };
    /// @brief Saved set-user identifier restored by privileged transitions.
    uint32_t suid { kRootUid };
    /// @brief Real group identifier set at login.
    uint32_t gid { kRootUid };
    /// @brief Effective group identifier used for access checks.
    uint32_t egid { kRootUid };
    /// @brief Saved set-group identifier restored by privileged transitions.
    uint32_t sgid { kRootUid };
    /// @brief Count of valid entries in `groups`.
    uint32_t ngroups { 0U };
    /// @brief Supplementary group identifier list.
    uint32_t groups[kMaxGroups] { };

    /// @brief Check whether the effective user identifier is root.
    /// @return True when `euid == 0`.
    constexpr bool isRoot() const noexcept { return euid == kRootUid; }

    /// @brief Check whether `gid` appears in the supplementary group list or matches `egid`.
    /// @param gid Group identifier to test.
    /// @return True when the process belongs to `gid`.
    constexpr bool inGroup(uint32_t gid) const noexcept
    {
        if (gid == egid || gid == this->gid)
            return true;
        for (uint32_t i = 0U; i < ngroups && i < kMaxGroups; ++i) {
            if (groups[i] == gid)
                return true;
        }
        return false;
    }

    /// @brief Build the default root credential set with no supplementary groups.
    /// @return ProcessCredentials with every identifier equal to zero.
    static constexpr ProcessCredentials root() noexcept
    {
        ProcessCredentials creds { };
        creds.uid = kRootUid;
        creds.euid = kRootUid;
        creds.suid = kRootUid;
        creds.gid = kRootUid;
        creds.egid = kRootUid;
        creds.sgid = kRootUid;
        creds.ngroups = 0U;
        return creds;
    }
};

/// @brief Default root credentials used when no caller credentials are supplied.
inline constexpr ProcessCredentials kRootCreds = ProcessCredentials::root();

/// @brief Evaluate a `DAC` permission check against file mode, owner, and group.
/// @param creds Caller credentials using the effective identifiers.
/// @param mode Full Unix mode word; only the `0777` permission bits are inspected.
/// @param fileUid Owner user identifier of the target file.
/// @param fileGid Owner group identifier of the target file.
/// @param accessMask Bitmask of `kAccessRead`, `kAccessWrite`, and `kAccessExec`.
/// @return True when every requested access bit is granted.
constexpr bool checkFileAccess(const ProcessCredentials& creds, uint32_t mode, uint32_t fileUid,
    uint32_t fileGid, uint32_t accessMask) noexcept
{
    if (accessMask == 0U)
        return true;
    if (creds.euid == kRootUid) {
        if ((accessMask & kAccessExec) != 0U && (mode & 0111U) == 0U)
            return false;
        return true;
    }
    uint32_t shift = 0U;
    if (creds.euid == fileUid) {
        shift = 6U;
    } else if (creds.inGroup(fileGid)) {
        shift = 3U;
    }
    const uint32_t bits = (mode >> shift) & 7U;
    return (accessMask & ~bits) == 0U;
}

/// @brief Apply the sticky-bit (`S_ISVTX`) removal rule for a directory entry.
/// @param creds Caller credentials using the effective user identifier.
/// @param dirMode Mode word of the parent directory.
/// @param dirUid Owner user identifier of the parent directory.
/// @param fileUid Owner user identifier of the entry being removed.
/// @return True when the caller can unlink or remove the entry.
constexpr bool canRemoveInDir(const ProcessCredentials& creds, uint32_t dirMode, uint32_t dirUid,
    uint32_t fileUid) noexcept
{
    if (creds.isRoot())
        return true;
    if ((dirMode & kModeSticky) == 0U)
        return true;
    return creds.euid == fileUid || creds.euid == dirUid;
}

/// @brief Kind of identifier transition requested through `PosixOp::SetCreds`.
enum class CredChange : uint64_t {
    /// @brief `setuid()` transition applying real, effective, and saved user IDs.
    SetUid = 0ULL,
    /// @brief `seteuid()` transition applying only the effective user ID.
    SetEuid = 1ULL,
    /// @brief `setgid()` transition applying real, effective, and saved group IDs.
    SetGid = 2ULL,
    /// @brief `setegid()` transition applying only the effective group ID.
    SetEgid = 3ULL,
    /// @brief `setreuid()` transition applying real and effective user IDs.
    SetReuid = 4ULL,
    /// @brief `setregid()` transition applying real and effective group IDs.
    SetRegid = 5ULL
};

/// @brief Apply a POSIX identifier transition to `creds` following privilege rules.
/// @param creds Mutable credential set receiving the transition.
/// @param change Requested transition kind.
/// @param a First argument (new real or effective identifier, or `kNoId`).
/// @param b Second argument (new effective identifier for `setreuid`/`setregid`).
/// @return Zero on success, or `kErrPerm` when the unprivileged caller lacks rights.
constexpr int64_t applyCredChange(ProcessCredentials& creds, CredChange change, uint32_t a,
    uint32_t b) noexcept
{
    const bool privUid = creds.euid == kRootUid;
    const bool privGid = privUid || creds.egid == kRootUid;
    switch (change) {
    case CredChange::SetUid:
        if (privUid) {
            creds.uid = a;
            creds.euid = a;
            creds.suid = a;
            return 0LL;
        }
        if (a == creds.uid || a == creds.suid) {
            creds.euid = a;
            return 0LL;
        }
        return victorios::abi::kErrPerm;
    case CredChange::SetEuid:
        if (privUid || a == creds.uid || a == creds.euid || a == creds.suid) {
            creds.euid = a;
            return 0LL;
        }
        return victorios::abi::kErrPerm;
    case CredChange::SetGid:
        if (privGid) {
            creds.gid = a;
            creds.egid = a;
            creds.sgid = a;
            return 0LL;
        }
        if (a == creds.gid || a == creds.sgid) {
            creds.egid = a;
            return 0LL;
        }
        return victorios::abi::kErrPerm;
    case CredChange::SetEgid:
        if (privGid || a == creds.gid || a == creds.egid || a == creds.sgid) {
            creds.egid = a;
            return 0LL;
        }
        return victorios::abi::kErrPerm;
    case CredChange::SetReuid: {
        const bool realOk = a == kNoId || privUid || a == creds.uid || a == creds.euid
            || a == creds.suid;
        const bool effOk = b == kNoId || privUid || b == creds.uid || b == creds.euid
            || b == creds.suid;
        if (!realOk || !effOk)
            return victorios::abi::kErrPerm;
        if (a != kNoId) {
            creds.uid = a;
            if (!privUid)
                creds.suid = a;
        }
        if (b != kNoId)
            creds.euid = b;
        return 0LL;
    }
    case CredChange::SetRegid: {
        const bool realOk = a == kNoId || privGid || a == creds.gid || a == creds.egid
            || a == creds.sgid;
        const bool effOk = b == kNoId || privGid || b == creds.gid || b == creds.egid
            || b == creds.sgid;
        if (!realOk || !effOk)
            return victorios::abi::kErrPerm;
        if (a != kNoId) {
            creds.gid = a;
            if (!privGid)
                creds.sgid = a;
        }
        if (b != kNoId)
            creds.egid = b;
        return 0LL;
    }
    default:
        return victorios::abi::kErrInvalidArg;
    }
}

} // namespace victorios::sys
