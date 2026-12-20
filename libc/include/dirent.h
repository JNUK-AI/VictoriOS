#ifndef _VICTORIOS_DIRENT_H
#define _VICTORIOS_DIRENT_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Unknown directory entry type.
#define DT_UNKNOWN 0
/// @brief Named pipe directory entry type.
#define DT_FIFO 1
/// @brief Character device directory entry type.
#define DT_CHR 2
/// @brief Directory entry type.
#define DT_DIR 4
/// @brief Block device directory entry type.
#define DT_BLK 6
/// @brief Regular file directory entry type.
#define DT_REG 8
/// @brief Symbolic link directory entry type.
#define DT_LNK 10
/// @brief Socket directory entry type.
#define DT_SOCK 12

/// @brief Opaque directory stream handle.
typedef struct __victorios_dir DIR;

/// @brief Directory entry record returned by `readdir`.
struct dirent {
    /// @brief File inode number.
    ino_t d_ino;
    /// @brief Offset to the next directory entry.
    off_t d_off;
    /// @brief Length of this record in bytes.
    unsigned short d_reclen;
    /// @brief Entry file type (`DT_*`).
    unsigned char d_type;
    /// @brief Null-terminated entry filename.
    char d_name[256];
};

/// @brief Open a directory stream for `name`.
/// @param name Directory path.
/// @return Directory stream pointer, or `NULL`.
DIR* opendir(const char* name);

/// @brief Open a directory stream from open descriptor `fd`.
/// @param fd Open directory descriptor.
/// @return Directory stream pointer, or `NULL`.
DIR* fdopendir(int fd);

/// @brief Read the next directory entry from `dirp`.
/// @param dirp Open directory stream.
/// @return Pointer to next `dirent`, or `NULL` at end or error.
struct dirent* readdir(DIR* dirp);
/// @brief Reentrant directory read.
/// @param dirp Directory stream.
/// @param entry Output entry buffer.
/// @param result Output entry pointer, or `NULL` at end.
/// @return Zero on success, or an `errno` code.
int readdir_r(DIR* dirp, struct dirent* entry, struct dirent** result);

/// @brief Close directory stream `dirp`.
/// @param dirp Open directory stream.
/// @return Zero on success, or `-1`.
int closedir(DIR* dirp);

/// @brief Reset directory stream `dirp` to the first entry.
/// @param dirp Open directory stream.
void rewinddir(DIR* dirp);

/// @brief Return underlying file descriptor of `dirp`.
/// @param dirp Open directory stream.
/// @return Directory descriptor, or `-1`.
int dirfd(DIR* dirp);

/// @brief Compare two directory entries alphabetically for `scandir`.
/// @param a First `dirent` pointer address.
/// @param b Second `dirent` pointer address.
/// @return Lexicographic ordering result.
int alphasort(const struct dirent** a, const struct dirent** b);

/// @brief Scan directory `dirp` and collect filtered sorted entries.
/// @param dirp Directory path.
/// @param namelist Output array of allocated `dirent` pointers.
/// @param filter Optional predicate callback.
/// @param compar Optional sort comparator.
/// @return Number of collected entries, or `-1`.
int scandir(const char* dirp, struct dirent*** namelist, int (*filter)(const struct dirent*),
    int (*compar)(const struct dirent**, const struct dirent**));

/// @brief Set the directory stream position.
/// @param dirp Directory stream.
/// @param loc Position from `telldir`.
void seekdir(DIR* dirp, long loc);
/// @brief Directory entry record returned by `posix_getdents`.
struct posix_dent {
    /// @brief File serial number.
    ino_t d_ino;
    /// @brief Length of this entry in bytes.
    unsigned short d_reclen;
    /// @brief File type (`DT_*`).
    unsigned char d_type;
    /// @brief Flexible entry filename storage.
    char d_name[256];
};

/// @brief Read raw directory entries from open directory descriptor `fildes`.
/// @param fildes Open directory file descriptor.
/// @param buf Destination buffer receiving `posix_dent` records.
/// @param nbyte Destination buffer size in bytes.
/// @param flags Reserved flags (`0`).
/// @return Bytes stored, `0` at end, or `-1` with `errno` set.
ssize_t posix_getdents(int fildes, void* buf, size_t nbyte, int flags);

/// @brief Get the current directory stream position.
/// @param dirp Directory stream.
/// @return Position usable with `seekdir`.
long telldir(DIR* dirp);
#ifdef __cplusplus
}
#endif

#endif
