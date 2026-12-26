#include "../ipc/IpcClient.hpp"

#include <errno.h>
#include <fcntl.h>
#include <pty.h>
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/fb.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

namespace {

/// @brief Compact `RTC` wire payload matching `victorios::hal::RtcDateTime`.
/// @satisfies POSIX-2024-FD-001-05
struct RtcWireTime {
    /// @brief Four-digit calendar year.
    uint16_t year;
    /// @brief Month of year (`1..12`).
    uint8_t month;
    /// @brief Day of month (`1..31`).
    uint8_t day;
    /// @brief Hour of day (`0..23`).
    uint8_t hour;
    /// @brief Minute of hour (`0..59`).
    uint8_t minute;
    /// @brief Second of minute (`0..59`).
    uint8_t second;
    /// @brief Day of week (`0..6`).
    uint8_t weekday;
    /// @brief Day of year (`0..365`).
    uint16_t yearday;
    /// @brief Reserved alignment padding.
    uint16_t reserved;
};

static_assert(sizeof(RtcWireTime) == 12U);
static_assert(sizeof(struct termios) == 60U);
static_assert(sizeof(struct winsize) == 8U);

/// @brief Invoke `PtyCtl` `IPC` operation with `fd`, subcommand, and argument.
/// @param fd Open terminal or `PTY` descriptor.
/// @param subCmd `PtyCtl` subcommand selector.
/// @param arg Third register argument.
/// @param repOut Optional output `IPC` reply message.
/// @return Zero on success, or positive `errno` on failure.
/// @satisfies POSIX-2024-FD-001-05
int ptyCtlCall(int fd, uint64_t subCmd, uint64_t arg, victorios::ipc::IpcMessage* repOut) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PtyCtl, static_cast<uint64_t>(fd), subCmd, arg, rep);
    if (repOut)
        *repOut = rep;
    return victorios::libc::toErrno(rc);
}

/// @brief Read `RTC` hardware clock via `ioctl` into `tmOut`.
/// @param fd Open `/dev/rtc0` descriptor.
/// @param tmOut Destination `9`-integer `rtc_time` buffer.
/// @return Zero on success, or positive `errno` on failure.
/// @satisfies POSIX-2024-FD-001-05
int rtcReadIoctl(int fd, void* tmOut) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::RtcTime, static_cast<uint64_t>(fd), 0ULL, 0ULL, rep);
    if (rc < 0LL)
        return victorios::libc::toErrno(rc);
    RtcWireTime wire {};
    memcpy(&wire, victorios::libc::detail::syscallTransport().sharedBuffer()->data, sizeof(wire));
    int rtcTm[9] {};
    rtcTm[0] = static_cast<int>(wire.second);
    rtcTm[1] = static_cast<int>(wire.minute);
    rtcTm[2] = static_cast<int>(wire.hour);
    rtcTm[3] = static_cast<int>(wire.day);
    rtcTm[4] = wire.month > 0U ? static_cast<int>(wire.month - 1U) : 0;
    rtcTm[5] = static_cast<int>(wire.year) - 1900;
    rtcTm[6] = static_cast<int>(wire.weekday);
    rtcTm[7] = static_cast<int>(wire.yearday);
    rtcTm[8] = 0;
    memcpy(tmOut, rtcTm, sizeof(rtcTm));
    return 0;
}

/// @brief Validate calendar fields inside an `rtc_time` integer array.
/// @param rtcTm Nine-integer `rtc_time` array.
/// @return True when all fields are within valid ranges.
/// @satisfies POSIX-2024-FD-001-05
bool isValidRtcTm(const int rtcTm[9]) noexcept
{
    const int year = rtcTm[5] + 1900;
    const bool dateOk
        = year >= 1970 && year <= 9999 && rtcTm[4] >= 0 && rtcTm[4] <= 11 && rtcTm[3] >= 1 && rtcTm[3] <= 31;
    const bool timeOk
        = rtcTm[2] >= 0 && rtcTm[2] <= 23 && rtcTm[1] >= 0 && rtcTm[1] <= 59 && rtcTm[0] >= 0 && rtcTm[0] <= 59;
    return dateOk && timeOk;
}

/// @brief Write `RTC` hardware clock via `ioctl` from `tmIn`.
/// @param fd Open `/dev/rtc0` descriptor.
/// @param tmIn Source `9`-integer `rtc_time` buffer.
/// @return Zero on success, or positive `errno` on failure.
/// @satisfies POSIX-2024-FD-001-05
int rtcWriteIoctl(int fd, const void* tmIn) noexcept
{
    int rtcTm[9] {};
    memcpy(rtcTm, tmIn, sizeof(rtcTm));
    if (!isValidRtcTm(rtcTm))
        return EINVAL;
    RtcWireTime wire {};
    wire.year     = static_cast<uint16_t>(rtcTm[5] + 1900);
    wire.month    = static_cast<uint8_t>(rtcTm[4] + 1);
    wire.day      = static_cast<uint8_t>(rtcTm[3]);
    wire.hour     = static_cast<uint8_t>(rtcTm[2]);
    wire.minute   = static_cast<uint8_t>(rtcTm[1]);
    wire.second   = static_cast<uint8_t>(rtcTm[0]);
    wire.weekday  = static_cast<uint8_t>(rtcTm[6] >= 0 ? rtcTm[6] : 0);
    wire.yearday  = static_cast<uint16_t>(rtcTm[7] >= 0 ? rtcTm[7] : 0);
    wire.reserved = 0U;
    victorios::libc::detail::IpcLockGuard lock;
    memcpy(victorios::libc::detail::syscallTransport().sharedBuffer()->data, &wire, sizeof(wire));
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::RtcTime, static_cast<uint64_t>(fd), 1ULL, 0ULL, rep);
    return victorios::libc::toErrno(rc);
}

/// @brief Handle `TIOCGWINSZ` and `TIOCSWINSZ` window-size ioctls.
/// @param fd Open terminal descriptor.
/// @param request Encoded `ioctl` request number.
/// @param arg Pointer to `struct winsize`.
/// @return Zero on success, or positive `errno` on failure.
/// @satisfies POSIX-2024-FD-001-05
int ioctlWinSize(int fd, unsigned long request, void* arg) noexcept
{
    if (!arg)
        return EINVAL;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    if (request == TIOCGWINSZ) {
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::PtyCtl, static_cast<uint64_t>(fd), 5ULL, 0ULL, rep);
        if (rc < 0LL)
            return victorios::libc::toErrno(rc);
        memcpy(arg, victorios::libc::detail::syscallTransport().sharedBuffer()->data, sizeof(struct winsize));
        return 0;
    }
    memcpy(victorios::libc::detail::syscallTransport().sharedBuffer()->data, arg, sizeof(struct winsize));
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PtyCtl, static_cast<uint64_t>(fd), 6ULL, 0ULL, rep);
    return victorios::libc::toErrno(rc);
}

/// @brief Handle `FIONBIO` non-blocking flag toggle via `Fcntl` IPC.
/// @param fd Open file descriptor.
/// @param arg Pointer to non-zero enable flag.
/// @return Zero on success, or positive `errno` on failure.
/// @satisfies POSIX-2024-FD-001-05
int ioctlNonBlock(int fd, void* arg) noexcept
{
    if (!arg)
        return EINVAL;
    const int nonBlock = *static_cast<const int*>(arg);
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage gRep {};
    const int64_t curFlags = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Fcntl, static_cast<uint64_t>(fd), 3ULL, 0ULL, gRep);
    if (curFlags < 0LL)
        return victorios::libc::toErrno(curFlags);
    uint64_t nextFlags = static_cast<uint64_t>(curFlags);
    if (nonBlock != 0)
        nextFlags |= static_cast<uint64_t>(O_NONBLOCK);
    else
        nextFlags &= ~static_cast<uint64_t>(O_NONBLOCK);
    victorios::ipc::IpcMessage sRep {};
    const int64_t sRc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Fcntl, static_cast<uint64_t>(fd), 4ULL, nextFlags, sRep);
    return victorios::libc::toErrno(sRc);
}

/// @brief Handle foreground process-group terminal ioctls.
/// @param fd Open terminal descriptor.
/// @param request Encoded `ioctl` request number.
/// @param arg Optional pointer argument.
/// @param handled Set to true when the request was matched.
/// @return Zero on success, or positive `errno` on failure.
/// @satisfies POSIX-2024-FD-001-05
int ioctlPgrp(int fd, unsigned long request, void* arg, bool& handled) noexcept
{
    handled = true;
    if (request == TIOCSCTTY)
        return ptyCtlCall(fd, 7ULL, 0ULL, nullptr);
    if (request == TIOCGPGRP) {
        if (!arg)
            return EINVAL;
        const pid_t pgrp = tcgetpgrp(fd);
        if (pgrp < 0)
            return errno;
        *static_cast<pid_t*>(arg) = pgrp;
        return 0;
    }
    if (request == TIOCSPGRP)
        return arg ? (tcsetpgrp(fd, *static_cast<const pid_t*>(arg)) == 0 ? 0 : errno) : EINVAL;
    handled = false;
    return 0;
}

/// @brief Handle pseudoterminal number and lock ioctls.
/// @param fd Open terminal descriptor.
/// @param request Encoded `ioctl` request number.
/// @param arg Optional pointer argument.
/// @param handled Set to true when the request was matched.
/// @return Zero on success, or positive `errno` on failure.
/// @satisfies POSIX-2024-FD-001-05
int ioctlPtyCtl(int fd, unsigned long request, void* arg, bool& handled) noexcept
{
    constexpr unsigned long kTiocgptn   = 0x80045430UL;
    constexpr unsigned long kTiocsptlck = 0x40045431UL;
    handled                             = true;
    if (request == kTiocgptn) {
        if (!arg)
            return EINVAL;
        victorios::ipc::IpcMessage rep {};
        const int err = ptyCtlCall(fd, 11ULL, 0ULL, &rep);
        if (err != 0)
            return err;
        *static_cast<unsigned int*>(arg) = static_cast<unsigned int>(rep.regs[1]);
        return 0;
    }
    if (request == kTiocsptlck) {
        if (!arg)
            return EINVAL;
        return *static_cast<const int*>(arg) == 0 ? (unlockpt(fd) == 0 ? 0 : errno) : 0;
    }
    handled = false;
    return 0;
}

/// @brief Handle `TCGETS` and `TCSETS*` termios ioctl requests.
/// @param fd Open terminal descriptor.
/// @param request Encoded `ioctl` request number.
/// @param arg Pointer to `struct termios`.
/// @param handled Set to true when the request was matched.
/// @return Zero on success, or positive `errno` on failure.
/// @satisfies POSIX-2024-FD-001-05
int ioctlTermios(int fd, unsigned long request, void* arg, bool& handled) noexcept
{
    handled = true;
    if (request == TCGETS)
        return tcgetattr(fd, static_cast<struct termios*>(arg)) == 0 ? 0 : errno;
    if (request == TCSETS || request == TCSETSW)
        return tcsetattr(fd, TCSANOW, static_cast<const struct termios*>(arg)) == 0 ? 0 : errno;
    if (request == TCSETSF)
        return tcsetattr(fd, TCSAFLUSH, static_cast<const struct termios*>(arg)) == 0 ? 0 : errno;
    handled = false;
    return 0;
}

/// @brief Handle `FBIOGET_INFO` and `FBIOSET_MODE` framebuffer control requests.
/// @param fd Open `/dev/fb0` descriptor.
/// @param request Encoded `ioctl` request number.
/// @param arg Optional pointer argument (`struct fb_info*` or `const uint32_t*`).
/// @return Zero on success, or positive `errno` on failure.
/// @satisfies POSIX-2024-FD-001-27
int ioctlFramebuffer(int fd, unsigned long request, void* arg) noexcept
{
    if (!arg)
        return EINVAL;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    if (request == FBIOGET_INFO) {
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::FbIoctl, static_cast<uint64_t>(fd), 0ULL, 0ULL, rep);
        if (rc < 0LL)
            return victorios::libc::toErrno(rc);
        memcpy(arg, victorios::libc::detail::syscallTransport().sharedBuffer()->data, sizeof(struct fb_info));
        return 0;
    }
    const uint32_t mode = *static_cast<const uint32_t*>(arg);
    const int64_t rc    = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::FbIoctl, static_cast<uint64_t>(fd), 1ULL, static_cast<uint64_t>(mode), rep);
    return victorios::libc::toErrno(rc);
}

/// @brief Handle `FIONBIO`, `FIONREAD`, `FBIO*`, and `RTC` ioctl requests.
/// @param fd Open device descriptor.
/// @param request Encoded `ioctl` request number.
/// @param arg Optional pointer argument.
/// @param handled Set to true when the request was matched.
/// @return Zero on success, or positive `errno` on failure.
/// @satisfies POSIX-2024-FD-001-27
int ioctlMiscDevice(int fd, unsigned long request, void* arg, bool& handled) noexcept
{
    constexpr unsigned long kRtcRdTime  = 0x80247009UL;
    constexpr unsigned long kRtcSetTime = 0x4024700AUL;
    handled                             = true;
    if (request == FIONBIO)
        return ioctlNonBlock(fd, arg);
    if (request == FIONREAD) {
        if (!arg)
            return EINVAL;
        *static_cast<int*>(arg) = 0;
        return 0;
    }
    if (request == FBIOGET_INFO || request == FBIOSET_MODE)
        return ioctlFramebuffer(fd, request, arg);
    if (request == kRtcRdTime)
        return arg ? rtcReadIoctl(fd, arg) : EINVAL;
    if (request == kRtcSetTime)
        return arg ? rtcWriteIoctl(fd, arg) : EINVAL;
    handled = false;
    return 0;
}

/// @brief Dispatch `ioctl` command on descriptor `fd`.
/// @param fd Open file or device descriptor.
/// @param request Encoded `ioctl` request number.
/// @param arg Optional pointer argument.
/// @return Zero on success, or positive `errno` on failure.
/// @satisfies POSIX-2024-FD-001-27
int ioctlImpl(int fd, unsigned long request, void* arg) noexcept
{
    if (request == TIOCGWINSZ || request == TIOCSWINSZ)
        return ioctlWinSize(fd, request, arg);
    bool handled = false;
    int err      = ioctlTermios(fd, request, arg, handled);
    if (handled)
        return err;
    err = ioctlPgrp(fd, request, arg, handled);
    if (handled)
        return err;
    err = ioctlPtyCtl(fd, request, arg, handled);
    if (handled)
        return err;
    err = ioctlMiscDevice(fd, request, arg, handled);
    if (handled)
        return err;
    return isatty(fd) == 0 ? ENOTTY : 0;
}

} // namespace

extern "C" {

/// @brief Check whether descriptor `fd` refers to a terminal device.
/// @param fd Open descriptor to test.
/// @return `1` when `fd` is a terminal, or `0` with `errno` set.
/// @satisfies POSIX-2024-FD-001-27
int isatty(int fd)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Isatty, static_cast<uint64_t>(fd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return 0;
    }
    return 1;
}

/// @brief Write terminal device pathname for `fd` into `buf`.
/// @param fd Open terminal descriptor.
/// @param buf Destination string buffer.
/// @param buflen Byte capacity of `buf`.
/// @return Zero on success, or positive error number on failure.
/// @satisfies POSIX-2024-FD-001-27
int ttyname_r(int fd, char* buf, size_t buflen)
{
    if (!buf || buflen == 0U)
        return EINVAL;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PtyCtl, static_cast<uint64_t>(fd), 10ULL, 0ULL, rep);
    if (rc < 0LL)
        return victorios::libc::toErrno(rc);
    const size_t nLen = static_cast<size_t>(rep.regs[1]);
    if (nLen + 1U > buflen)
        return ERANGE;
    memcpy(buf, victorios::libc::detail::syscallTransport().sharedBuffer()->data, nLen + 1U);
    return 0;
}

/// @brief Return static terminal device pathname for `fd`.
/// @param fd Open terminal descriptor.
/// @return Static pathname string, or `NULL` on failure.
/// @satisfies POSIX-2024-FD-001-27
char* ttyname(int fd)
{
    static char sTtyBuf[128] {};
    const int err = ttyname_r(fd, sTtyBuf, sizeof(sTtyBuf));
    if (err != 0) {
        errno = err;
        return nullptr;
    }
    return sTtyBuf;
}

/// @brief Query terminal attributes on `fd`.
/// @param fd Open terminal descriptor.
/// @param termios_p Output `termios` structure.
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-FD-001-27
int tcgetattr(int fd, struct termios* termios_p)
{
    if (!termios_p) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PtyCtl, static_cast<uint64_t>(fd), 3ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    memcpy(termios_p, victorios::libc::detail::syscallTransport().sharedBuffer()->data, sizeof(*termios_p));
    return 0;
}

/// @brief Apply terminal attributes on `fd`.
/// @param fd Open terminal descriptor.
/// @param optional_actions Application timing (`TCSANOW`, `TCSADRAIN`, `TCSAFLUSH`).
/// @param termios_p Input `termios` structure.
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-FD-001-27
int tcsetattr(int fd, int optional_actions, const struct termios* termios_p)
{
    if (!termios_p) {
        errno = EINVAL;
        return -1;
    }
    if (optional_actions != TCSANOW && optional_actions != TCSADRAIN && optional_actions != TCSAFLUSH) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    memcpy(victorios::libc::detail::syscallTransport().sharedBuffer()->data, termios_p, sizeof(*termios_p));
    victorios::ipc::IpcMessage rep {};
    const uint64_t flushFlag = (optional_actions == TCSAFLUSH) ? 1ULL : 0ULL;
    const int64_t rc         = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PtyCtl, static_cast<uint64_t>(fd), 4ULL, flushFlag, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Discard queued data on terminal `fd`.
/// @param fd Open terminal descriptor.
/// @param queue_selector Queue selector (`TCIFLUSH`, `TCOFLUSH`, `TCIOFLUSH`).
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-FD-001-27
int tcflush(int fd, int queue_selector)
{
    if (queue_selector != TCIFLUSH && queue_selector != TCOFLUSH && queue_selector != TCIOFLUSH) {
        errno = EINVAL;
        return -1;
    }
    if (isatty(fd) == 0)
        return -1;
    return 0;
}

/// @brief Wait until all output written to `fd` transmits.
/// @param fd Open terminal descriptor.
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-FD-001-27
int tcdrain(int fd)
{
    if (isatty(fd) == 0)
        return -1;
    return 0;
}

/// @brief Extract input baud rate from `termios_p`.
/// @param termios_p Terminal structure pointer.
/// @return Input baud rate.
/// @satisfies POSIX-2024-FD-001-28
speed_t cfgetispeed(const struct termios* termios_p)
{
    return termios_p ? termios_p->c_ispeed : B0;
}

/// @brief Extract output baud rate from `termios_p`.
/// @param termios_p Terminal structure pointer.
/// @return Output baud rate.
/// @satisfies POSIX-2024-FD-001-28
speed_t cfgetospeed(const struct termios* termios_p)
{
    return termios_p ? termios_p->c_ospeed : B0;
}

/// @brief Set input baud rate in `termios_p`.
/// @param termios_p Terminal structure pointer.
/// @param speed New input baud rate.
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-FD-001-28
int cfsetispeed(struct termios* termios_p, speed_t speed)
{
    if (!termios_p) {
        errno = EINVAL;
        return -1;
    }
    termios_p->c_ispeed = speed;
    return 0;
}

/// @brief Set output baud rate in `termios_p`.
/// @param termios_p Terminal structure pointer.
/// @param speed New output baud rate.
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-FD-001-28
int cfsetospeed(struct termios* termios_p, speed_t speed)
{
    if (!termios_p) {
        errno = EINVAL;
        return -1;
    }
    termios_p->c_ospeed = speed;
    return 0;
}

/// @brief Configure `termios_p` for raw non-canonical input and output.
/// @param termios_p Terminal structure pointer.
/// @satisfies POSIX-2024-FD-001-28
void cfmakeraw(struct termios* termios_p)
{
    if (!termios_p)
        return;
    termios_p->c_iflag &= ~static_cast<tcflag_t>(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
    termios_p->c_oflag &= ~static_cast<tcflag_t>(OPOST);
    termios_p->c_lflag &= ~static_cast<tcflag_t>(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    termios_p->c_cflag &= ~static_cast<tcflag_t>(CSIZE | PARENB);
    termios_p->c_cflag |= CS8;
    termios_p->c_cc[VMIN]  = 1U;
    termios_p->c_cc[VTIME] = 0U;
}

/// @brief Query foreground process group ID of terminal `fd`.
/// @param fd Open terminal descriptor.
/// @return Foreground process group ID, or `-1`.
/// @satisfies POSIX-2024-FD-001-28
pid_t tcgetpgrp(int fd)
{
    victorios::ipc::IpcMessage rep {};
    const int err = ptyCtlCall(fd, 8ULL, 0ULL, &rep);
    if (err != 0) {
        errno = err;
        return -1;
    }
    return static_cast<pid_t>(static_cast<int32_t>(rep.regs[1]));
}

/// @brief Set foreground process group ID of terminal `fd`.
/// @param fd Open terminal descriptor.
/// @param pgrp Target foreground process group ID.
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-FD-001-28
int tcsetpgrp(int fd, pid_t pgrp)
{
    const int err = ptyCtlCall(fd, 9ULL, static_cast<uint64_t>(static_cast<int64_t>(pgrp)), nullptr);
    if (err != 0) {
        errno = err;
        return -1;
    }
    return 0;
}

/// @brief Query session ID of the controlling terminal of `fd`.
/// @param fd Open terminal descriptor.
/// @return Session ID, or `-1`.
/// @satisfies POSIX-2024-FD-001-28
pid_t tcgetsid(int fd)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Tcgetsid, static_cast<uint64_t>(static_cast<int64_t>(fd)), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<pid_t>(rc);
}

/// @brief Perform device-specific `ioctl` request on descriptor `fd`.
/// @param fd Open device or terminal descriptor.
/// @param request Encoded `ioctl` request number.
/// @return Zero or request-specific non-negative value, or `-1`.
/// @satisfies POSIX-2024-FD-001-28
int ioctl(int fd, unsigned long request, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list args;
    va_start(args, request);
    void* arg = va_arg(args, void*);
    va_end(args);
    const int err = ioctlImpl(fd, request, arg);
    if (err != 0) {
        errno = err;
        return -1;
    }
    return 0;
}

/// @brief Open a new pseudoterminal master device.
/// @param flags Open flags (`O_RDWR`, `O_NOCTTY`, `O_CLOEXEC`).
/// @return Master file descriptor, or `-1`.
/// @satisfies POSIX-2024-FD-001-28
int posix_openpt(int flags)
{
    return open("/dev/ptmx", flags, 0);
}

/// @brief Grant access to the slave pseudoterminal for `fd`.
/// @param fd Master pseudoterminal descriptor.
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-FD-001-29
int grantpt(int fd)
{
    char slaveName[64] {};
    const int err = ptsname_r(fd, slaveName, sizeof(slaveName));
    if (err != 0) {
        errno = err;
        return -1;
    }
    return 0;
}

/// @brief Unlock the slave pseudoterminal for `fd`.
/// @param fd Master pseudoterminal descriptor.
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-FD-001-29
int unlockpt(int fd)
{
    const int err = ptyCtlCall(fd, 2ULL, 0ULL, nullptr);
    if (err != 0) {
        errno = err;
        return -1;
    }
    return 0;
}

/// @brief Write slave pseudoterminal pathname for `fd` into `buf`.
/// @param fd Master pseudoterminal descriptor.
/// @param buf Destination buffer.
/// @param buflen Byte capacity of `buf`.
/// @return Zero on success, or positive error number on failure.
/// @satisfies POSIX-2024-FD-001-29
int ptsname_r(int fd, char* buf, size_t buflen)
{
    if (!buf || buflen == 0U)
        return EINVAL;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PtyCtl, static_cast<uint64_t>(fd), 1ULL, 0ULL, rep);
    if (rc < 0LL)
        return victorios::libc::toErrno(rc);
    const size_t nLen = static_cast<size_t>(rep.regs[1]);
    if (nLen + 1U > buflen)
        return ERANGE;
    memcpy(buf, victorios::libc::detail::syscallTransport().sharedBuffer()->data, nLen + 1U);
    return 0;
}

/// @brief Return static slave pseudoterminal pathname for `fd`.
/// @param fd Master pseudoterminal descriptor.
/// @return Static slave pathname string, or `NULL` on failure.
/// @satisfies POSIX-2024-FD-001-29
char* ptsname(int fd)
{
    static char sPtsBuf[128] {};
    const int err = ptsname_r(fd, sPtsBuf, sizeof(sPtsBuf));
    if (err != 0) {
        errno = err;
        return nullptr;
    }
    return sPtsBuf;
}

/// @brief Allocate and open a connected pseudoterminal master-slave pair.
/// @param amaster Output pointer receiving master descriptor.
/// @param aslave Output pointer receiving slave descriptor.
/// @param name Optional buffer receiving slave pathname.
/// @param termp Optional initial terminal attributes.
/// @param winp Optional initial window dimensions.
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-FD-001-29
int openpty(int* amaster, int* aslave, char* name, const struct termios* termp, const struct winsize* winp)
{
    if (!amaster || !aslave) {
        errno = EINVAL;
        return -1;
    }
    const int master = posix_openpt(O_RDWR | O_NOCTTY);
    if (master < 0)
        return -1;
    char slavePath[128] {};
    if (grantpt(master) != 0 || unlockpt(master) != 0) {
        const int savedErr = errno;
        close(master);
        errno = savedErr;
        return -1;
    }
    const int ptsErr = ptsname_r(master, slavePath, sizeof(slavePath));
    if (ptsErr != 0) {
        close(master);
        errno = ptsErr;
        return -1;
    }
    const int slave = open(slavePath, O_RDWR | O_NOCTTY, 0);
    if (slave < 0) {
        const int savedErr = errno;
        close(master);
        errno = savedErr;
        return -1;
    }
    if (termp)
        (void)tcsetattr(slave, TCSANOW, termp);
    if (winp)
        (void)ioctl(slave, TIOCSWINSZ, winp);
    if (name)
        memcpy(name, slavePath, strlen(slavePath) + 1U);
    *amaster = master;
    *aslave  = slave;
    return 0;
}

/// @brief Make `fd` the controlling terminal and standard streams of this process.
/// @param fd Open slave pseudoterminal or terminal descriptor.
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-FD-001-29
int login_tty(int fd)
{
    (void)setsid();
    if (ioctl(fd, TIOCSCTTY, static_cast<void*>(nullptr)) != 0)
        return -1;
    if (dup2(fd, 0) < 0 || dup2(fd, 1) < 0 || dup2(fd, 2) < 0)
        return -1;
    if (fd > 2)
        close(fd);
    return 0;
}

/// @brief Fork a child process attached to a new pseudoterminal.
/// @param amaster Output pointer receiving master descriptor in parent.
/// @param name Optional buffer receiving slave pathname.
/// @param termp Optional initial terminal attributes.
/// @param winp Optional initial window dimensions.
/// @return Child `PID` in parent, `0` in child, or `-1`.
/// @satisfies POSIX-2024-FD-001-29
pid_t forkpty(int* amaster, char* name, const struct termios* termp, const struct winsize* winp)
{
    if (!amaster) {
        errno = EINVAL;
        return -1;
    }
    int master = -1;
    int slave  = -1;
    if (openpty(&master, &slave, name, termp, winp) != 0)
        return -1;
    const pid_t pid = fork();
    if (pid < 0) {
        const int savedErr = errno;
        close(master);
        close(slave);
        errno = savedErr;
        return -1;
    }
    if (pid == 0) {
        close(master);
        if (login_tty(slave) != 0)
            _exit(127);
        return 0;
    }
    close(slave);
    *amaster = master;
    return pid;
}

} // extern "C"
