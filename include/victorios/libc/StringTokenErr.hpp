#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding POSIX error tables, version comparison, and explicit zeroisation.
namespace victorios::libc {

/// @brief Test whether `ch` is a decimal digit (`0`..`9`).
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when `ch` is a decimal digit.
/// @satisfies POSIX-2024-STR-001-23
constexpr int isDigit(int ch) noexcept
{
    return ((ch >= '0') && (ch <= '9')) ? 1 : 0;
}

/// @brief Internal lookup tables for version, error, and signal formatting.
namespace detail {

/// @brief Convert ASCII character to lowercase.
/// @param c Input byte character.
/// @return Lowercase ASCII character.
/// @satisfies POSIX-2024-STR-001-23
inline constexpr char toLowerAscii(char c) noexcept
{
    return ((c >= 'A') && (c <= 'Z')) ? static_cast<char>(c + ('a' - 'A')) : c;
}

/// @brief Convert ASCII character to uppercase.
/// @param c Input byte character.
/// @return Uppercase ASCII character.
/// @satisfies POSIX-2024-STR-001-23
inline constexpr char toUpperAscii(char c) noexcept
{
    return ((c >= 'a') && (c <= 'z')) ? static_cast<char>(c - ('a' - 'A')) : c;
}

/// @brief Compare two characters with optional case folding.
/// @param a First character.
/// @param b Second character.
/// @param icase True to ignore ASCII case differences.
/// @return True when characters match.
/// @satisfies POSIX-2024-STR-001-23
inline constexpr bool charsEqual(char a, char b, bool icase) noexcept
{
    return icase ? (toLowerAscii(a) == toLowerAscii(b)) : (a == b);
}

/// @brief Length of the valid `UTF-8` sequence starting at lead byte `c`.
/// @param c Lead byte value.
/// @return Sequence length (`1..4`), or `0` when `c` cannot start a sequence.
/// @satisfies POSIX-2024-STR-001-23
inline constexpr int utf8LeadLen(unsigned char c) noexcept
{
    if (c < 0x80U)
        return 1;
    if (c < 0xC2U)
        return 0;
    if (c < 0xE0U)
        return 2;
    if (c < 0xF0U)
        return 3;
    if (c < 0xF5U)
        return 4;
    return 0;
}

/// @brief Validate the `UTF-8` sequence at `p` (a zero byte ends the pattern).
/// @param p Cursor at a possible multibyte lead byte.
/// @return Sequence length (`1..4`), or `0` on an invalid sequence.
/// @satisfies POSIX-2024-STR-001-23
inline constexpr int utf8ValidLen(const char* p) noexcept
{
    const unsigned char lead = static_cast<unsigned char>(*p);
    const int len            = utf8LeadLen(lead);
    if (len == 0)
        return 0;
    if (len == 1)
        return 1;
    unsigned char lo = 0x80U;
    unsigned char hi = 0xBFU;
    if (lead == 0xE0U)
        lo = 0xA0U;
    else if (lead == 0xEDU)
        hi = 0x9FU;
    else if (lead == 0xF0U)
        lo = 0x90U;
    else if (lead == 0xF4U)
        hi = 0x8FU;
    const unsigned char second = static_cast<unsigned char>(p[1]);
    if ((second < lo) || (second > hi))
        return 0;
    for (int i = 2; i < len; ++i) {
        const unsigned char cont = static_cast<unsigned char>(p[i]);
        if ((cont < 0x80U) || (cont > 0xBFU))
            return 0;
    }
    // else: intentionally unhandled
    return len;
}

/// @brief Compare a slice `[name, name + nameLen)` to a null-terminated literal.
/// @param name Slice pointer.
/// @param nameLen Slice byte length.
/// @param lit Null-terminated literal.
/// @return True when equal.
/// @satisfies POSIX-2024-STR-001-23
constexpr bool sliceEq(const char* name, size_t nameLen, const char* lit) noexcept
{
    size_t i = 0U;
    while ((lit[i] != '\0') && (i < nameLen)) {
        if (name[i] != lit[i])
            return false;
        ++i;
    }
    return (lit[i] == '\0') && (i == nameLen);
}

/// @brief Test whether `ch` is an ASCII decimal digit.
/// @param ch Byte value.
/// @return True for `'0'..'9'`.
/// @satisfies POSIX-2024-STR-001-23
constexpr bool isPosixDigit(unsigned char ch) noexcept
{
    return (ch >= '0') && (ch <= '9');
}

/// @brief Test whether `ch` is an ASCII lowercase letter.
/// @param ch Byte value.
/// @return True for `'a'..'z'`.
/// @satisfies POSIX-2024-STR-001-23
constexpr bool isPosixLower(unsigned char ch) noexcept
{
    return (ch >= 'a') && (ch <= 'z');
}

/// @brief Test whether `ch` is an ASCII uppercase letter.
/// @param ch Byte value.
/// @return True for `'A'..'Z'`.
/// @satisfies POSIX-2024-STR-001-23
constexpr bool isPosixUpper(unsigned char ch) noexcept
{
    return (ch >= 'A') && (ch <= 'Z');
}

/// @brief Test whether `ch` is an ASCII letter.
/// @param ch Byte value.
/// @return True for letters.
/// @satisfies POSIX-2024-STR-001-45
constexpr bool isPosixAlpha(unsigned char ch) noexcept
{
    return isPosixLower(ch) || isPosixUpper(ch);
}

/// @brief Test whether `ch` is ASCII alphanumeric.
/// @param ch Byte value.
/// @return True for letters or digits.
/// @satisfies POSIX-2024-STR-001-45
constexpr bool isPosixAlnum(unsigned char ch) noexcept
{
    return isPosixAlpha(ch) || isPosixDigit(ch);
}

/// @brief Test whether `ch` is an ASCII hexadecimal digit.
/// @param ch Byte value.
/// @return True for hexadecimal digits.
/// @satisfies POSIX-2024-STR-001-45
constexpr bool isPosixXdigit(unsigned char ch) noexcept
{
    return isPosixDigit(ch) || ((ch >= 'a') && (ch <= 'f')) || ((ch >= 'A') && (ch <= 'F'));
}

/// @brief Test whether `ch` is ASCII whitespace.
/// @param ch Byte value.
/// @return True for whitespace.
/// @satisfies POSIX-2024-STR-001-45
constexpr bool isPosixSpace(unsigned char ch) noexcept
{
    return (ch == ' ') || ((ch >= '\t') && (ch <= '\r'));
}

/// @brief Test whether `ch` is ASCII blank (space or tab).
/// @param ch Byte value.
/// @return True for space or tab.
/// @satisfies POSIX-2024-STR-001-45
constexpr bool isPosixBlank(unsigned char ch) noexcept
{
    return (ch == ' ') || (ch == '\t');
}

/// @brief Test whether `ch` is printable ASCII.
/// @param ch Byte value.
/// @return True for `0x20..0x7E`.
/// @satisfies POSIX-2024-STR-001-45
constexpr bool isPosixPrint(unsigned char ch) noexcept
{
    return (ch >= 0x20U) && (ch <= 0x7EU);
}

/// @brief Test whether `ch` is visible ASCII.
/// @param ch Byte value.
/// @return True for `0x21..0x7E`.
/// @satisfies POSIX-2024-STR-001-45
constexpr bool isPosixGraph(unsigned char ch) noexcept
{
    return (ch >= 0x21U) && (ch <= 0x7EU);
}

/// @brief Test whether `ch` is an ASCII control byte.
/// @param ch Byte value.
/// @return True for `< 0x20` or `0x7F`.
/// @satisfies POSIX-2024-STR-001-45
constexpr bool isPosixCntrl(unsigned char ch) noexcept
{
    return (ch < 0x20U) || (ch == 0x7FU);
}

/// @brief Test whether `ch` is ASCII punctuation.
/// @param ch Byte value.
/// @return True for visible non-alphanumeric bytes.
/// @satisfies POSIX-2024-STR-001-45
constexpr bool isPosixPunct(unsigned char ch) noexcept
{
    return isPosixGraph(ch) && !isPosixAlnum(ch);
}

/// @brief Evaluate a named `POSIX` character class (`alpha`, `digit`, and others).
/// @param name Class name slice without `[:` and `:]`.
/// @param nameLen Byte length of `name`.
/// @param c Candidate character.
/// @return True when `c` belongs to the named class.
/// @satisfies POSIX-2024-STR-001-45
inline bool matchPosixClass(const char* name, size_t nameLen, unsigned char c) noexcept
{
    /// @brief Mapping from POSIX class name to character predicate.
    struct ClassEntry {
        /// @brief POSIX class name.
        const char* label;
        /// @brief Predicate testing byte membership.
        bool (*pred)(unsigned char) noexcept;
    };
    static constexpr ClassEntry kClasses[] = {
        { "digit", &isPosixDigit },
        { "lower", &isPosixLower },
        { "upper", &isPosixUpper },
        { "alpha", &isPosixAlpha },
        { "alnum", &isPosixAlnum },
        { "xdigit", &isPosixXdigit },
        { "space", &isPosixSpace },
        { "blank", &isPosixBlank },
        { "print", &isPosixPrint },
        { "graph", &isPosixGraph },
        { "cntrl", &isPosixCntrl },
        { "punct", &isPosixPunct },
    };
    for (size_t i = 0U; i < sizeof(kClasses) / sizeof(kClasses[0]); ++i) {
        if (sliceEq(name, nameLen, kClasses[i].label))
            return kClasses[i].pred(c);
    }
    return false;
}

/// @brief Code-to-message entry for `strError` and `strSignal`.
/// @satisfies POSIX-2024-STR-001-46
struct CodeMessage {
    /// @brief Numeric POSIX error or signal code.
    int code { 0 };
    /// @brief Static diagnostic message.
    const char* text { nullptr };
};

/// @brief Normal state for `strVersCmp`.
inline constexpr int kVersSN = 0x0;
/// @brief Integer digit run state for `strVersCmp`.
inline constexpr int kVersSI = 0x3;
/// @brief Fractional digit run state for `strVersCmp`.
inline constexpr int kVersSF = 0x6;
/// @brief Leading-zero fractional state for `strVersCmp`.
inline constexpr int kVersSZ = 0x9;
/// @brief Direct character comparison action for `strVersCmp`.
inline constexpr int kVersCmp = 2;
/// @brief Digit-length comparison action for `strVersCmp`.
inline constexpr int kVersLen = 3;

/// @brief State transition table for `strVersCmp`.
inline constexpr uint8_t kVersNextState[]
    = { kVersSN, kVersSI, kVersSZ, kVersSN, kVersSI, kVersSI, kVersSN, kVersSF, kVersSF, kVersSN, kVersSF, kVersSZ };

/// @brief Result-action table for `strVersCmp`.
inline constexpr int8_t kVersResultType[]
    = { kVersCmp, kVersCmp, kVersCmp, kVersCmp, kVersLen, kVersCmp, kVersCmp, kVersCmp, kVersCmp, kVersCmp, -1, -1, 1,
          kVersLen, kVersLen, 1, kVersLen, kVersLen, kVersCmp, kVersCmp, kVersCmp, kVersCmp, kVersCmp, kVersCmp,
          kVersCmp, kVersCmp, kVersCmp, kVersCmp, 1, 1, -1, kVersCmp, kVersCmp, -1, kVersCmp, kVersCmp };

/// @brief Find a message by numeric code in a static lookup table.
/// @param table Lookup table base pointer.
/// @param count Number of entries in `table`.
/// @param code Target numeric code.
/// @param fallback Default string when `code` is absent.
/// @return Matching message or `fallback`.
/// @satisfies POSIX-2024-STR-001-46
constexpr const char* lookupCodeMessage(const CodeMessage* table, size_t count, int code, const char* fallback) noexcept
{
    for (size_t i = 0U; i < count; ++i) {
        if (table[i].code == code)
            return table[i].text;
    }
    return fallback;
}

/// @brief Static table mapping POSIX `errno` values to diagnostic strings.
inline constexpr CodeMessage kErrnoTable[] = {
    { 0, "Success" },
    { 1, "Operation not permitted" },
    { 2, "No such file or directory" },
    { 3, "No such process" },
    { 4, "Interrupted system call" },
    { 5, "Input/output error" },
    { 6, "No such device or address" },
    { 7, "Argument list too long" },
    { 8, "Exec format error" },
    { 9, "Bad file descriptor" },
    { 10, "No child processes" },
    { 11, "Resource temporarily unavailable" },
    { 12, "Cannot allocate memory" },
    { 13, "Permission denied" },
    { 14, "Bad address" },
    { 16, "Device or resource busy" },
    { 17, "File exists" },
    { 18, "Invalid cross-device link" },
    { 19, "No such device" },
    { 20, "Not a directory" },
    { 21, "Is a directory" },
    { 22, "Invalid argument" },
    { 23, "Too many open files in system" },
    { 24, "Too many open files" },
    { 25, "Inappropriate ioctl for device" },
    { 27, "File too large" },
    { 28, "No space left on device" },
    { 29, "Illegal seek" },
    { 30, "Read-only file system" },
    { 31, "Too many links" },
    { 32, "Broken pipe" },
    { 33, "Numerical argument out of domain" },
    { 34, "Numerical result out of range" },
    { 36, "File name too long" },
    { 38, "Function not implemented" },
    { 39, "Directory not empty" },
    { 40, "Too many levels of symbolic links" },
    { 42, "No message of desired type" },
    { 43, "Identifier removed" },
    { 75, "Value too large for defined data type" },
    { 84, "Invalid or incomplete multibyte or wide character" },
    { 88, "Socket operation on non-socket" },
    { 95, "Operation not supported" },
    { 97, "Address family not supported by protocol" },
    { 98, "Address already in use" },
    { 99, "Cannot assign requested address" },
    { 101, "Network is unreachable" },
    { 104, "Connection reset by peer" },
    { 106, "Transport endpoint is already connected" },
    { 107, "Transport endpoint is not connected" },
    { 110, "Connection timed out" },
    { 111, "Connection refused" },
    { 115, "Operation now in progress" },
};

} // namespace detail

/// @brief Compare version strings treating embedded digit runs numerically.
/// @param lhs Left version string.
/// @param rhs Right version string.
/// @return Negative, zero, or positive version ordering.
/// @satisfies POSIX-2024-STR-001-46
inline int strVersCmp(const char* lhs, const char* rhs) noexcept
{
    const auto* p1 = static_cast<const uint8_t*>(static_cast<const void*>(lhs));
    const auto* p2 = static_cast<const uint8_t*>(static_cast<const void*>(rhs));
    if (p1 == p2)
        return 0;

    uint8_t c1 = *p1++;
    uint8_t c2 = *p2++;
    int state  = detail::kVersSN + ((c1 == '0') + ((isDigit(c1) != 0) ? 1 : 0));

    int diff = static_cast<int>(c1) - static_cast<int>(c2);
    while (diff == 0) {
        if (c1 == '\0')
            return diff;
        state = detail::kVersNextState[state];
        c1    = *p1++;
        c2    = *p2++;
        state += (c1 == '0') + ((isDigit(c1) != 0) ? 1 : 0);
        diff = static_cast<int>(c1) - static_cast<int>(c2);
    }

    state = detail::kVersResultType[state * 3 + ((c2 == '0') + ((isDigit(c2) != 0) ? 1 : 0))];
    if (state == detail::kVersCmp)
        return diff;
    if (state == detail::kVersLen) {
        while ((isDigit(*p1++) != 0)) {
            if (!(isDigit(*p2++) != 0))
                return 1;
        }
        return (isDigit(*p2) != 0) ? -1 : diff;
    }
    return state;
}

/// @brief Map a positive `errno` value to a human-readable POSIX diagnostic string.
/// @param errnum Error number.
/// @return Null-terminated static error message.
/// @satisfies POSIX-2024-STR-001-46
inline const char* strError(int errnum) noexcept
{
    return detail::lookupCodeMessage(
        detail::kErrnoTable, sizeof(detail::kErrnoTable) / sizeof(detail::kErrnoTable[0]), errnum, "Unknown error");
}

/// @brief Map a POSIX signal number to a human-readable signal description.
/// @param sig Signal number.
/// @return Null-terminated static signal name.
/// @satisfies POSIX-2024-STR-001-46
inline const char* strSignal(int sig) noexcept
{
    static constexpr detail::CodeMessage kSignalTable[] = {
        { 1, "Hangup" },
        { 2, "Interrupt" },
        { 3, "Quit" },
        { 4, "Illegal instruction" },
        { 5, "Trace/breakpoint trap" },
        { 6, "Aborted" },
        { 7, "Bus error" },
        { 8, "Floating point exception" },
        { 9, "Killed" },
        { 10, "User defined signal 1" },
        { 11, "Segmentation fault" },
        { 12, "User defined signal 2" },
        { 13, "Broken pipe" },
        { 14, "Alarm clock" },
        { 15, "Terminated" },
        { 17, "Child exited" },
        { 18, "Continued" },
        { 19, "Stopped (signal)" },
        { 20, "Stopped" },
        { 21, "Stopped (tty input)" },
        { 22, "Stopped (tty output)" },
        { 23, "Urgent I/O condition" },
        { 24, "CPU time limit exceeded" },
        { 25, "File size limit exceeded" },
        { 26, "Virtual timer expired" },
        { 27, "Profiling timer expired" },
        { 28, "Window changed" },
        { 29, "I/O possible" },
        { 30, "Power failure" },
        { 31, "Bad system call" },
    };
    return detail::lookupCodeMessage(
        kSignalTable, sizeof(kSignalTable) / sizeof(kSignalTable[0]), sig, "Unknown signal");
}

/// @brief Zero `count` bytes at `dst` with volatile stores so compilers keep them.
/// @param dst Destination memory buffer.
/// @param count Number of bytes to overwrite with zero.
/// @satisfies POSIX-2024-STR-001-46
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates dst through volatile pointer
inline void explicitBzero(void* dst, size_t count) noexcept
{
    if ((dst == nullptr) || (count == 0U))
        return;
    auto* bytes = static_cast<volatile uint8_t*>(dst);
    for (size_t i = 0U; i < count; ++i)
        bytes[i] = 0U;
}

} // namespace victorios::libc
