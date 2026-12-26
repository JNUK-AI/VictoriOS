#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

#ifndef VICTORIOS_ALLOW_UNSIGNED_WRAP
#if defined(__clang__)
#define VICTORIOS_ALLOW_UNSIGNED_WRAP [[clang::no_sanitize("unsigned-integer-overflow")]]
#else
#define VICTORIOS_ALLOW_UNSIGNED_WRAP
#endif
#endif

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
inline constexpr uint32_t kModeSetUid = 0x800U;

/// @brief Set-group-ID mode bit (`S_ISGID`).
inline constexpr uint32_t kModeSetGid = 0x400U;

/// @brief Sticky bit mode bit (`S_ISVTX`) restricting directory removal.
inline constexpr uint32_t kModeSticky = 0x200U;

/// @brief Per-process POSIX credentials: real, effective, and saved user and group identifiers.
/// @satisfies VICTORIOS-SRV-POSIX-001-02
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
    uint32_t groups[kMaxGroups] {};

    /// @brief Check whether the effective user identifier is root.
    /// @return True when `euid == 0`.
    constexpr bool isRoot() const noexcept
    {
        return euid == kRootUid;
    }

    /// @brief Check whether `gid` appears in the supplementary group list or matches `egid`.
    /// @param gid Group identifier to test.
    /// @return True when the process belongs to `gid`.
    constexpr bool inGroup(uint32_t gid) const noexcept
    {
        if ((gid == egid) || (gid == this->gid))
            return true;
        for (uint32_t i = 0U; (i < ngroups) && (i < kMaxGroups); ++i) {
            if (groups[i] == gid)
                return true;
        }
        return false;
    }

    /// @brief Build the default root credential set with no supplementary groups.
    /// @return ProcessCredentials with every identifier equal to zero.
    static constexpr ProcessCredentials root() noexcept
    {
        ProcessCredentials creds {};
        creds.uid     = kRootUid;
        creds.euid    = kRootUid;
        creds.suid    = kRootUid;
        creds.gid     = kRootUid;
        creds.egid    = kRootUid;
        creds.sgid    = kRootUid;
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
/// @satisfies VICTORIOS-SRV-POSIX-001-02
constexpr bool checkFileAccess(
    const ProcessCredentials& creds, uint32_t mode, uint32_t fileUid, uint32_t fileGid, uint32_t accessMask) noexcept
{
    if (accessMask == 0U)
        return true;
    if (creds.euid == kRootUid) {
        if (((accessMask & kAccessExec) != 0U) && ((mode & 0x49U) == 0U))
            return false;
        return true;
    }
    uint32_t shift = 0U;
    if (creds.euid == fileUid) {
        shift = 6U;
    } else if (creds.inGroup(fileGid)) {
        shift = 3U;
    }
    // else: intentionally unhandled
    const uint32_t bits = (mode >> shift) & 7U;
    return (accessMask & ~bits) == 0U;
}

/// @brief Apply the sticky-bit (`S_ISVTX`) removal rule for a directory entry.
/// @param creds Caller credentials using the effective user identifier.
/// @param dirMode Mode word of the parent directory.
/// @param dirUid Owner user identifier of the parent directory.
/// @param fileUid Owner user identifier of the entry being removed.
/// @return True when the caller can unlink or remove the entry.
/// @satisfies VICTORIOS-SRV-POSIX-001-02
constexpr bool canRemoveInDir(
    const ProcessCredentials& creds, uint32_t dirMode, uint32_t dirUid, uint32_t fileUid) noexcept
{
    if (creds.isRoot())
        return true;
    if ((dirMode & kModeSticky) == 0U)
        return true;
    return (creds.euid == fileUid) || (creds.euid == dirUid);
}

/// @brief Kind of identifier transition requested through `PosixOp::SetCreds`.
/// @satisfies VICTORIOS-SRV-POSIX-001-02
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

/// @brief Check whether `id` matches any stored user identifier or caller holds privilege.
/// @param creds Credential set to inspect.
/// @param id Candidate user identifier.
/// @param privileged True when the caller holds root privilege.
/// @return True when the transition to `id` is permitted.
/// @satisfies VICTORIOS-SRV-POSIX-001-02
constexpr bool isUidTransitionAllowed(const ProcessCredentials& creds, uint32_t id, bool privileged) noexcept
{
    return privileged || (id == creds.uid) || (id == creds.euid) || (id == creds.suid);
}

/// @brief Check whether `id` matches any stored group identifier or caller holds privilege.
/// @param creds Credential set to inspect.
/// @param id Candidate group identifier.
/// @param privileged True when the caller holds root privilege.
/// @return True when the transition to `id` is permitted.
/// @satisfies VICTORIOS-SRV-POSIX-001-02
constexpr bool isGidTransitionAllowed(const ProcessCredentials& creds, uint32_t id, bool privileged) noexcept
{
    return privileged || (id == creds.gid) || (id == creds.egid) || (id == creds.sgid);
}

/// @brief Apply `setuid()` privilege rules to `creds`.
/// @param creds Mutable credential set.
/// @param id New user identifier.
/// @param privileged True when the caller holds root privilege.
/// @return Zero on success, or `kErrPerm`.
/// @satisfies VICTORIOS-SRV-POSIX-001-02
constexpr int64_t applySetUid(ProcessCredentials& creds, uint32_t id, bool privileged) noexcept
{
    if (privileged) {
        creds.uid  = id;
        creds.euid = id;
        creds.suid = id;
        return 0LL;
    }
    if ((id == creds.uid) || (id == creds.suid)) {
        creds.euid = id;
        return 0LL;
    }
    return victorios::abi::kErrPerm;
}

/// @brief Apply `setgid()` privilege rules to `creds`.
/// @param creds Mutable credential set.
/// @param id New group identifier.
/// @param privileged True when the caller holds root privilege.
/// @return Zero on success, or `kErrPerm`.
/// @satisfies VICTORIOS-SRV-POSIX-001-02
constexpr int64_t applySetGid(ProcessCredentials& creds, uint32_t id, bool privileged) noexcept
{
    if (privileged) {
        creds.gid  = id;
        creds.egid = id;
        creds.sgid = id;
        return 0LL;
    }
    if ((id == creds.gid) || (id == creds.sgid)) {
        creds.egid = id;
        return 0LL;
    }
    return victorios::abi::kErrPerm;
}

/// @brief Apply `setreuid()` privilege rules to `creds`.
/// @param creds Mutable credential set.
/// @param realId New real user identifier, or `kNoId`.
/// @param effId New effective user identifier, or `kNoId`.
/// @param privileged True when the caller holds root privilege.
/// @return Zero on success, or `kErrPerm`.
/// @satisfies VICTORIOS-SRV-POSIX-001-02
constexpr int64_t applySetReuid(ProcessCredentials& creds, uint32_t realId, uint32_t effId, bool privileged) noexcept
{
    const bool realOk = (realId == kNoId) || isUidTransitionAllowed(creds, realId, privileged);
    const bool effOk  = (effId == kNoId) || isUidTransitionAllowed(creds, effId, privileged);
    if (!realOk || !effOk)
        return victorios::abi::kErrPerm;
    const uint32_t oldUid = creds.uid;
    if (realId != kNoId)
        creds.uid = realId;
    if (effId != kNoId)
        creds.euid = effId;
    if ((realId != kNoId) || ((effId != kNoId) && (effId != oldUid)))
        creds.suid = creds.euid;
    return 0LL;
}

/// @brief Apply `setregid()` privilege rules to `creds`.
/// @param creds Mutable credential set.
/// @param realId New real group identifier, or `kNoId`.
/// @param effId New effective group identifier, or `kNoId`.
/// @param privileged True when the caller holds root privilege.
/// @return Zero on success, or `kErrPerm`.
/// @satisfies VICTORIOS-SRV-POSIX-001-02
constexpr int64_t applySetRegid(ProcessCredentials& creds, uint32_t realId, uint32_t effId, bool privileged) noexcept
{
    const bool realOk = (realId == kNoId) || isGidTransitionAllowed(creds, realId, privileged);
    const bool effOk  = (effId == kNoId) || isGidTransitionAllowed(creds, effId, privileged);
    if (!realOk || !effOk)
        return victorios::abi::kErrPerm;
    const uint32_t oldGid = creds.gid;
    if (realId != kNoId)
        creds.gid = realId;
    if (effId != kNoId)
        creds.egid = effId;
    if ((realId != kNoId) || ((effId != kNoId) && (effId != oldGid)))
        creds.sgid = creds.egid;
    return 0LL;
}

/// @brief Apply a POSIX identifier transition to `creds` following privilege rules.
/// @param creds Mutable credential set receiving the transition.
/// @param change Requested transition kind.
/// @param a First argument (new real or effective identifier, or `kNoId`).
/// @param b Second argument (new effective identifier for `setreuid`/`setregid`).
/// @return Zero on success, or `kErrPerm` when the unprivileged caller lacks rights.
/// @satisfies VICTORIOS-SRV-POSIX-001-57
constexpr int64_t applyCredChange(ProcessCredentials& creds, CredChange change, uint32_t a, uint32_t b) noexcept
{
    const bool priv = creds.euid == kRootUid;
    switch (change) {
    case CredChange::SetUid:
        return applySetUid(creds, a, priv);
    case CredChange::SetEuid:
        if (!isUidTransitionAllowed(creds, a, priv))
            return victorios::abi::kErrPerm;
        creds.euid = a;
        return 0LL;
    case CredChange::SetGid:
        return applySetGid(creds, a, priv);
    case CredChange::SetEgid:
        if (!isGidTransitionAllowed(creds, a, priv))
            return victorios::abi::kErrPerm;
        creds.egid = a;
        return 0LL;
    case CredChange::SetReuid:
        return applySetReuid(creds, a, b, priv);
    case CredChange::SetRegid:
        return applySetRegid(creds, a, b, priv);
    default:
        return victorios::abi::kErrInvalidArg;
    }
}

/// @brief Byte length of a `SHA-256` message digest.
inline constexpr size_t kSha256DigestBytes = 32U;

/// @brief Fixed 256-bit `SHA-256` digest value.
/// @satisfies VICTORIOS-SRV-POSIX-001-57
struct Sha256Digest {
    /// @brief Raw digest bytes in big-endian order.
    uint8_t bytes[kSha256DigestBytes] {};

    /// @brief Compare two digests in constant time.
    /// @param other Digest to compare against this value.
    /// @return True when all 32 bytes match.
    constexpr bool equals(const Sha256Digest& other) const noexcept
    {
        uint8_t diff = 0U;
        for (size_t i = 0U; i < kSha256DigestBytes; ++i)
            diff = static_cast<uint8_t>(static_cast<unsigned int>(diff)
                | (static_cast<unsigned int>(bytes[i]) ^ static_cast<unsigned int>(other.bytes[i])));
        return diff == 0U;
    }
};

/// @brief Freestanding streaming `SHA-256` hasher (`FIPS 180-4`).
/// @satisfies VICTORIOS-SRV-POSIX-001-57
class Sha256 {
public:
    /// @brief Construct an initialised `SHA-256` state.
    constexpr Sha256() noexcept
    {
        init();
    }

    /// @brief Reset the hash state to standard initial vectors.
    constexpr void init() noexcept
    {
        m_state[0] = 0x6A09E667U;
        m_state[1] = 0xBB67AE85U;
        m_state[2] = 0x3C6EF372U;
        m_state[3] = 0xA54FF53AU;
        m_state[4] = 0x510E527FU;
        m_state[5] = 0x9B05688CU;
        m_state[6] = 0x1F83D9ABU;
        m_state[7] = 0x5BE0CD19U;
        m_bitCount = 0ULL;
        m_bufLen   = 0U;
    }

    /// @brief Feed message bytes into the running hash state.
    /// @param data Input byte pointer; accepts null when `len == 0`.
    /// @param len Number of input bytes to absorb.
    void update(const uint8_t* data, size_t len) noexcept
    {
        if ((data == nullptr) || (len == 0U))
            return;
        m_bitCount += static_cast<uint64_t>(len) * 8ULL;
        size_t pos = 0U;
        if (m_bufLen > 0U) {
            const size_t space = 64U - m_bufLen;
            const size_t take  = len < space ? len : space;
            for (size_t i = 0U; i < take; ++i)
                m_buf[m_bufLen + i] = data[i];
            m_bufLen += take;
            pos += take;
            if (m_bufLen == 64U) {
                compress(m_buf);
                m_bufLen = 0U;
            }
        }
        while (pos + 64U <= len) {
            compress(data + pos);
            pos += 64U;
        }
        while (pos < len)
            m_buf[m_bufLen++] = data[pos++];
    }

    /// @brief Pad the message and write the final 32-byte digest.
    /// @param out Output digest structure populated with the result.
    void finalize(Sha256Digest& out) noexcept
    {
        m_buf[m_bufLen++] = 0x80U;
        if (m_bufLen > 56U) {
            while (m_bufLen < 64U)
                m_buf[m_bufLen++] = 0U;
            compress(m_buf);
            m_bufLen = 0U;
        }
        while (m_bufLen < 56U)
            m_buf[m_bufLen++] = 0U;
        for (size_t i = 0U; i < 8U; ++i)
            m_buf[56U + i] = static_cast<uint8_t>((m_bitCount >> (56U - i * 8U)) & 0xFFULL);
        compress(m_buf);
        for (size_t i = 0U; i < 8U; ++i) {
            out.bytes[i * 4U]      = static_cast<uint8_t>((m_state[i] >> 24U) & 0xFFU);
            out.bytes[i * 4U + 1U] = static_cast<uint8_t>((m_state[i] >> 16U) & 0xFFU);
            out.bytes[i * 4U + 2U] = static_cast<uint8_t>((m_state[i] >> 8U) & 0xFFU);
            out.bytes[i * 4U + 3U] = static_cast<uint8_t>(m_state[i] & 0xFFU);
        }
        init();
    }

    /// @brief Hash a single contiguous buffer in one call.
    /// @param data Input byte pointer; accepts null when `len == 0`.
    /// @param len Byte length of `data`.
    /// @param out Output digest structure.
    static void compute(const uint8_t* data, size_t len, Sha256Digest& out) noexcept
    {
        Sha256 hasher;
        hasher.update(data, len);
        hasher.finalize(out);
    }

private:
    /// @brief Rotate a 32-bit word right by `bits` positions.
    /// @param x Input word.
    /// @param bits Shift count in `[1, 31]`.
    /// @return Rotated 32-bit word.
    static constexpr uint32_t rotr(uint32_t x, uint32_t bits) noexcept
    {
        return (x >> bits) | (x << (32U - bits));
    }

    /// @brief Expand a 64-byte input block into 64 `SHA-256` message schedule words.
    /// @param block Pointer to 64 input bytes.
    /// @param w Output array of 64 schedule words.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static void prepareSchedule(const uint8_t* block, uint32_t (&w)[64]) noexcept
    {
        for (size_t i = 0U; i < 16U; ++i) {
            w[i] = (static_cast<uint32_t>(block[i * 4U]) << 24U) | (static_cast<uint32_t>(block[i * 4U + 1U]) << 16U)
                | (static_cast<uint32_t>(block[i * 4U + 2U]) << 8U) | static_cast<uint32_t>(block[i * 4U + 3U]);
        }
        for (size_t i = 16U; i < 64U; ++i) {
            const uint32_t s0 = rotr(w[i - 15U], 7U) ^ rotr(w[i - 15U], 18U) ^ (w[i - 15U] >> 3U);
            const uint32_t s1 = rotr(w[i - 2U], 17U) ^ rotr(w[i - 2U], 19U) ^ (w[i - 2U] >> 10U);
            w[i]              = w[i - 16U] + s0 + w[i - 7U] + s1;
        }
    }

    /// @brief Execute one 64-round `SHA-256` block compression.
    /// @param block Pointer to 64 input bytes.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    void compress(const uint8_t* block) noexcept
    {
        static constexpr uint32_t kRound[64] { 0x428A2F98U, 0x71374491U, 0xB5C0FBCFU, 0xE9B5DBA5U, 0x3956C25BU,
            0x59F111F1U, 0x923F82A4U, 0xAB1C5ED5U, 0xD807AA98U, 0x12835B01U, 0x243185BEU, 0x550C7DC3U, 0x72BE5D74U,
            0x80DEB1FEU, 0x9BDC06A7U, 0xC19BF174U, 0xE49B69C1U, 0xEFBE4786U, 0x0FC19DC6U, 0x240CA1CCU, 0x2DE92C6FU,
            0x4A7484AAU, 0x5CB0A9DCU, 0x76F988DAU, 0x983E5152U, 0xA831C66DU, 0xB00327C8U, 0xBF597FC7U, 0xC6E00BF3U,
            0xD5A79147U, 0x06CA6351U, 0x14292967U, 0x27B70A85U, 0x2E1B2138U, 0x4D2C6DFCU, 0x53380D13U, 0x650A7354U,
            0x766A0ABBU, 0x81C2C92EU, 0x92722C85U, 0xA2BFE8A1U, 0xA81A664BU, 0xC24B8B70U, 0xC76C51A3U, 0xD192E819U,
            0xD6990624U, 0xF40E3585U, 0x106AA070U, 0x19A4C116U, 0x1E376C08U, 0x2748774CU, 0x34B0BCB5U, 0x391C0CB3U,
            0x4ED8AA4AU, 0x5B9CCA4FU, 0x682E6FF3U, 0x748F82EEU, 0x78A5636FU, 0x84C87814U, 0x8CC70208U, 0x90BEFFFAU,
            0xA4506CEBU, 0xBEF9A3F7U, 0xC67178F2U };
        uint32_t w[64] {};
        prepareSchedule(block, w);
        uint32_t a = m_state[0];
        uint32_t b = m_state[1];
        uint32_t c = m_state[2];
        uint32_t d = m_state[3];
        uint32_t e = m_state[4];
        uint32_t f = m_state[5];
        uint32_t g = m_state[6];
        uint32_t h = m_state[7];
        for (size_t i = 0U; i < 64U; ++i) {
            const uint32_t s1  = rotr(e, 6U) ^ rotr(e, 11U) ^ rotr(e, 25U);
            const uint32_t ch  = (e & f) ^ ((~e) & g);
            const uint32_t t1  = h + s1 + ch + kRound[i] + w[i];
            const uint32_t s0  = rotr(a, 2U) ^ rotr(a, 13U) ^ rotr(a, 22U);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2  = s0 + maj;
            h                  = g;
            g                  = f;
            f                  = e;
            e                  = d + t1;
            d                  = c;
            c                  = b;
            b                  = a;
            a                  = t1 + t2;
        }
        m_state[0] += a;
        m_state[1] += b;
        m_state[2] += c;
        m_state[3] += d;
        m_state[4] += e;
        m_state[5] += f;
        m_state[6] += g;
        m_state[7] += h;
    }

    /// @brief Eight 32-bit chaining state words.
    uint32_t m_state[8] {};
    /// @brief Total input length absorbed in bits.
    uint64_t m_bitCount { 0ULL };
    /// @brief Pending partial 64-byte input block.
    uint8_t m_buf[64] {};
    /// @brief Valid byte count inside `m_buf`.
    size_t m_bufLen { 0U };
};

/// @brief Serialise caller credentials into the tail area of a shared transfer buffer.
/// @param buf Target 8 kB shared communication buffer.
/// @param creds Caller credentials to serialise.
/// @satisfies VICTORIOS-SRV-POSIX-001-57
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates buf through pointer, reference, or compound operator
inline void writeCallerCreds(victorios::ipc::SharedIpcBuffer& buf, const ProcessCredentials& creds) noexcept
{
    victorios::ipc::VfsCallerCreds wire {};
    wire.uid     = creds.uid;
    wire.euid    = creds.euid;
    wire.gid     = creds.gid;
    wire.egid    = creds.egid;
    wire.ngroups = creds.ngroups < kMaxGroups ? creds.ngroups : kMaxGroups;
    for (uint32_t i = 0U; i < wire.ngroups; ++i)
        wire.groups[i] = creds.groups[i];
    const auto* src = static_cast<const uint8_t*>(static_cast<const void*>(&wire));
    uint8_t* dst    = buf.data + victorios::ipc::kIpcPayloadMax;
    for (size_t i = 0U; i < victorios::ipc::kVfsCallerCredsBytes; ++i)
        dst[i] = static_cast<unsigned char>(i < sizeof(wire) ? src[i] : 0U);
}

/// @brief Deserialise caller credentials from the tail area of a shared transfer buffer.
/// @param buf Source 8 kB shared communication buffer.
/// @return Caller credentials decoded from the reserved tail area.
/// @satisfies VICTORIOS-SRV-POSIX-001-57
inline ProcessCredentials readCallerCreds(const victorios::ipc::SharedIpcBuffer& buf) noexcept
{
    victorios::ipc::VfsCallerCreds wire {};
    __builtin_memcpy(&wire, buf.data + victorios::ipc::kIpcPayloadMax, sizeof(wire));
    ProcessCredentials creds = ProcessCredentials::root();
    creds.uid                = wire.uid;
    creds.euid               = wire.euid;
    creds.gid                = wire.gid;
    creds.egid               = wire.egid;
    creds.ngroups            = wire.ngroups < kMaxGroups ? wire.ngroups : kMaxGroups;
    for (uint32_t i = 0U; i < creds.ngroups; ++i)
        creds.groups[i] = wire.groups[i];
    return creds;
}

} // namespace victorios::sys
