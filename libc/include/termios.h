#ifndef _VICTORIOS_TERMIOS_H
#define _VICTORIOS_TERMIOS_H
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Terminal mode flags type.
typedef unsigned int tcflag_t;
/// @brief Terminal special control character type.
typedef unsigned char cc_t;
/// @brief Terminal baud rate type.
typedef unsigned int speed_t;

/// @brief Number of special control character slots in `struct termios`.
#define NCCS 32

/// @brief Interrupt character index (`VINTR`).
#define VINTR 0
/// @brief Quit character index (`VQUIT`).
#define VQUIT 1
/// @brief Erase character index (`VERASE`).
#define VERASE 2
/// @brief Kill-line character index (`VKILL`).
#define VKILL 3
/// @brief End-of-file character index (`VEOF`).
#define VEOF 4
/// @brief Read timeout in deciseconds (`VTIME`).
#define VTIME 5
/// @brief Minimum byte count for non-canonical read (`VMIN`).
#define VMIN 6
/// @brief Start output character index (`VSTART`).
#define VSTART 8
/// @brief Stop output character index (`VSTOP`).
#define VSTOP 9
/// @brief Suspend character index (`VSUSP`).
#define VSUSP 10
/// @brief Additional end-of-line character index (`VEOL`).
#define VEOL 11

/// @brief Map carriage return to newline on input.
#define ICRNL 0000400
/// @brief Enable implementation-defined output processing.
#define OPOST 0000001
/// @brief Map newline to carriage-return newline on output.
#define ONLCR 0000004
/// @brief Enable terminal signal generation (`VINTR`, `VQUIT`).
#define ISIG 0000001
/// @brief Enable canonical line-editing mode.
#define ICANON 0000002
/// @brief Echo input characters back to output.
#define ECHO 0000010

/// @brief Apply `termios` change immediately.
#define TCSANOW 0
/// @brief Apply `termios` change after output drains.
#define TCSADRAIN 1
/// @brief Apply `termios` change after flushing input and output.
#define TCSAFLUSH 2

/// @brief Flush unread received data.
#define TCIFLUSH 0
/// @brief Flush untransmitted written data.
#define TCOFLUSH 1
/// @brief Flush both input and output queues.
#define TCIOFLUSH 2

/// @brief Hangup baud rate (`0`).
#define B0 0
/// @brief `50` baud rate.
#define B50 1
/// @brief `75` baud rate.
#define B75 2
/// @brief `110` baud rate.
#define B110 3
/// @brief `134` baud rate.
#define B134 4
/// @brief `150` baud rate.
#define B150 5
/// @brief `200` baud rate.
#define B200 6
/// @brief `300` baud rate.
#define B300 7
/// @brief `600` baud rate.
#define B600 8
/// @brief `1200` baud rate.
#define B1200 9
/// @brief `1800` baud rate.
#define B1800 10
/// @brief `2400` baud rate.
#define B2400 11
/// @brief `4800` baud rate.
#define B4800 12
/// @brief `9600` baud rate.
#define B9600 13
/// @brief `19200` baud rate.
#define B19200 14
/// @brief `38400` baud rate.
#define B38400 15
/// @brief `57600` baud rate.
#define B57600 4097
/// @brief `115200` baud rate.
#define B115200 4098
/// @brief `230400` baud rate.
#define B230400 4099

/// @brief Ignore break condition on input.
#define IGNBRK 0000001
/// @brief Signal interrupt on break.
#define BRKINT 0000002
/// @brief Ignore framing and parity errors.
#define IGNPAR 0000004
/// @brief Mark parity errors.
#define PARMRK 0000010
/// @brief Enable input parity checking.
#define INPCK 0000020
/// @brief Strip eighth bit on input.
#define ISTRIP 0000040
/// @brief Map newline to carriage return on input.
#define INLCR 0000100
/// @brief Ignore carriage return on input.
#define IGNCR 0000200
/// @brief Enable start/stop output flow control.
#define IXON 0002000
/// @brief Allow any character to restart output.
#define IXANY 0004000
/// @brief Enable start/stop input flow control.
#define IXOFF 0010000
/// @brief Map carriage return to newline on output.
#define OCRNL 0000010
/// @brief Suppress carriage return at column zero.
#define ONOCR 0000020
/// @brief Perform carriage return function on newline.
#define ONLRET 0000040
/// @brief Erase previous character on `VERASE`.
#define ECHOE 0000020
/// @brief Echo newline after `VKILL`.
#define ECHOK 0000040
/// @brief Echo newline even when `ECHO` is off.
#define ECHONL 0000100
/// @brief Disable input and output flush after interrupt signal.
#define NOFLSH 0000200
/// @brief Send `SIGTTOU` for background output.
#define TOSTOP 0000400
/// @brief Flush output queue toggle (`FLUSHO`).
#define FLUSHO 0010000
/// @brief Enable implementation-defined input processing.
#define IEXTEN 0100000
/// @brief Character size bitmask.
#define CSIZE 0000060
/// @brief 5-bit character size.
#define CS5 0000000
/// @brief 6-bit character size.
#define CS6 0000020
/// @brief 7-bit character size.
#define CS7 0000040
/// @brief 8-bit character size.
#define CS8 0000060
/// @brief Use two stop bits instead of one.
#define CSTOPB 0000100
/// @brief Enable receiver.
#define CREAD 0000200
/// @brief Enable parity generation and checking.
#define PARENB 0000400
/// @brief Use odd parity instead of even parity.
#define PARODD 0001000
/// @brief Hang up modem lines on last close.
#define HUPCL 0002000
/// @brief Ignore modem control lines.
#define CLOCAL 0004000

/// @brief POSIX terminal attribute configuration structure.
struct termios {
    /// @brief Input mode flags.
    tcflag_t c_iflag;
    /// @brief Output mode flags.
    tcflag_t c_oflag;
    /// @brief Control mode flags.
    tcflag_t c_cflag;
    /// @brief Local mode flags.
    tcflag_t c_lflag;
    /// @brief Line discipline identifier.
    cc_t c_line;
    /// @brief Special control character table.
    cc_t c_cc[NCCS];
    /// @brief Input baud rate.
    speed_t c_ispeed;
    /// @brief Output baud rate.
    speed_t c_ospeed;
};

/// @brief Query terminal attributes on `fd`.
/// @param fd Open terminal descriptor.
/// @param termios_p Output `termios` structure.
/// @return Zero on success, or `-1`.
int tcgetattr(int fd, struct termios* termios_p);

/// @brief Apply terminal attributes on `fd`.
/// @param fd Open terminal descriptor.
/// @param optional_actions Application timing (`TCSANOW`, `TCSADRAIN`, `TCSAFLUSH`).
/// @param termios_p Input `termios` structure.
/// @return Zero on success, or `-1`.
int tcsetattr(int fd, int optional_actions, const struct termios* termios_p);

/// @brief Discard queued data on terminal `fd`.
/// @param fd Open terminal descriptor.
/// @param queue_selector Queue selector (`TCIFLUSH`, `TCOFLUSH`, `TCIOFLUSH`).
/// @return Zero on success, or `-1`.
int tcflush(int fd, int queue_selector);

/// @brief Wait until all output written to `fd` transmits.
/// @param fd Open terminal descriptor.
/// @return Zero on success, or `-1`.
int tcdrain(int fd);

/// @brief Extract input baud rate from `termios_p`.
/// @param termios_p Terminal structure pointer.
/// @return Input baud rate.
speed_t cfgetispeed(const struct termios* termios_p);

/// @brief Extract output baud rate from `termios_p`.
/// @param termios_p Terminal structure pointer.
/// @return Output baud rate.
speed_t cfgetospeed(const struct termios* termios_p);

/// @brief Set input baud rate in `termios_p`.
/// @param termios_p Terminal structure pointer.
/// @param speed New input baud rate.
/// @return Zero on success, or `-1`.
int cfsetispeed(struct termios* termios_p, speed_t speed);

/// @brief Set output baud rate in `termios_p`.
/// @param termios_p Terminal structure pointer.
/// @param speed New output baud rate.
/// @return Zero on success, or `-1`.
int cfsetospeed(struct termios* termios_p, speed_t speed);

/// @brief Configure `termios_p` for raw non-canonical input and output.
/// @param termios_p Terminal structure pointer.
void cfmakeraw(struct termios* termios_p);

/// @brief Terminal control modes, flags, and special character indices.
#define IMAXBEL 0020000
#define IUTF8 0040000
#define OFILL 0000040
#define OFDEL 0000100
#define NLDLY 0000400
#define NL0 0000000
#define NL1 0000400
#define CRDLY 0003000
#define CR0 0000000
#define CR1 0001000
#define CR2 0002000
#define CR3 0003000
#define TABDLY 0014000
#define TAB0 0000000
#define TAB1 0004000
#define TAB2 0010000
#define TAB3 0014000
#define BSDLY 0020000
#define BS0 0000000
#define BS1 0020000
#define VTDLY 0040000
#define VT0 0000000
#define VT1 0040000
#define FFDLY 0100000
#define FF0 0000000
#define FF1 0100000
#define ECHOCTL 0001000
#define ECHOPRT 0002000
#define ECHOKE 0004000
#define PENDIN 0040000
#define TCIOFF 0
#define TCION 1
#define TCOOFF 2
#define TCOON 3
#define VEOL2 16

/// @brief Suspend or restart terminal transmission or reception.
/// @param fd Open terminal descriptor.
/// @param action `TCIOFF`, `TCION`, `TCOOFF`, or `TCOON`.
/// @return Zero on success, or `-1` with `errno` set.
int tcflow(int fd, int action);
/// @brief Get the session id of the terminal's controlling process.
/// @param fd Open terminal descriptor.
/// @return Session id, or `-1` with `errno` set.
pid_t tcgetsid(int fd);
/// @brief Send a break condition on a terminal.
/// @param fd Open terminal descriptor.
/// @param duration Break duration in tenths of a second, or zero for default.
/// @return Zero on success, or `-1` with `errno` set.
int tcsendbreak(int fd, int duration);
#ifdef __cplusplus
}
#endif

#endif
