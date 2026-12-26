#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding `posix_spawn` attribute and file-action cores for `spawn.h`.
namespace victorios::libc {

/// @brief Maximum queued file actions in one `posix_spawn_file_actions_t`.
inline constexpr size_t kMaxSpawnActions = 16U;

/// @brief Maximum signal mask entries copied into spawn attributes.
inline constexpr size_t kMaxSpawnSigMask = 8U; // 64 signals / 8 per word

/// @brief Spawn attribute flags (POSIX_SPAWN_*).
/// @satisfies POSIX-2024-FS-001-01
enum class SpawnFlags : uint16_t {
    /// @brief No flags.
    None = 0U,
    /// @brief Set the child process group (`POSIX_SPAWN_SETPGROUP`).
    SetPGroup = 0x01U,
    /// @brief Set the child signal mask (`POSIX_SPAWN_SETSIGMASK`).
    SetSigMask = 0x02U,
    /// @brief Reset signal dispositions (`POSIX_SPAWN_SETSIGDEF`).
    SetSigDef = 0x04U,
    /// @brief Reset signal dispositions (alias bit used by `POSIX_SPAWN_RESETIDS`).
    ResetIds = 0x08U
};

/// @brief One queued file action for `posix_spawn_file_actions_t`.
/// @satisfies POSIX-2024-FS-001-01
struct SpawnFileAction {
    /// @brief Action kind (`0` = open, `1` = dup2, `2` = close, `3` = chdir, `4` = fchdir).
    uint8_t kind { 0U };
    /// @brief Target descriptor for open/dup2/close.
    int32_t fd { -1 };
    /// @brief Source descriptor for dup2.
    int32_t srcFd { -1 };
    /// @brief Path buffer for open actions.
    char path[128] {};
    /// @brief Open flags for open actions.
    int32_t oflag { 0 };
    /// @brief Open mode for open actions.
    uint32_t mode { 0x1A4U };
};

/// @brief Spawn attribute state mirroring `posix_spawnattr_t`.
/// @satisfies POSIX-2024-FS-001-01
struct SpawnAttr {
    /// @brief Active flag bits (`SpawnFlags`).
    uint16_t flags { 0U };
    /// @brief Process group for `POSIX_SPAWN_SETPGROUP`.
    int32_t pgroup { 0 };
    /// @brief Signal mask words for `POSIX_SPAWN_SETSIGMASK`.
    uint64_t sigmask[kMaxSpawnSigMask] {};
    /// @brief Signal numbers to reset for `POSIX_SPAWN_SETSIGDEF`.
    uint8_t sigdef[64] {};
};

/// @brief File-action list mirroring `posix_spawn_file_actions_t`.
/// @satisfies POSIX-2024-FS-001-01
struct SpawnFileActions {
    /// @brief Queued actions.
    SpawnFileAction items[kMaxSpawnActions] {};
    /// @brief Active action count.
    size_t count { 0U };
};

/// @brief Append an open action to a file-action list.
/// @param fa Target list.
/// @param fd Descriptor the file opens onto.
/// @param path Path to open.
/// @param oflag Open flags.
/// @param mode Creation mode.
/// @return Zero on success, or -1 when full / invalid.
/// @satisfies POSIX-2024-FS-001-01
inline int spawnAddOpen(SpawnFileActions& fa, int fd, const char* path, int oflag, uint32_t mode) noexcept
{
    if ((fa.count >= kMaxSpawnActions) || (path == nullptr) || (fd < 0))
        return -1;
    SpawnFileAction& a = fa.items[fa.count++];
    a                  = SpawnFileAction {};
    a.kind             = 0U;
    a.fd               = fd;
    a.oflag            = oflag;
    a.mode             = mode;
    size_t i           = 0U;
    while ((path[i] != '\0') && (i + 1U < sizeof(a.path))) {
        a.path[i] = path[i];
        ++i;
    }
    if (path[i] != '\0')
        return -1;
    a.path[i] = '\0';
    return 0;
}

/// @brief Append a dup2 action to a file-action list.
/// @param fa Target list.
/// @param fd Target descriptor.
/// @param srcFd Source descriptor.
/// @return Zero on success, or -1 when full.
/// @satisfies POSIX-2024-FS-001-01
inline int spawnAddDup2(SpawnFileActions& fa, int fd, int srcFd) noexcept
{
    if ((fa.count >= kMaxSpawnActions) || (fd < 0) || (srcFd < 0))
        return -1;
    SpawnFileAction& a = fa.items[fa.count++];
    a                  = SpawnFileAction {};
    a.kind             = 1U;
    a.fd               = fd;
    a.srcFd            = srcFd;
    return 0;
}

/// @brief Append a close action to a file-action list.
/// @param fa Target list.
/// @param fd Descriptor to close in the child.
/// @return Zero on success, or -1 when full.
/// @satisfies POSIX-2024-FS-001-01
inline int spawnAddClose(SpawnFileActions& fa, int fd) noexcept
{
    if ((fa.count >= kMaxSpawnActions) || (fd < 0))
        return -1;
    SpawnFileAction& a = fa.items[fa.count++];
    a                  = SpawnFileAction {};
    a.kind             = 2U;
    a.fd               = fd;
    return 0;
}

/// @brief Append a `chdir` action to a file-action list.
/// @param fa Target list.
/// @param path Target directory path for the child process.
/// @return Zero on success, or `-1` when full, null, empty, or overlong.
/// @satisfies POSIX-2024-FS-001-01
inline int spawnAddChdir(SpawnFileActions& fa, const char* path) noexcept
{
    if ((fa.count >= kMaxSpawnActions) || (path == nullptr) || (path[0] == '\0'))
        return -1;
    SpawnFileAction tmp {};
    tmp.kind = 3U;
    size_t i = 0U;
    while ((path[i] != '\0') && (i + 1U < sizeof(tmp.path))) {
        tmp.path[i] = path[i];
        ++i;
    }
    if (path[i] != '\0')
        return -1;
    tmp.path[i]          = '\0';
    fa.items[fa.count++] = tmp;
    return 0;
}

/// @brief Append an `fchdir` action to a file-action list.
/// @param fa Target list.
/// @param fd Open directory descriptor for the child process.
/// @return Zero on success, or `-1` when full or negative.
/// @satisfies POSIX-2024-FS-001-01
inline int spawnAddFchdir(SpawnFileActions& fa, int fd) noexcept
{
    if ((fa.count >= kMaxSpawnActions) || (fd < 0))
        return -1;
    SpawnFileAction& a = fa.items[fa.count++];
    a                  = SpawnFileAction {};
    a.kind             = 4U;
    a.fd               = fd;
    return 0;
}

/// @brief Abstract descriptor sink used to apply file actions in tests.
/// @satisfies POSIX-2024-FS-001-01
struct SpawnFdSink {
    /// @brief Open a path onto fd (returns 0 or negative errno).
    int (*openFn)(void* ctx, int fd, const char* path, int oflag, uint32_t mode) { nullptr };
    /// @brief Dup srcFd onto fd.
    int (*dup2Fn)(void* ctx, int fd, int srcFd) { nullptr };
    /// @brief Close fd.
    int (*closeFn)(void* ctx, int fd) { nullptr };
    /// @brief Opaque context pointer.
    void* ctx { nullptr };
};

/// @brief Apply each queued file action to a descriptor target in sequence.
/// @param fa Action list.
/// @param sink Descriptor sink callbacks.
/// @return Zero on success, or the first negative errno from a sink.
/// @satisfies POSIX-2024-FS-001-12
inline int spawnApplyActions(const SpawnFileActions& fa, const SpawnFdSink& sink) noexcept
{
    for (size_t i = 0U; i < fa.count; ++i) {
        const SpawnFileAction& a = fa.items[i];
        int rc                   = 0;
        if (a.kind == 0U) {
            if (sink.openFn != nullptr)
                rc = sink.openFn(sink.ctx, a.fd, a.path, a.oflag, a.mode);
        } else if (a.kind == 1U) {
            if (sink.dup2Fn != nullptr)
                rc = sink.dup2Fn(sink.ctx, a.fd, a.srcFd);
        } else {
            if (sink.closeFn != nullptr)
                rc = sink.closeFn(sink.ctx, a.fd);
        }
        if (rc != 0)
            return rc;
    }
    return 0;
}

/// @brief Test whether a signal number is in the attribute mask.
/// @param attr Source attributes.
/// @param sig Signal number (`1..64`).
/// @return True when the mask bit is set.
/// @satisfies POSIX-2024-FS-001-12
inline bool spawnAttrHasSig(const SpawnAttr& attr, int sig) noexcept
{
    if ((sig < 1) || (sig > 64))
        return false;
    const size_t word  = static_cast<size_t>(static_cast<unsigned int>((sig - 1)) / 64U);
    const unsigned bit = static_cast<unsigned>(static_cast<unsigned int>((sig - 1)) % 64U);
    return (attr.sigmask[word] & (1ULL << bit)) != 0ULL;
}

/// @brief Set a signal bit in the attribute mask.
/// @param attr Target attributes.
/// @param sig Signal number (`1..64`).
/// @satisfies POSIX-2024-FS-001-12
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates attr through pointer, reference, or compound operator
inline void spawnAttrSetSig(SpawnAttr& attr, int sig) noexcept
{
    if ((sig < 1) || (sig > 64))
        return;
    const size_t word  = static_cast<size_t>(static_cast<unsigned int>((sig - 1)) / 64U);
    const unsigned bit = static_cast<unsigned>(static_cast<unsigned int>((sig - 1)) % 64U);
    attr.sigmask[word] |= (1ULL << bit);
}

} // namespace victorios::libc
