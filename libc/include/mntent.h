#ifndef _VICTORIOS_MNTENT_H
#define _VICTORIOS_MNTENT_H

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief File system mount table entry parsed from a mounts file.
struct mntent {
    /// @brief Mounted device or remote file system name.
    char* mnt_fsname;
    /// @brief Mount point directory path.
    char* mnt_dir;
    /// @brief File system type name.
    char* mnt_type;
    /// @brief Comma-separated mount option string.
    char* mnt_opts;
    /// @brief Dump frequency field.
    int mnt_freq;
    /// @brief File system check pass number field.
    int mnt_passno;
};

/// @brief Open a mounts file for reading.
/// @param filename Path of the mounts file, for example `/proc/mounts`.
/// @param type Open mode string, for example `"r"`.
/// @return Open `FILE` pointer, or `NULL` on error.
FILE* setmntent(const char* filename, const char* type);

/// @brief Read the next mount table entry from a mounts file.
/// @param stream `FILE` pointer returned by `setmntent`.
/// @return Pointer to a static `mntent` record, or `NULL` at end of file.
struct mntent* getmntent(FILE* stream);

/// @brief Append a mount table entry to a mounts file.
/// @param stream `FILE` pointer opened for writing.
/// @param mnt Entry to append.
/// @return Zero on success, or nonzero on error.
int addmntent(FILE* stream, const struct mntent* mnt);

/// @brief Close a mounts file opened by `setmntent`.
/// @param stream `FILE` pointer to close.
/// @return Zero on success, or nonzero on error.
int endmntent(FILE* stream);

/// @brief Search a mount option string for an option.
/// @param mnt Mount table entry to inspect.
/// @param opt Option name to find.
/// @return Pointer to the option inside `mnt->mnt_opts`, or `NULL`.
char* hasmntopt(const struct mntent* mnt, const char* opt);

#ifdef __cplusplus
}
#endif

#endif
