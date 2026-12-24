#ifndef _VICTORIOS_SYSLOG_H
#define _VICTORIOS_SYSLOG_H

#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief System is unusable priority.
#define LOG_EMERG 0
/// @brief Action required immediately priority.
#define LOG_ALERT 1
/// @brief Critical condition priority.
#define LOG_CRIT 2
/// @brief Error condition priority.
#define LOG_ERR 3
/// @brief Warning condition priority.
#define LOG_WARNING 4
/// @brief `openlog` flag: do not wait for child processes.
#define LOG_NOWAIT 0x10
/// @brief Normal significant condition priority.
#define LOG_NOTICE 5
/// @brief Informational message priority.
#define LOG_INFO 6
/// @brief Debug-level message priority.
#define LOG_DEBUG 7
/// @brief Build a log mask enabling all priorities up through `pri`.
#define LOG_UPTO(pri) ((1 << ((pri) + 1)) - 1)

/// @brief Include caller `PID` with each log message.
#define LOG_PID 0x01
/// @brief Write to system console when logger is unavailable.
#define LOG_CONS 0x02
/// @brief Delay opening connection until first `syslog` call.
#define LOG_ODELAY 0x04
/// @brief Open connection immediately.
#define LOG_NDELAY 0x08
/// @brief Echo messages to standard error stream.
#define LOG_PERROR 0x20

/// @brief Kernel facility identifier.
#define LOG_KERN (0 << 3)
/// @brief Generic user-level facility identifier.
#define LOG_USER (1 << 3)
/// @brief System daemon facility identifier.
#define LOG_DAEMON (3 << 3)
/// @brief Security and authorisation facility identifier.
#define LOG_AUTH (4 << 3)
/// @brief Local-use zero facility identifier.
#define LOG_LOCAL0 (16 << 3)

/// @brief Construct priority bitmask for `setlogmask`.
#define LOG_MASK(pri) (1 << (pri))

/// @brief Open system logger connection with program tag `ident`.
/// @param ident Prefix identifier string, or `NULL`.
/// @param option Bitwise combination of `LOG_*` option flags.
/// @param facility Default facility code (`LOG_*`).
void openlog(const char* ident, int option, int facility);

/// @brief Emit a formatted system log message at `priority`.
/// @param priority Priority and optional facility code.
/// @param format `printf`-style format string.
void syslog(int priority, const char* format, ...);

/// @brief Emit a formatted system log message using `va_list`.
/// @param priority Priority and optional facility code.
/// @param format `printf`-style format string.
/// @param ap Variadic argument list.
void vsyslog(int priority, const char* format, va_list ap);

/// @brief Close active system logger connection.
void closelog(void);

/// @brief Set log priority mask and return previous mask.
/// @param mask New priority bitmask, or `0` to query.
/// @return Previous priority bitmask.
int setlogmask(int mask);

/// @brief `syslog` facility and option constants.
#define LOG_MAIL 2 << 3
#define LOG_SYSLOG 5 << 3
#define LOG_LPR 6 << 3
#define LOG_NEWS 7 << 3
#define LOG_UUCP 8 << 3
#define LOG_CRON 9 << 3
#define LOG_AUTHPRIV 10 << 3
#define LOG_FTP 11 << 3
#define LOG_LOCAL1 17 << 3
#define LOG_LOCAL2 18 << 3
#define LOG_LOCAL3 19 << 3
#define LOG_LOCAL4 20 << 3
#define LOG_LOCAL5 21 << 3
#define LOG_LOCAL6 22 << 3
#define LOG_LOCAL7 23 << 3

#ifdef __cplusplus
}
#endif

#endif
