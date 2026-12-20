#ifndef _VICTORIOS_FMTMSG_H
#define _VICTORIOS_FMTMSG_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief No classification.
#define MM_NOCLASS 0
/// @brief Hardware error class label.
#define MM_HARD 0x01
/// @brief Software error class label.
#define MM_SOFT 0x02
/// @brief Firmware error class label.
#define MM_FIRM 0x04
/// @brief Application error class label.
#define MM_APPL 0x08
/// @brief Utility error class label.
#define MM_UTIL 0x10
/// @brief Operating system error class label.
#define MM_OPSYS 0x20
/// @brief Recoverable error.
#define MM_RECOVER 0x40
/// @brief Non-recoverable error.
#define MM_NRECOV 0x80

/// @brief No severity.
#define MM_NOSEV 0
/// @brief Halt severity.
#define MM_HALT 1
/// @brief Error severity.
#define MM_ERROR 2
/// @brief Warning severity.
#define MM_WARNING 3
/// @brief Informational severity.
#define MM_INFO 4

/// @brief Message written to the console.
#define MM_CONSOLE 0x01
/// @brief Message written to the error stream.
#define MM_ERROR_STREAM 0x02

/// @brief Success return from `fmtmsg`.
#define MM_OK 0
/// @brief Nothing was printed.
#define MM_NOMSG -1
/// @brief Invalid arguments.
#define MM_NOTOK -2

/// @brief Format and print a classified error message.
/// @param classification Bitmask of `MM_*` class and severity labels.
/// @param label Label string (`class:severity` form accepted loosely).
/// @param tag Unique message tag.
/// @param text Message text.
/// @param action Suggested action string.
/// @param component Component string.
/// @return `MM_OK` when printed, `MM_NOMSG`/`MM_NOTOK` otherwise.
int fmtmsg(long classification, const char* label, int severity, const char* text,
    const char* action, const char* tag);

#ifdef __cplusplus
}
#endif

#endif
