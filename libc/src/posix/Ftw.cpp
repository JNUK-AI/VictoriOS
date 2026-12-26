#include "victorios/libc/FtwOps.hpp"
#include "victorios/libc/StringOps.hpp"

#include <dirent.h>
#include <errno.h>
#include <ftw.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

/// @brief Stat hook translating `struct stat` mode into `FTW_*` type flags.
/// @param ctx Ignored.
/// @param path Path to stat.
/// @param typeFlags Output type flags.
/// @return Zero on success, or negative errno.
/// @satisfies POSIX-2024-FS-001-03
int64_t ftwStatHook(void* ctx, const char* path, uint32_t& typeFlags) noexcept
{
    (void)ctx;
    struct stat st {};
    if (stat(path, &st) != 0)
        return -static_cast<int64_t>(errno);
    if (S_ISDIR(st.st_mode))
        typeFlags = victorios::libc::kFtwD;
    else if (S_ISLNK(st.st_mode))
        typeFlags = victorios::libc::kFtwSl;
    else
        typeFlags = victorios::libc::kFtwF;
    return 0LL;
}

/// @brief List hook returning direct child names of a directory.
/// @param ctx Ignored.
/// @param dirPath Directory path.
/// @param names Output name array.
/// @param cap Maximum names.
/// @return Child count, or negative errno.
/// @satisfies POSIX-2024-FS-001-03
int64_t ftwListHook(void* ctx, const char* dirPath, char (*names)[64], size_t cap) noexcept
{
    (void)ctx;
    DIR* dir = opendir(dirPath);
    if (dir == nullptr)
        return -static_cast<int64_t>(errno);
    size_t count = 0U;
    for (;;) {
        struct dirent* de = readdir(dir);
        if (de == nullptr)
            break;
        if (victorios::libc::strCmp(de->d_name, ".") == 0 || victorios::libc::strCmp(de->d_name, "..") == 0)
            continue;
        if (count >= cap)
            break;
        size_t i = 0U;
        while (de->d_name[i] != '\0' && i + 1U < 64U) {
            names[count][i] = de->d_name[i];
            ++i;
        }
        names[count][i] = '\0';
        ++count;
    }
    (void)closedir(dir);
    return static_cast<int64_t>(count);
}

/// @brief Bridge context passed to the `nftw` callback.
/// @satisfies POSIX-2024-FS-001-03
struct FtwBridge {
    /// @brief User `nftw` callback.
    nftw_fn nfn { nullptr };
    /// @brief User `ftw` callback.
    ftw_fn ffn { nullptr };
    /// @brief Flags for type translation.
    uint32_t flags { 0U };
};

/// @brief Trampoline from `FtwOps` walk into the `nftw_fn` signature.
/// @param path Current path.
/// @param typeFlags `FTW_*` flags from FtwOps.
/// @param info Walk info.
/// @param ctx Bridge pointer.
/// @return Callback stop value.
/// @satisfies POSIX-2024-FS-001-03
int nftwTrampoline(const char* path, uint32_t typeFlags, const victorios::libc::FtwInfo& info, void* ctx) noexcept
{
    auto* bridge = static_cast<FtwBridge*>(ctx);
    struct stat st {};
    (void)stat(path, &st);
    struct FTW ftwbuf {};
    ftwbuf.base  = static_cast<int>(info.baseOffset);
    ftwbuf.level = info.depth;
    int type     = FTW_F;
    if ((typeFlags & victorios::libc::kFtwD) != 0U)
        type = (typeFlags & victorios::libc::kFtwDp) != 0U ? FTW_DP : FTW_D;
    else if ((typeFlags & victorios::libc::kFtwSl) != 0U)
        type = FTW_SL;
    else if ((typeFlags & victorios::libc::kFtwNs) != 0U)
        type = FTW_NS;
    if (bridge->nfn != nullptr)
        return bridge->nfn(path, &st, type, &ftwbuf);
    if (bridge->ffn != nullptr)
        return bridge->ffn(path, &st, type);
    return 0;
}

} // namespace

extern "C" {

/// @brief Walk the file tree rooted at `path`.
/// @param path Root path.
/// @param fn Callback invoked for each entry.
/// @param nopenfd Maximum simultaneously open directories (ignored).
/// @return Zero on success, callback stop value, or `-1`.
/// @satisfies POSIX-2024-FS-001-03
int ftw(const char* path, ftw_fn fn, int nopenfd)
{
    (void)nopenfd;
    if (path == nullptr || fn == nullptr) {
        errno = EINVAL;
        return -1;
    }
    FtwBridge bridge {};
    bridge.ffn = fn;
    victorios::libc::FtwFsHooks hooks {};
    hooks.statFn = &ftwStatHook;
    hooks.listFn = &ftwListHook;
    hooks.ctx    = &bridge;
    char root[victorios::libc::kMaxFtwPath] {};
    size_t i = 0U;
    while (path[i] != '\0' && i + 1U < sizeof(root)) {
        root[i] = path[i];
        ++i;
    }
    root[i] = '\0';
    const victorios::libc::FtwWalkRequest req { &nftwTrampoline, 0, 0U, victorios::libc::kFtwMaxDepthArg };
    return victorios::libc::ftwWalkRec(hooks, root, sizeof(root), req);
}

/// @brief Walk the file tree rooted at `path` with extended information.
/// @param path Root path.
/// @param fn Callback invoked for each entry.
/// @param nopenfd Maximum simultaneously open directories (ignored).
/// @param flags `FTW_PHYS`, `FTW_DEPTH`, or `FTW_CHDIR`.
/// @return Zero on success, callback stop value, or `-1`.
/// @satisfies POSIX-2024-FS-001-03
int nftw(const char* path, nftw_fn fn, int nopenfd, int flags)
{
    (void)nopenfd;
    if (path == nullptr || fn == nullptr) {
        errno = EINVAL;
        return -1;
    }
    FtwBridge bridge {};
    bridge.nfn   = fn;
    bridge.flags = static_cast<uint32_t>(flags);
    victorios::libc::FtwFsHooks hooks {};
    hooks.statFn = &ftwStatHook;
    hooks.listFn = &ftwListHook;
    hooks.ctx    = &bridge;
    char root[victorios::libc::kMaxFtwPath] {};
    size_t i = 0U;
    while (path[i] != '\0' && i + 1U < sizeof(root)) {
        root[i] = path[i];
        ++i;
    }
    root[i]            = '\0';
    uint32_t walkFlags = 0U;
    if ((flags & FTW_PHYS) != 0)
        walkFlags |= victorios::libc::kFtwPhys;
    if ((flags & FTW_DEPTH) != 0)
        walkFlags |= victorios::libc::kFtwDepth;
    const victorios::libc::FtwWalkRequest req { &nftwTrampoline, 0, walkFlags, victorios::libc::kFtwMaxDepthArg };
    return victorios::libc::ftwWalkRec(hooks, root, sizeof(root), req);
}

} // namespace
