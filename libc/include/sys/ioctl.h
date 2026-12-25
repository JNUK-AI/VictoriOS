#ifndef _VICTORIOS_SYS_IOCTL_H
#define _VICTORIOS_SYS_IOCTL_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Construct a generic `ioctl` request code.
#define _IOC(dir, type, nr, size)                                                                                      \
    (((unsigned int)(dir) << 30) | ((unsigned int)(size) << 16) | ((unsigned int)(type) << 8) | ((unsigned int)(nr)))
/// @brief Construct a parameterless `ioctl` request code.
#define _IO(type, nr) _IOC(0U, type, nr, 0U)
/// @brief Construct a read-from-driver `ioctl` request code.
#define _IOR(type, nr, size) _IOC(2U, type, nr, sizeof(size))
/// @brief Construct a write-to-driver `ioctl` request code.
#define _IOW(type, nr, size) _IOC(1U, type, nr, sizeof(size))
/// @brief Construct a bidirectional `ioctl` request code.
#define _IOWR(type, nr, size) _IOC(3U, type, nr, sizeof(size))

/// @brief Query terminal attributes (`termios`).
#define TCGETS 0x5401U
/// @brief Set terminal attributes immediately.
#define TCSETS 0x5402U
/// @brief Set terminal attributes after draining output.
#define TCSETSW 0x5403U
/// @brief Set terminal attributes after flushing input and output.
#define TCSETSF 0x5404U
/// @brief Query terminal foreground process group ID.
#define TIOCGPGRP 0x540FU
/// @brief Set terminal foreground process group ID.
#define TIOCSPGRP 0x5410U
/// @brief Query terminal window dimensions.
#define TIOCGWINSZ 0x5413U
/// @brief Set terminal window dimensions.
#define TIOCSWINSZ 0x5414U
/// @brief Configure non-blocking mode on a descriptor.
#define FIONBIO 0x5421U
/// @brief Query readable byte count buffered on a descriptor.
#define FIONREAD 0x541BU
/// @brief Make terminal the controlling terminal of the calling session.
#define TIOCSCTTY 0x540EU

/// @brief Terminal window row and column dimensions.
struct winsize {
    /// @brief Character row count.
    unsigned short ws_row;
    /// @brief Character column count.
    unsigned short ws_col;
    /// @brief Horizontal pixel width.
    unsigned short ws_xpixel;
    /// @brief Vertical pixel height.
    unsigned short ws_ypixel;
};

/// @brief Perform device-specific `ioctl` request on descriptor `fd`.
/// @param fd Open device or terminal descriptor.
/// @param request Encoded `ioctl` request number.
/// @return Zero or request-specific non-negative value, or `-1`.
int ioctl(int fd, unsigned long request, ...);

#ifdef __cplusplus
}
#endif

#endif
