#ifndef _VICTORIOS_TAR_H
#define _VICTORIOS_TAR_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Length of a `USTAR` header block.
#define TMAGLEN 6
/// @brief Magic string `ustar` plus version.
#define TMAGIC "ustar"
/// @brief Version field value `00`.
#define TVERSION "00"
/// @brief Length of the name field.
#define TVERSLEN 2

/// @brief Old-style regular file type flag.
#define REGTYPE '0'
/// @brief Hard link type flag.
#define AREGTYPE '\0'
/// @brief Hard link type flag for tar headers.
#define LNKTYPE '1'
/// @brief Symbolic link type flag for tar headers.
#define SYMTYPE '2'
/// @brief Character device type flag for tar headers.
#define CHRTYPE '3'
/// @brief Block device type flag for tar headers.
#define BLKTYPE '4'
/// @brief Directory type flag for tar headers.
#define DIRTYPE '5'
/// @brief `FIFO` type flag for tar headers.
#define FIFOTYPE '6'
/// @brief Contiguous file type flag for tar headers.
#define CONTTYPE '7'
/// @brief Symbolic link type flag.
#define SYMTYPE '2'
/// @brief Directory type flag.
#define DIRTYPE '5'
/// @brief Block device type flag.
#define BLKTYPE '4'
/// @brief Character device type flag.
#define CHRTYPE '3'
/// @brief `FIFO` type flag.
#define FIFOTYPE '6'
/// @brief GNU long-name extension type flag.
#define GNUTYPE_LONGNAME 'L'
/// @brief GNU long-link extension type flag.
#define GNUTYPE_LONGLINK 'K'

/// @brief Length of the mode field in octal.
#define OLDMODLEN 8
/// @brief Length of the uid field in octal.
#define OLDUIDLEN 8
/// @brief Length of the gid field in octal.
#define OLDGIDLEN 8
/// @brief Length of the size field in octal.
#define OLDSIZELEN 12
/// @brief Length of the mtime field in octal.
#define OLDTIMELEN 12

/// @brief `USTAR` header block (512 bytes).
struct posix_header {
    /// @brief File name (100 bytes).
    char name[100];
    /// @brief Permission mode in octal (8 bytes).
    char mode[8];
    /// @brief Owner user id in octal (8 bytes).
    char uid[8];
    /// @brief Owner group id in octal (8 bytes).
    char gid[8];
    /// @brief File size in octal (12 bytes).
    char size[12];
    /// @brief Modification time in octal (12 bytes).
    char mtime[12];
    /// @brief Header checksum in octal (8 bytes).
    char chksum[8];
    /// @brief Type flag character.
    char typeflag;
    /// @brief Symbolic link target (100 bytes).
    char linkname[100];
    /// @brief Magic string `ustar`.
    char magic[6];
    /// @brief Version field `00`.
    char version[2];
    /// @brief Owner user name (32 bytes).
    char uname[32];
    /// @brief Owner group name (32 bytes).
    char gname[32];
    /// @brief Device major number (8 bytes).
    char devmajor[8];
    /// @brief Device minor number (8 bytes).
    char devminor[8];
    /// @brief Prefix path (155 bytes).
    char prefix[155];
};

/// @brief Tar header set-id and sticky mode bits.
#define TSUID 0004000
#define TSGID 0002000
#define TSVTX 0001000

/// @brief Tar header user permission aliases.
#define TUREAD 0000400
#define TUWRITE 0000200
#define TUEXEC 0000100

/// @brief Tar header group and other permission aliases.
#define TGREAD 0000040
#define TGWRITE 0000020
#define TGEXEC 0000010
#define TOREAD 0000004
#define TOWRITE 0000002
#define TOEXEC 0000001

#ifdef __cplusplus
}
#endif

#endif
