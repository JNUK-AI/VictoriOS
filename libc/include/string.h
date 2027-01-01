#ifndef _VICTORIOS_STRING_H
#define _VICTORIOS_STRING_H

#include <stddef.h>
#include <strings.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef NULL
#ifdef __cplusplus
/// @brief Null pointer constant.
#define NULL 0L
#else
/// @brief Null pointer constant.
#define NULL ((void*)0)
#endif
#endif

/// @brief Copy `count` non-overlapping bytes from `src` to `dst`.
/// @param dst Destination memory buffer.
/// @param src Source memory buffer.
/// @param count Number of bytes to copy.
/// @return Original `dst` pointer.
void* memcpy(void* dst, const void* src, size_t count);

/// @brief Copy `count` non-overlapping bytes from `src` to `dst` and return end pointer.
/// @param dst Destination memory buffer.
/// @param src Source memory buffer.
/// @param count Number of bytes to copy.
/// @return Pointer immediately past last copied byte in `dst`.
void* mempcpy(void* dst, const void* src, size_t count);

/// @brief Copy `count` potentially overlapping bytes from `src` to `dst`.
/// @param dst Destination memory buffer.
/// @param src Source memory buffer.
/// @param count Number of bytes to copy.
/// @return Original `dst` pointer.
void* memmove(void* dst, const void* src, size_t count);

/// @brief Fill `count` bytes of `dst` with low byte `value`.
/// @param dst Destination memory buffer.
/// @param value Fill byte value.
/// @param count Number of bytes to fill.
/// @return Original `dst` pointer.
void* memset(void* dst, int value, size_t count);

/// @brief Compare `count` bytes of `lhs` and `rhs`.
/// @param lhs Left memory buffer.
/// @param rhs Right memory buffer.
/// @param count Number of bytes to compare.
/// @return Negative, zero, or positive signed difference.
int memcmp(const void* lhs, const void* rhs, size_t count);

/// @brief Locate byte `ch` in the first `count` bytes of `ptr`.
/// @param ptr Memory buffer.
/// @param ch Target byte value.
/// @param count Number of bytes to scan.
/// @return Pointer to matching byte, or `NULL`.
void* memchr(const void* ptr, int ch, size_t count);

/// @brief Locate the last occurrence of byte `ch` in `count` bytes of `ptr`.
/// @param ptr Memory buffer.
/// @param ch Target byte value.
/// @param count Number of bytes to scan.
/// @return Pointer to matching byte, or `NULL`.
void* memrchr(const void* ptr, int ch, size_t count);

/// @brief Compute length of null-terminated string `str`.
/// @param str Input string.
/// @return Byte count excluding null terminator.
size_t strlen(const char* str);

/// @brief Compute bounded length of `str` up to `maxlen`.
/// @param str Input string.
/// @param maxlen Maximum bytes to scan.
/// @return Length before null terminator or `maxlen`.
size_t strnlen(const char* str, size_t maxlen);

/// @brief Copy null-terminated `src` into `dst`.
/// @param dst Destination buffer.
/// @param src Source string.
/// @return Original `dst` pointer.
char* strcpy(char* dst, const char* src); // sec-allow: POSIX.1-2024 standard libc declaration/definition

/// @brief Copy up to `count` bytes from `src` into `dst`.
/// @param dst Destination buffer.
/// @param src Source string.
/// @param count Destination capacity.
/// @return Original `dst` pointer.
char* strncpy(char* dst, const char* src, size_t count);

/// @brief Copy `src` into `dst` and return pointer to null terminator.
/// @param dst Destination buffer.
/// @param src Source string.
/// @return Pointer to terminating null byte.
char* stpcpy(char* dst, const char* src);

/// @brief Copy up to `count` bytes from `src` into `dst` and return end pointer.
/// @param dst Destination buffer.
/// @param src Source string.
/// @param count Destination capacity.
/// @return Pointer to null terminator or `dst + count`.
char* stpncpy(char* dst, const char* src, size_t count);

/// @brief Append `src` to `dst`.
/// @param dst Destination string buffer.
/// @param src Source string.
/// @return Original `dst` pointer.
char* strcat(char* dst, const char* src); // sec-allow: POSIX.1-2024 standard libc declaration/definition

/// @brief Append up to `count` bytes of `src` to `dst`.
/// @param dst Destination string buffer.
/// @param src Source string.
/// @param count Maximum bytes to append.
/// @return Original `dst` pointer.
char* strncat(char* dst, const char* src, size_t count);

/// @brief Compare two null-terminated strings.
/// @param lhs Left string.
/// @param rhs Right string.
/// @return Negative, zero, or positive difference.
int strcmp(const char* lhs, const char* rhs);

/// @brief Compare up to `count` bytes of two strings.
/// @param lhs Left string.
/// @param rhs Right string.
/// @param count Maximum bytes to compare.
/// @return Negative, zero, or positive difference.
int strncmp(const char* lhs, const char* rhs, size_t count);

/// @brief Locate first occurrence of character `ch` in `str`.
/// @param str Input string.
/// @param ch Target character.
/// @return Pointer to match or `NULL`.
char* strchr(const char* str, int ch);

/// @brief Locate last occurrence of character `ch` in `str`.
/// @param str Input string.
/// @param ch Target character.
/// @return Pointer to match or `NULL`.
char* strrchr(const char* str, int ch);

/// @brief Locate `ch` in `str` or return pointer to null terminator.
/// @param str Input string.
/// @param ch Target character.
/// @return Pointer to match or terminating null byte.
char* strchrnul(const char* str, int ch);

/// @brief Locate first occurrence of `needle` in `haystack`.
/// @param haystack String to search.
/// @param needle Substring to locate.
/// @return Pointer to match start, or `NULL`.
char* strstr(const char* haystack, const char* needle);

/// @brief Locate first case-insensitive occurrence of `needle` in `haystack`.
/// @param haystack String to search.
/// @param needle Substring to locate.
/// @return Pointer to match start, or `NULL`.
char* strcasestr(const char* haystack, const char* needle);

/// @brief Locate first byte in `str` present in `accept`.
/// @param str Input string.
/// @param accept Accepted byte set.
/// @return Pointer to matched byte, or `NULL`.
char* strpbrk(const char* str, const char* accept);

/// @brief Compute prefix length consisting only of bytes in `accept`.
/// @param str Input string.
/// @param accept Accepted byte set.
/// @return Prefix byte length.
size_t strspn(const char* str, const char* accept);

/// @brief Compute prefix length containing zero bytes from `reject`.
/// @param str Input string.
/// @param reject Rejected byte set.
/// @return Prefix byte length.
size_t strcspn(const char* str, const char* reject);

/// @brief Split string into tokens reentrantly.
/// @param str Input string or `NULL` to resume.
/// @param delim Delimiter byte set.
/// @param saveptr Caller cursor pointer.
/// @return Next token pointer, or `NULL`.
char* strtok_r(char* str, const char* delim, char** saveptr);

/// @brief Split string into tokens using static internal state.
/// @param str Input string or `NULL` to resume.
/// @param delim Delimiter byte set.
/// @return Next token pointer, or `NULL`.
char* strtok(char* str, const char* delim);

/// @brief Extract delimiter-separated field from `*stringp`.
/// @param stringp Pointer to cursor string.
/// @param delim Delimiter byte set.
/// @return Extracted field start, or `NULL`.
char* strsep(char** stringp, const char* delim);

/// @brief Compare version strings treating embedded numbers numerically.
/// @param lhs Left version string.
/// @param rhs Right version string.
/// @return Negative, zero, or positive version ordering.
int strverscmp(const char* lhs, const char* rhs);

/// @brief Duplicate `str` into newly allocated heap storage.
/// @param str Input null-terminated string.
/// @return Heap-allocated copy, or `NULL` on allocation failure.
char* strdup(const char* str);

/// @brief Duplicate at most `maxlen` bytes of `str` into heap storage.
/// @param str Input string.
/// @param maxlen Maximum source bytes to copy.
/// @return Null-terminated heap copy, or `NULL` on failure.
char* strndup(const char* str, size_t maxlen);

/// @brief Return human-readable diagnostic string for `errnum`.
/// @param errnum Positive `errno` value.
/// @return Static null-terminated error description.
char* strerror(int errnum);
/// @brief Compare two strings using the current locale collation order.
/// @param a First string.
/// @param b Second string.
/// @return Sign of the collation difference.
int strcoll(const char* a, const char* b);

/// @brief Return human-readable description for signal `sig`.
/// @param sig Signal number.
/// @return Static null-terminated signal name.
char* strsignal(int sig);

/// @brief Transform a string for locale-aware comparison.
/// @param dest Destination buffer.
/// @param src Source string.
/// @param n Maximum bytes to write to `dest`.
/// @return Length of the full transformed string.
size_t strxfrm(char* dest, const char* src, size_t n);
/// @brief Copy bytes until a delimiter or byte count is reached.
/// @param dest Destination buffer.
/// @param src Source buffer.
/// @param c Delimiter byte.
/// @param n Maximum bytes to copy.
/// @return Pointer past the copied delimiter, or `NULL`.
void* memccpy(void* dest, const void* src, int c, size_t n);
/// @brief Find a byte substring in a buffer.
/// @param haystack Buffer to search.
/// @param haystacklen Buffer length in bytes.
/// @param needle Substring to find.
/// @param needlelen Substring length in bytes.
/// @return Pointer to the first match, or `NULL`.
void* memmem(const void* haystack, size_t haystacklen, const void* needle, size_t needlelen);
/// @brief Copy a string with truncation to a fixed-size buffer.
/// @param dst Destination buffer.
/// @param src Source string.
/// @param size Destination buffer size.
/// @return Length of `src`.
size_t strlcpy(char* dst, const char* src, size_t size);
/// @brief Concatenate a string with truncation to a fixed-size buffer.
/// @param dst Destination buffer.
/// @param src Source string.
/// @param size Destination buffer size.
/// @return Total length of `dst` plus `src`.
size_t strlcat(char* dst, const char* src, size_t size);
/// @brief Zero `count` bytes without compiler dead-store elimination.
/// @param dst Destination buffer.
/// @param count Byte count to zero.
void explicit_bzero(void* dst, size_t count);
#ifdef __cplusplus
}
#endif

#endif
