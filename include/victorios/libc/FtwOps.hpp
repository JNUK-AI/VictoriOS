#pragma once

#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding directory-walk core backing `ftw.h` (`ftw`/`nftw`).
namespace victorios::libc {

/// @brief Maximum path depth for a recursive walk.
inline constexpr size_t kMaxFtwDepth = 32U;

/// @brief Maximum path bytes tracked per walk level.
inline constexpr size_t kMaxFtwPath = 256U;

/// @brief `FTW_*` type flags returned by the walk stat hook.
inline constexpr uint32_t kFtwF = 0x01U; // regular file
/// @brief `FTW_D` directory flag.
inline constexpr uint32_t kFtwD = 0x02U;
/// @brief `FTW_DNR` unreadable directory flag.
inline constexpr uint32_t kFtwDnr = 0x04U;
/// @brief `FTW_NS` stat-failed flag.
inline constexpr uint32_t kFtwNs = 0x08U;
/// @brief `FTW_SL` symbolic link flag.
inline constexpr uint32_t kFtwSl = 0x10U;
/// @brief `FTW_DP` depth-first post-order directory flag.
inline constexpr uint32_t kFtwDp = 0x20U;
/// @brief `FTW_SLN` symlink-to-nowhere flag.
inline constexpr uint32_t kFtwSln = 0x40U;

/// @brief `FTW_*` walk control flags accepted by `nftw`.
inline constexpr uint32_t kFtwPhys = 0x01U; // do not follow symlinks
/// @brief Depth-first post-order traversal.
inline constexpr uint32_t kFtwDepth = 0x02U;
/// @brief Maximum directory depth argument.
inline constexpr int kFtwMaxDepthArg = 32;

/// @brief File information record passed to the `nftw` callback.
/// @satisfies POSIX-2024-FS-001-02
struct FtwInfo {
    /// @brief Base name offset inside the full path.
    size_t baseOffset { 0U };
    /// @brief Current depth (root call is zero).
    int depth { 0 };
};

/// @brief Callback type for `nftw`.
using NftwFn = int (*)(const char* path, uint32_t typeFlags, const FtwInfo& info, void* ctx);

/// @brief Abstract filesystem hooks so the walk core stays host-testable.
/// @satisfies POSIX-2024-FS-001-02
struct FtwFsHooks {
    /// @brief Stat a path, returning `FTW_*` type flags (negative errno on failure).
    int64_t (*statFn)(void* ctx, const char* path, uint32_t& typeFlags) { nullptr };
    /// @brief List direct child names of a directory into `names` (up to `cap`), returning count.
    int64_t (*listFn)(void* ctx, const char* dirPath, char (*names)[64], size_t cap) { nullptr };
    /// @brief Opaque context pointer.
    void* ctx { nullptr };
};

/// @brief Join a child name onto a parent path into `out`.
/// @param parent Null-terminated parent path.
/// @param child Null-terminated child base name.
/// @param out Destination buffer.
/// @param outCap Capacity of out.
/// @return True on success.
/// @satisfies POSIX-2024-FS-001-02
inline bool ftwJoinPath(const char* parent, const char* child, char* out, size_t outCap) noexcept
{
    if ((parent == nullptr) || (child == nullptr) || (out == nullptr) || (outCap < 2U))
        return false;
    size_t pos = 0U;
    while (parent[pos] != '\0') {
        if (pos + 1U >= outCap)
            return false;
        out[pos] = parent[pos];
        ++pos;
    }
    const bool needSlash = (pos > 1U) && (out[pos - 1U] != '/');
    if (needSlash) {
        if (pos + 1U >= outCap)
            return false;
        out[pos++] = '/';
    }
    for (size_t i = 0U; child[i] != '\0'; ++i) {
        if (pos + 1U >= outCap)
            return false;
        out[pos++] = child[i];
    }
    out[pos] = '\0';
    return true;
}

/// @brief Compute the base-name offset inside a path.
/// @param path Full path.
/// @return Offset of the final path component.
/// @satisfies POSIX-2024-FS-001-02
inline size_t ftwBaseOffset(const char* path) noexcept
{
    if (path == nullptr)
        return 0U;
    size_t pos  = 0U;
    size_t base = 0U;
    while (path[pos] != '\0') {
        if (path[pos] == '/')
            base = pos + 1U;
        ++pos;
    }
    return base;
}

/// @brief Parameters controlling one recursive file-tree walk invocation.
/// @satisfies POSIX-2024-FS-001-02
struct FtwWalkRequest {
    /// @brief User callback invoked for each entry.
    NftwFn fn { nullptr };
    /// @brief Current recursion depth.
    int depth { 0 };
    /// @brief Bitmask of `kFtwPhys` and `kFtwDepth` flags.
    uint32_t flags { 0U };
    /// @brief Maximum depth to descend.
    int maxDepth { kFtwMaxDepthArg };
};

/// @brief Recursively traverse a file tree rooted at `path`.
inline int ftwWalkRec(const FtwFsHooks& hooks, char* path, size_t pathCap, const FtwWalkRequest& req) noexcept;

/// @brief Internal file-tree traversal helpers for `FtwOps.hpp`.
namespace detail {

/// @brief Descend into direct children of a directory entry.
/// @param hooks Filesystem hooks.
/// @param path Parent directory path.
/// @param req Current walk parameters.
/// @return Callback stop code, or zero when all children complete.
/// @satisfies POSIX-2024-FS-001-02
inline int ftwWalkChildren(const FtwFsHooks& hooks, const char* path, const FtwWalkRequest& req) noexcept
{
    if ((req.depth >= req.maxDepth) || (hooks.listFn == nullptr))
        return 0;
    char names[32][64] {};
    const int64_t n         = hooks.listFn(hooks.ctx, path, names, 32U);
    FtwWalkRequest childReq = req;
    childReq.depth          = req.depth + 1;
    for (int64_t i = 0; i < n; ++i) {
        char childPath[kMaxFtwPath] {};
        if (!ftwJoinPath(path, names[i], childPath, sizeof(childPath)))
            continue;
        const int rc = ftwWalkRec(hooks, childPath, sizeof(childPath), childReq);
        if (rc != 0)
            return rc;
    }
    return 0;
}

} // namespace detail

/// @brief Recursive walk driver used by both `ftw` and `nftw`.
/// @param hooks Filesystem hooks.
/// @param path Current path buffer.
/// @param pathCap Capacity of `path` in bytes.
/// @param req Walk callback, depth, and flag options.
/// @return Callback result that stopped the walk, or zero.
/// @satisfies POSIX-2024-FS-001-02
inline int ftwWalkRec(const FtwFsHooks& hooks, char* path, size_t pathCap, const FtwWalkRequest& req) noexcept
{
    (void)pathCap;
    if ((hooks.statFn == nullptr) || (req.fn == nullptr) || (req.depth > kFtwMaxDepthArg))
        return -1;
    uint32_t type = 0U;
    if (hooks.statFn(hooks.ctx, path, type) != 0LL)
        type = kFtwNs;
    const bool phys  = (req.flags & kFtwPhys) != 0U;
    const bool isDir = (type & kFtwD) != 0U;
    FtwInfo info {};
    info.baseOffset = ftwBaseOffset(path);
    info.depth      = req.depth;

    if (!isDir || (phys && ((type & kFtwSl) != 0U)))
        return req.fn(path, type, info, hooks.ctx);

    if ((req.flags & kFtwDepth) == 0U) {
        const int rc = req.fn(path, type, info, hooks.ctx);
        if (rc != 0)
            return rc;
    }
    const int childRc = detail::ftwWalkChildren(hooks, path, req);
    if (childRc != 0)
        return childRc;
    if ((req.flags & kFtwDepth) != 0U)
        return req.fn(path, type | kFtwDp, info, hooks.ctx);
    return 0;
}

} // namespace victorios::libc
