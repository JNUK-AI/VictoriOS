#include "victorios/libc/StringOps.hpp"

#include <mntent.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

/// @brief Static parse buffers backing the returned `mntent` record.
/// @satisfies POSIX-2024-FD-001-03
struct MntentStorage {
    /// @brief Line buffer for the raw mounts line.
    char line[1024];
    /// @brief Backing buffer for the file system name field.
    char fsname[256];
    /// @brief Backing buffer for the mount point field.
    char dir[256];
    /// @brief Backing buffer for the file system type field.
    char type[64];
    /// @brief Backing buffer for the option string field.
    char opts[512];
};

/// @brief Single static storage for `getmntent` results.
MntentStorage g_storage {};

/// @brief Return the static `mntent` record pointing into `g_storage`.
/// @return Pointer to the static record.
/// @satisfies POSIX-2024-FD-001-03
struct mntent* storageRecord() noexcept
{
    static struct mntent rec {};
    rec.mnt_fsname = g_storage.fsname;
    rec.mnt_dir    = g_storage.dir;
    rec.mnt_type   = g_storage.type;
    rec.mnt_opts   = g_storage.opts;
    rec.mnt_freq   = 0;
    rec.mnt_passno = 0;
    return &rec;
}

/// @brief Copy a whitespace-delimited token into a bounded buffer.
/// @param src Source token start.
/// @param dst Destination buffer.
/// @param cap Destination capacity in bytes.
/// @return Pointer just past the token in `src`.
/// @satisfies POSIX-2024-FD-001-03
const char* copyToken(const char* src, char* dst, size_t cap) noexcept
{
    size_t i = 0U;
    while (src[i] != '\0' && src[i] != ' ' && src[i] != '\t' && src[i] != '\n' && i + 1U < cap) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
    while (src[i] != '\0' && src[i] != ' ' && src[i] != '\t' && src[i] != '\n')
        ++i;
    while (src[i] == ' ' || src[i] == '\t')
        ++i;
    return src + i;
}

} // namespace

/// @brief Open a mounts file for reading.
/// @param filename Path of the mounts file, for example `/proc/mounts`.
/// @param type Open mode string, for example `"r"`.
/// @return Open `FILE` pointer, or `NULL` on error.
/// @satisfies POSIX-2024-FD-001-03
extern "C" FILE* setmntent(const char* filename, const char* type)
{
    if (filename == nullptr || type == nullptr)
        return nullptr;
    return fopen(filename, type);
}

/// @brief Read the next mount table entry from a mounts file.
/// @param stream `FILE` pointer returned by `setmntent`.
/// @return Pointer to a static `mntent` record, or `NULL` at end of file.
/// @satisfies POSIX-2024-FD-001-03
extern "C" struct mntent* getmntent(FILE* stream)
{
    if (stream == nullptr)
        return nullptr;
    if (fgets(g_storage.line, sizeof(g_storage.line), stream) == nullptr)
        return nullptr;
    const char* p = g_storage.line;
    p             = copyToken(p, g_storage.fsname, sizeof(g_storage.fsname));
    p             = copyToken(p, g_storage.dir, sizeof(g_storage.dir));
    p             = copyToken(p, g_storage.type, sizeof(g_storage.type));
    p             = copyToken(p, g_storage.opts, sizeof(g_storage.opts));
    return storageRecord();
}

/// @brief Append a mount table entry to a mounts file.
/// @param stream `FILE` pointer opened for writing.
/// @param mnt Entry to append.
/// @return Zero on success, or nonzero on error.
/// @satisfies POSIX-2024-FD-001-03
extern "C" int addmntent(FILE* stream, const struct mntent* mnt)
{
    if (stream == nullptr || mnt == nullptr)
        return 1;
    return fprintf(stream, "%s %s %s %s %d %d\n", mnt->mnt_fsname, mnt->mnt_dir, mnt->mnt_type, mnt->mnt_opts,
               mnt->mnt_freq, mnt->mnt_passno)
            < 0
        ? 1
        : 0;
}

/// @brief Close a mounts file opened by `setmntent`.
/// @param stream `FILE` pointer to close.
/// @return Zero on success, or nonzero on error.
/// @satisfies POSIX-2024-FD-001-03
extern "C" int endmntent(FILE* stream)
{
    if (stream == nullptr)
        return 1;
    return fclose(stream) == 0 ? 0 : 1;
}

/// @brief Search a mount option string for an option.
/// @param mnt Mount table entry to inspect.
/// @param opt Option name to find.
/// @return Pointer to the option inside `mnt->mnt_opts`, or `NULL`.
/// @satisfies POSIX-2024-FD-001-03
extern "C" char* hasmntopt(const struct mntent* mnt, const char* opt)
{
    if (mnt == nullptr || mnt->mnt_opts == nullptr || opt == nullptr)
        return nullptr;
    const char* opts = mnt->mnt_opts;
    size_t optLen    = strlen(opt);
    while (*opts != '\0') {
        const char* comma = strchr(opts, ',');
        const size_t len  = comma != nullptr ? static_cast<size_t>(comma - opts) : strlen(opts);
        if (len == optLen && strncmp(opts, opt, optLen) == 0)
            return victorios::libc::unconstChar(opts);
        if (comma == nullptr)
            break;
        opts = comma + 1;
    }
    return nullptr;
}
