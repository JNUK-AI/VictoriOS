#ifndef _VICTORIOS_STDIO_H
#define _VICTORIOS_STDIO_H

#include <stdarg.h>
#include <stddef.h>
#include <sys/types.h>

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

/// @brief End-of-file sentinel return value.
#define EOF (-1)

/// @brief Default stream buffer size in bytes.
#define BUFSIZ 4096

/// @brief Full buffering mode for `setvbuf`.
#define _IOFBF 0
/// @brief Line buffering mode for `setvbuf`.
#define _IOLBF 1
/// @brief Unbuffered mode for `setvbuf`.
#define _IONBF 2

#ifndef SEEK_SET
/// @brief Seek relative to start of file.
#define SEEK_SET 0
/// @brief Seek relative to current file offset.
#define SEEK_CUR 1
/// @brief Seek relative to end of file.
#define SEEK_END 2
#endif

/// @brief Opaque buffered stream type.
typedef struct __victorios_file FILE;
/// @brief Opaque file position type.
typedef long fpos_t;

/// @brief Return the internal stream control block of `stream` (libc-internal).
void* __victorios_file_stream(FILE* stream);

/// @brief Standard input stream.
extern FILE* stdin;
/// @brief Standard output stream.
extern FILE* stdout;
/// @brief Standard error stream.
extern FILE* stderr;

/// @brief Open file `pathname` with `mode` and return a buffered stream.
/// @param pathname Target file path.
/// @param mode Access mode string (`"r"`, `"w"`, `"a"`, `"r+"`, `"w+"`, `"a+"`).
/// @return Opened `FILE` pointer, or `NULL`.
FILE* fopen(const char* pathname, const char* mode);

/// @brief Associate a buffered `FILE` stream with an existing descriptor `fd`.
/// @param fd Open file descriptor.
/// @param mode Access mode string.
/// @return Opened `FILE` pointer, or `NULL`.
FILE* fdopen(int fd, const char* mode);

/// @brief Reopen `stream` with a new file `pathname` and `mode`.
/// @param pathname Target path, or `NULL`.
/// @param mode Access mode string.
/// @param stream Existing stream to reuse.
/// @return `stream` on success, or `NULL`.
FILE* freopen(const char* pathname, const char* mode, FILE* stream);

/// @brief Flush and close `stream`.
/// @param stream Target stream.
/// @return Zero on success, or `EOF`.
int fclose(FILE* stream);

/// @brief Flush buffered output on `stream`, or all open streams when `stream` is `NULL`.
/// @param stream Target stream or `NULL`.
/// @return Zero on success, or `EOF`.
int fflush(FILE* stream);

/// @brief Read `nmemb` items of `size` bytes from `stream` into `ptr`.
/// @param ptr Destination buffer.
/// @param size Item byte size.
/// @param nmemb Item count.
/// @param stream Source stream.
/// @return Item count actually read.
size_t fread(void* ptr, size_t size, size_t nmemb, FILE* stream);

/// @brief Write `nmemb` items of `size` bytes from `ptr` to `stream`.
/// @param ptr Source buffer.
/// @param size Item byte size.
/// @param nmemb Item count.
/// @param stream Destination stream.
/// @return Item count actually written.
size_t fwrite(const void* ptr, size_t size, size_t nmemb, FILE* stream);

/// @brief Reposition `stream` offset.
/// @param stream Target stream.
/// @param offset Signed byte offset.
/// @param whence Seek origin (`SEEK_SET`, `SEEK_CUR`, or `SEEK_END`).
/// @return Zero on success, or `-1`.
int fseek(FILE* stream, long offset, int whence);

/// @brief Reposition `stream` offset using `off_t`.
/// @param stream Target stream.
/// @param offset Signed byte offset.
/// @param whence Seek origin (`SEEK_SET`, `SEEK_CUR`, or `SEEK_END`).
/// @return Zero on success, or `-1`.
int fseeko(FILE* stream, off_t offset, int whence);

/// @brief Query current file position of `stream`.
/// @param stream Target stream.
/// @return Current byte offset, or `-1`.
long ftell(FILE* stream);

/// @brief Query current file position of `stream` as `off_t`.
/// @param stream Target stream.
/// @return Current byte offset, or `-1`.
off_t ftello(FILE* stream);

/// @brief Reset `stream` position to the start and clear errors.
/// @param stream Target stream.
void rewind(FILE* stream);

/// @brief Read next byte from `stream`.
/// @param stream Source stream.
/// @return Unsigned byte `0..255`, or `EOF`.
int fgetc(FILE* stream);

/// @brief Read next byte from `stream`.
/// @param stream Source stream.
/// @return Unsigned byte `0..255`, or `EOF`.
int getc(FILE* stream);

/// @brief Read next byte from `stream` without external locking.
/// @param stream Source stream.
/// @return Unsigned byte `0..255`, or `EOF`.
int getc_unlocked(FILE* stream);

/// @brief Read next byte from `stdin`.
/// @return Unsigned byte `0..255`, or `EOF`.
int getchar(void);

/// @brief Read next byte from `stdin` without external locking.
/// @return Unsigned byte `0..255`, or `EOF`.
int getchar_unlocked(void);

/// @brief Write byte `ch` to `stream`.
/// @param ch Byte value.
/// @param stream Destination stream.
/// @return Written byte `0..255`, or `EOF`.
int fputc(int ch, FILE* stream);

/// @brief Write byte `ch` to `stream`.
/// @param ch Byte value.
/// @param stream Destination stream.
/// @return Written byte `0..255`, or `EOF`.
int putc(int ch, FILE* stream);

/// @brief Write byte `ch` to `stream` without external locking.
/// @param ch Byte value.
/// @param stream Destination stream.
/// @return Written byte `0..255`, or `EOF`.
int putc_unlocked(int ch, FILE* stream);

/// @brief Write byte `ch` to `stdout`.
/// @param ch Byte value.
/// @return Written byte `0..255`, or `EOF`.
int putchar(int ch);

/// @brief Write byte `ch` to `stdout` without external locking.
/// @param ch Byte value.
/// @return Written byte `0..255`, or `EOF`.
int putchar_unlocked(int ch);

/// @brief Write null-terminated string `str` followed by newline to `stdout`.
/// @param str Null-terminated string.
/// @return Non-negative on success, or `EOF`.
int puts(const char* str);

/// @brief Write null-terminated string `str` to `stream`.
/// @param str Null-terminated string.
/// @param stream Destination stream.
/// @return Non-negative on success, or `EOF`.
int fputs(const char* str, FILE* stream);

/// @brief Read at most `size - 1` characters up to newline into `str`.
/// @param str Destination buffer.
/// @param size Capacity of `str`.
/// @param stream Source stream.
/// @return `str` on success, or `NULL`.
char* fgets(char* str, int size, FILE* stream);

/// @brief Push byte `ch` back onto `stream`.
/// @param ch Byte value.
/// @param stream Target stream.
/// @return Pushed byte, or `EOF`.
int ungetc(int ch, FILE* stream);

/// @brief Read a delimiter-terminated line into a heap buffer.
/// @param lineptr Pointer to buffer pointer.
/// @param n Pointer to buffer capacity.
/// @param delim Delimiter byte.
/// @param stream Source stream.
/// @return Bytes read, or `-1`.
ssize_t getdelim(char** lineptr, size_t* n, int delim, FILE* stream);

/// @brief Read a newline-terminated line into a heap buffer.
/// @param lineptr Pointer to buffer pointer.
/// @param n Pointer to buffer capacity.
/// @param stream Source stream.
/// @return Bytes read, or `-1`.
ssize_t getline(char** lineptr, size_t* n, FILE* stream);

/// @brief Clear end-of-file and error flags on `stream`.
/// @param stream Target stream.
void clearerr(FILE* stream);

/// @brief Test end-of-file indicator on `stream`.
/// @param stream Target stream.
/// @return Non-zero when end of file is set.
int feof(FILE* stream);

/// @brief Test error indicator on `stream`.
/// @param stream Target stream.
/// @return Non-zero when error flag is set.
int ferror(FILE* stream);

/// @brief Return underlying file descriptor of `stream`.
/// @param stream Target stream.
/// @return File descriptor, or `-1`.
int fileno(FILE* stream);

/// @brief Configure caller buffer on `stream`.
/// @param stream Target stream.
/// @param buf Caller buffer of `BUFSIZ` bytes, or `NULL`.
void setbuf(FILE* stream, char* buf);

/// @brief Configure buffering mode and optional caller buffer on `stream`.
/// @param stream Target stream.
/// @param buf Caller buffer, or `NULL`.
/// @param mode Buffering mode (`_IOFBF`, `_IOLBF`, or `_IONBF`).
/// @param size Buffer byte capacity.
/// @return Zero on success, or non-zero on failure.
int setvbuf(FILE* stream, char* buf, int mode, size_t size);

/// @brief Print diagnostic message for current `errno` to `stderr`.
/// @param s Optional prefix string.
void perror(const char* s);

/// @brief Format and write output to `stream` using `va_list`.
/// @param stream Destination stream.
/// @param format Format string.
/// @param ap Variadic argument list.
/// @return Bytes written, or negative on error.
int vfprintf(FILE* stream, const char* format, va_list ap);

/// @brief Format and write output to `stdout` using `va_list`.
/// @param format Format string.
/// @param ap Variadic argument list.
/// @return Bytes written, or negative on error.
int vprintf(const char* format, va_list ap);

/// @brief Format into sized buffer `str` using `va_list`.
/// @param str Destination buffer.
/// @param size Buffer capacity.
/// @param format Format string.
/// @param ap Variadic argument list.
/// @return Total formatted length excluding null terminator.
int vsnprintf(char* str, size_t size, const char* format, va_list ap);

/// @brief Format into buffer `str` using `va_list`.
/// @param str Destination buffer.
/// @param format Format string.
/// @param ap Variadic argument list.
/// @return Total formatted length excluding null terminator.
int vsprintf(char* str, const char* format, va_list ap);

/// @brief Format into newly allocated heap buffer using `va_list`.
/// @param strp Output pointer receiving allocated string.
/// @param format Format string.
/// @param ap Variadic argument list.
/// @return Formatted byte length, or `-1` on allocation failure.
int vasprintf(char** strp, const char* format, va_list ap);

/// @brief Format and write output to `stream`.
/// @param stream Destination stream.
/// @param format Format string.
/// @return Bytes written, or negative on error.
int fprintf(FILE* stream, const char* format, ...);

/// @brief Format and write output to `stdout`.
/// @param format Format string.
/// @return Bytes written, or negative on error.
int printf(const char* format, ...);

/// @brief Format into sized buffer `str`.
/// @param str Destination buffer.
/// @param size Buffer capacity.
/// @param format Format string.
/// @return Total formatted length excluding null terminator.
int snprintf(char* str, size_t size, const char* format, ...);

/// @brief Format into buffer `str`.
/// @param str Destination buffer.
/// @param format Format string.
/// @return Total formatted length excluding null terminator.
int sprintf(char* str, const char* format, ...); // sec-allow: POSIX.1-2024 standard libc declaration/definition

/// @brief Format and write directly to file descriptor `fd`.
/// @param fd Destination file descriptor.
/// @param format Format string.
/// @return Bytes written, or `-1` on error.
int dprintf(int fd, const char* format, ...);

/// @brief Format into newly allocated heap buffer.
/// @param strp Output pointer receiving allocated string.
/// @param format Format string.
/// @return Formatted byte length, or `-1` on allocation failure.
int asprintf(char** strp, const char* format, ...);

/// @brief Parse formatted input from string `str` using `va_list`.
/// @param str Input string.
/// @param format Format string.
/// @param ap Variadic destination pointers.
/// @return Assigned item count, or `EOF`.
int vsscanf(const char* str, const char* format, va_list ap);

/// @brief Parse formatted input from `stream` using `va_list`.
/// @param stream Source stream.
/// @param format Format string.
/// @param ap Variadic destination pointers.
/// @return Assigned item count, or `EOF`.
int vfscanf(FILE* stream, const char* format, va_list ap);

/// @brief Parse formatted input from string `str`.
/// @param str Input string.
/// @param format Format string.
/// @return Assigned item count, or `EOF`.
int sscanf(const char* str, const char* format, ...);

/// @brief Parse formatted input from `stream`.
/// @param stream Source stream.
/// @param format Format string.
/// @return Assigned item count, or `EOF`.
int fscanf(FILE* stream, const char* format, ...);

/// @brief Parse formatted input from `stdin`.
/// @param format Format string.
/// @return Assigned item count, or `EOF`.
int scanf(const char* format, ...);

/// @brief Open a pipe stream running shell `command` in `"r"` or `"w"` mode.
/// @param command Shell command string.
/// @param type Pipe direction (`"r"` or `"w"`).
/// @return Opened `FILE` stream, or `NULL`.
FILE* popen(const char* command, const char* type);

/// @brief Close a pipe stream opened by `popen` and return child wait status.
/// @param stream Pipe stream pointer.
/// @return Child exit status, or `-1`.
int pclose(FILE* stream);

/// @brief Remove file or empty directory at `pathname`.
/// @param pathname Target path.
/// @return Zero on success, or `-1`.
int remove(const char* pathname);

/// @brief Rename or move `oldpath` to `newpath`.
/// @param oldpath Existing path.
/// @param newpath Destination path.
/// @return Zero on success, or `-1`.
int rename(const char* oldpath, const char* newpath);

/// @brief Rename or move path relative to directory descriptors.
/// @param olddirfd Source directory descriptor or `AT_FDCWD`.
/// @param oldpath Source path.
/// @param newdirfd Destination directory descriptor or `AT_FDCWD`.
/// @param newpath Destination path.
/// @return Zero on success, or `-1`.
int renameat(int olddirfd, const char* oldpath, int newdirfd, const char* newpath);

/// @brief Standard I/O limit and buffering constants.
#define FILENAME_MAX 4096
#define L_tmpnam 20
#define TMP_MAX 10000
#define FOPEN_MAX 16

/// @brief Generate a path for the controlling terminal.
/// @param s Buffer of at least `L_ctermid` bytes, or `NULL`.
/// @return `s`, or a static string when `s` is `NULL`.
char* ctermid(char* s);
/// @brief Get the current file position.
/// @param stream Input stream.
/// @param pos Output position object.
/// @return Zero on success, or `-1` with `errno` set.
int fgetpos(FILE* stream, fpos_t* pos);
/// @brief Set the file position.
/// @param stream Stream.
/// @param pos Position object from `fgetpos`.
/// @return Zero on success, or `-1` with `errno` set.
int fsetpos(FILE* stream, const fpos_t* pos);
/// @brief Lock a stream for exclusive use by the calling thread.
/// @param stream Stream to lock.
void flockfile(FILE* stream);
/// @brief Unlock a stream.
/// @param stream Stream to unlock.
void funlockfile(FILE* stream);
/// @brief Try to lock a stream without blocking.
/// @param stream Stream to lock.
/// @return Zero when the lock was acquired, non-zero otherwise.
int ftrylockfile(FILE* stream);
/// @brief Open a stream backed by a memory buffer.
/// @param buf Buffer, or `NULL` for an internally allocated one.
/// @param size Buffer size in bytes.
/// @param mode Open mode (`r`, `w`, `a`, plus `+` and `b`).
/// @return New stream, or `NULL` with `errno` set.
FILE* fmemopen(void* buf, size_t size, const char* mode);
/// @brief Read a line from a stream (legacy).
/// @param s Destination buffer.
/// @return `s` on success, or `NULL` at end of stream.

/// @brief Open a stream backed by a dynamically sized memory buffer.
/// @param bufp Output pointer receiving the buffer address.
/// @param sizep Output pointer receiving the buffer size.
/// @param mode Open mode (`w` or `a`).
/// @return New stream, or `NULL` with `errno` set.
FILE* open_memstream(char** bufp, size_t* sizep);
/// @brief Generate a unique temporary file name.
/// @param dir Directory prefix, or `NULL` for `P_tmpdir`.
/// @return Static or allocated name string.
char* tempnam(const char* dir, const char* prefix);
/// @brief Create a temporary file that is unlinked on close.
/// @return New stream, or `NULL` with `errno` set.
FILE* tmpfile(void);
/// @brief Generate a unique temporary file name (legacy).
/// @param s Buffer of at least `L_tmpnam` bytes, or `NULL`.
/// @return `s`, or a static string.
char* tmpnam(char* s);
/// @brief Formatted output to a file descriptor.
/// @param fd Output file descriptor.
/// @param format Format string.
/// @param ... Format arguments.
/// @return Characters written, or negative on error.
int dprintf(int fd, const char* format, ...);
/// @brief Formatted output to a file descriptor with a `va_list`.
/// @param fd Output file descriptor.
/// @param format Format string.
/// @param arg Argument list.
/// @return Characters written, or negative on error.
int vdprintf(int fd, const char* format, va_list arg);
/// @brief Formatted input from standard input with a `va_list`.
/// @param format Format string.
/// @param arg Output pointer list.
/// @return Items matched, or `EOF`.
int vscanf(const char* format, va_list arg);
#ifdef __cplusplus
}
#endif

#endif
