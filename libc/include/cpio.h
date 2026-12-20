#ifndef _VICTORIOS_CPIO_H
#define _VICTORIOS_CPIO_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief New ASCII cpio magic `070701`.
#define MAGIC "070701"
/// @brief New ASCII cpio magic with `CRC` `070702`.
#define MAGIC_CRC "070702"
/// @brief Old binary cpio magic (octal 070707).
#define OLD_MAGIC 070707
/// @brief Regular file type in the new ASCII header.
#define C_IRUSR 0000400
/// @brief Owner read permission bit.
#define C_IWUSR 0000200
/// @brief Owner execute permission bit.
#define C_IXUSR 0000100
/// @brief Group read permission bit.
#define C_IRGRP 0000040
/// @brief Other read permission bit.
#define C_IROTH 0000004
/// @brief Group write bit for cpio mode fields.
#define C_IWGRP 0000020
/// @brief Group execute bit for cpio mode fields.
#define C_IXGRP 0000010
/// @brief Other write bit for cpio mode fields.
#define C_IWOTH 0000002
/// @brief Other execute bit for cpio mode fields.
#define C_IXOTH 0000001
/// @brief Set-user-id bit for cpio mode fields.
#define C_ISUID 0004000
/// @brief Set-group-id bit for cpio mode fields.
#define C_ISGID 0002000
/// @brief Sticky bit for cpio mode fields.
#define C_ISVTX 0001000
/// @brief `FIFO` file type for cpio headers.
#define C_IFIFO 0010000
/// @brief Block device file type for cpio headers.
#define C_IFBLK 0060000
/// @brief Socket file type for cpio headers.
#define C_IFSOCK 0140000
/// @brief Directory mode type bits.
#define C_IFDIR 0040000
/// @brief Regular file mode type bits.
#define C_IFREG 0100000
/// @brief Symbolic link mode type bits.
#define C_IFLNK 0120000
/// @brief Character device mode type bits.
#define C_IFCHR 0020000

/// @brief New ASCII cpio header (76 bytes plus name).
struct new_cpio_header {
    /// @brief Magic `070701` or `070702` (6 ASCII bytes).
    char c_magic[6];
    /// @brief Inode number (8 hex bytes).
    char c_ino[8];
    /// @brief Mode bit field (8 hex bytes).
    char c_mode[8];
    /// @brief Owner user id (8 hex bytes).
    char c_uid[8];
    /// @brief Owner group id (8 hex bytes).
    char c_gid[8];
    /// @brief Link count (8 hex bytes).
    char c_nlink[8];
    /// @brief Modification time (8 hex bytes).
    char c_mtime[8];
    /// @brief File size (8 hex bytes).
    char c_filesize[8];
    /// @brief Device major (8 hex bytes).
    char c_devmajor[8];
    /// @brief Device minor (8 hex bytes).
    char c_devminor[8];
    /// @brief rdev major (8 hex bytes).
    char c_rdevmajor[8];
    /// @brief rdev minor (8 hex bytes).
    char c_rdevminor[8];
    /// @brief Name length including null (8 hex bytes).
    char c_namesize[8];
    /// @brief Header checksum (8 hex bytes).
    char c_check[8];
};

/// @brief Cpio mode type-test aliases.
#define C_ISDIR 0040000
#define C_ISREG 0100000
#define C_ISLNK 0120000

/// @brief Cpio mode type-test aliases.
#define C_ISFIFO 0010000
#define C_ISCHR 0020000
#define C_ISBLK 0060000
#define C_ISSOCK 0140000

/// @brief Cpio contiguous-file type-test alias.
#define C_ISCTG 0170000

#ifdef __cplusplus
}
#endif

#endif
