#ifndef _VICTORIOS_UNISTD_H
#define _VICTORIOS_UNISTD_H

#include <features.h>
#include <getopt.h>
#include <stddef.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Standard input file descriptor number.
#define STDIN_FILENO 0
/// @brief Standard output file descriptor number.
#define STDOUT_FILENO 1
/// @brief Standard error file descriptor number.
#define STDERR_FILENO 2

/// @brief Seek relative to start of file.
#define SEEK_SET 0
/// @brief Seek relative to current file offset.
#define SEEK_CUR 1
/// @brief Seek relative to end of file.
#define SEEK_END 2

/// @brief Test file existence.
#define F_OK 0
/// @brief Test execute permission.
#define X_OK 1
/// @brief Test write permission.
#define W_OK 2
/// @brief Test read permission.
#define R_OK 4

/// @brief `sysconf` name for maximum argument length.
#define _SC_ARG_MAX 0
/// @brief `sysconf` name for maximum child processes per user.
#define _SC_CHILD_MAX 1
/// @brief `sysconf` name for clock ticks per second.
#define _SC_CLK_TCK 2
/// @brief `sysconf` name for maximum supplementary groups.
#define _SC_NGROUPS_MAX 3
/// @brief `sysconf` name for maximum open file descriptors.
#define _SC_OPEN_MAX 4
/// @brief `sysconf` name for system memory page size.
#define _SC_PAGESIZE 30
/// @brief `sysconf` alias for `_SC_PAGESIZE`.
#define _SC_PAGE_SIZE _SC_PAGESIZE
/// @brief `sysconf` name for maximum input line length.
#define _SC_LINE_MAX 43
/// @brief `sysconf` name for password buffer size.
#define _SC_GETPW_R_SIZE_MAX 70
/// @brief `sysconf` name for group buffer size.
#define _SC_GETGR_R_SIZE_MAX 69
/// @brief `sysconf` name for configured processor count.
#define _SC_NPROCESSORS_CONF 83
/// @brief `sysconf` name for online processor count.
#define _SC_NPROCESSORS_ONLN 84
/// @brief `sysconf` name for total physical memory pages.
#define _SC_PHYS_PAGES 85
/// @brief `sysconf` name for maximum host name length.
#define _SC_HOST_NAME_MAX 180
/// @brief `sysconf` name for maximum login name length.
#define _SC_LOGIN_NAME_MAX 71
/// @brief `sysconf` name for maximum symbolic link loop count.
#define _SC_SYMLOOP_MAX 8
/// @brief `sysconf` name for maximum path length.
#define _SC_PATH_MAX 90
/// @brief `sysconf` name for maximum file name length.
#define _SC_NAME_MAX 14
/// @brief `sysconf` name for maximum arguments to `exec`.
#define _SC_EXEC_MAX 0
/// @brief `sysconf` name for pipe buffer size.
#define _SC_PIPE_BUF 512
/// @brief `sysconf` name for asynchronous I/O support.
#define _SC_ASYNC_IO 12
/// @brief `sysconf` name for synchronised I/O support.
#define _SC_SYNC_IO 13
/// @brief `sysconf` name for job control support.
#define _SC_JOB_CONTROL 7
/// @brief `sysconf` name for saved-ids support.
#define _SC_SAVED_IDS 91
/// @brief `sysconf` name for version of POSIX.1 supported.
#define _SC_VERSION 200809L
/// @brief `sysconf` name for number of supported streams.
#define _SC_STREAM_MAX 20
/// @brief `sysconf` name for timezone string length.
#define _SC_TZNAME_MAX 6

/// @brief `confstr` name for maximum path length.
#define _CS_PATH 0
/// @brief `confstr` name for maximum name length.
#define _CS_NAME_MAX 1
/// @brief `confstr` name for maximum line length.
#define _CS_LINE_MAX 2
/// @brief `confstr` name for POSIX version.
#define _CS_POSIX_VERSION 3
/// @brief `confstr` name for `V7` version.
#define _CS_V7_VERSION 4

/// @brief `pathconf` name for maximum path length.
#define _PC_PATH_MAX 0
/// @brief `pathconf` name for maximum file name length.
#define _PC_NAME_MAX 1
/// @brief `pathconf` name for pipe buffer size.
#define _PC_PIPE_BUF 2
/// @brief `pathconf` name for no-truncation flag.
#define _PC_NO_TRUNC 3
/// @brief `pathconf` name for asynchronous I/O flag.
#define _PC_ASYNC_IO 4
/// @brief `pathconf` name for synchronised I/O flag.
#define _PC_SYNC_IO 5
/// @brief `pathconf` name for link count limit.
#define _PC_LINK_MAX 6
/// @brief `pathconf` name for file size bits.
#define _PC_FILESIZEBITS 7
/// @brief `pathconf` name for terminal special-char disable value.
#define _PC_VDISABLE 8
/// @brief `pathconf` name for maximum arguments.
#define _PC_ARG_MAX 9
/// @brief `pathconf` name for maximum open files.
#define _PC_OPEN_MAX 10

/// @brief `POSIX.1-2024` (Issue 8) version supported by this implementation.
#define _POSIX_VERSION 202405L
/// @brief POSIX.2 shell and utilities version supported.
#define _POSIX2_VERSION 202405L
/// @brief X/Open Issue 8 version supported.
#define _XOPEN_VERSION 800

/// @brief Null-terminated process environment array.
extern char** environ;

/// @brief Read up to `count` bytes from `fd` into `buf`.
/// @param fd Open source file descriptor.
/// @param buf Destination buffer.
/// @param count Maximum bytes to read.
/// @return Bytes read, `0` at end of file, or `-1`.
ssize_t read(int fd, void* buf, size_t count);

/// @brief Write up to `count` bytes from `buf` to file descriptor `fd`.
/// @param fd Open destination file descriptor.
/// @param buf Source byte buffer.
/// @param count Number of bytes to write.
/// @return Bytes written on success, or `-1` with `errno` set.
ssize_t write(int fd, const void* buf, size_t count);

/// @brief Read up to `count` bytes from `fd` at `offset` without moving file offset.
/// @param fd Open file descriptor.
/// @param buf Destination buffer.
/// @param count Maximum bytes to read.
/// @param offset File byte offset.
/// @return Bytes read, or `-1`.
ssize_t pread(int fd, void* buf, size_t count, off_t offset);

/// @brief Write up to `count` bytes to `fd` at `offset` without moving file offset.
/// @param fd Open file descriptor.
/// @param buf Source buffer.
/// @param count Byte count to write.
/// @param offset File byte offset.
/// @return Bytes written, or `-1`.
ssize_t pwrite(int fd, const void* buf, size_t count, off_t offset);

/// @brief Reposition read/write file offset on `fd`.
/// @param fd Open file descriptor.
/// @param offset Signed byte offset.
/// @param whence Seek origin (`SEEK_SET`, `SEEK_CUR`, or `SEEK_END`).
/// @return Resulting file offset, or `-1`.
off_t lseek(int fd, off_t offset, int whence);

/// @brief Close open file descriptor `fd`.
/// @param fd File descriptor to close.
/// @return Zero on success, or `-1`.
int close(int fd);

/// @brief Duplicate open file descriptor `oldfd` to lowest available slot.
/// @param oldfd Source file descriptor.
/// @return New file descriptor, or `-1`.
int dup(int oldfd);

/// @brief Duplicate open file descriptor `oldfd` onto `newfd`.
/// @param oldfd Source file descriptor.
/// @param newfd Target file descriptor slot.
/// @return `newfd` on success, or `-1`.
int dup2(int oldfd, int newfd);

/// @brief Create an anonymous unidirectional pipe pair.
/// @param pipefd Two-element array receiving `[read_fd, write_fd]`.
/// @return Zero on success, or `-1`.
int pipe(int pipefd[2]);

/// @brief Create an anonymous unidirectional pipe pair with `flags`.
/// @param pipefd Two-element array receiving `[read_fd, write_fd]`.
/// @param flags Pipe flags (`O_CLOEXEC`, `O_NONBLOCK`).
/// @return Zero on success, or `-1`.
int pipe2(int pipefd[2], int flags);

/// @brief Flag instructing `posix_close` to leave `fd` open on `EINTR`.
#define POSIX_CLOSE_RESTART 0

/// @brief Atomically duplicate `oldfd` onto `newfd` with `O_CLOEXEC`/`O_CLOFORK` flags.
/// @param oldfd Source open file descriptor.
/// @param newfd Target file descriptor (must differ from `oldfd`).
/// @param flags Combination of `O_CLOEXEC` and `O_CLOFORK`.
/// @return `newfd` on success, or `-1` with `errno` set.
int dup3(int oldfd, int newfd, int flags);

/// @brief Close `fd` with `POSIX.1-2024` restart semantics.
/// @param fd Open file descriptor to close.
/// @param flag `0` or `POSIX_CLOSE_RESTART`.
/// @return Zero on success, or `-1` with `errno` set.
int posix_close(int fd, int flag);

/// @brief Fill `buffer` with up to `256` random bytes from the kernel entropy pool.
/// @param buffer Destination buffer pointer.
/// @param length Requested byte count (maximum `256`).
/// @return Zero on success, or `-1` with `errno` set.
int getentropy(void* buffer, size_t length);

/// @brief Check caller access permissions on `pathname`.
/// @param pathname Target path.
/// @param mode Access mask (`F_OK`, `R_OK`, `W_OK`, `X_OK`).
/// @return Zero when permitted, or `-1`.
int access(const char* pathname, int mode);

/// @brief Check access permissions relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target path.
/// @param mode Access mask.
/// @param flags Lookup flags (`AT_EACCESS`).
/// @return Zero when permitted, or `-1`.
int faccessat(int dirfd, const char* pathname, int mode, int flags);

/// @brief Change current working directory to `path`.
/// @param path Target directory path.
/// @return Zero on success, or `-1`.
int chdir(const char* path);

/// @brief Change current working directory to open directory `fd`.
/// @param fd Open directory descriptor.
/// @return Zero on success, or `-1`.
int fchdir(int fd);

/// @brief Copy current working directory path into `buf`.
/// @param buf Destination buffer.
/// @param size Byte capacity of `buf`.
/// @return `buf` on success, or `NULL`.
char* getcwd(char* buf, size_t size);

/// @brief Remove empty directory `pathname`.
/// @param pathname Target directory path.
/// @return Zero on success, or `-1`.
int rmdir(const char* pathname);

/// @brief Remove file or symbolic link at `pathname`.
/// @param pathname Target path.
/// @return Zero on success, or `-1`.
int unlink(const char* pathname);

/// @brief Remove file, link, or directory relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target path.
/// @param flags Removal flags (`AT_REMOVEDIR`).
/// @return Zero on success, or `-1`.
int unlinkat(int dirfd, const char* pathname, int flags);

/// @brief Create a hard link from `newpath` to `oldpath`.
/// @param oldpath Existing file path.
/// @param newpath New link path.
/// @return Zero on success, or `-1`.
int link(const char* oldpath, const char* newpath);

/// @brief Create a hard link relative to directory descriptors.
/// @param olddirfd Source directory descriptor or `AT_FDCWD`.
/// @param oldpath Existing file path.
/// @param newdirfd Destination directory descriptor or `AT_FDCWD`.
/// @param newpath New link path.
/// @param flags Lookup flags (`AT_SYMLINK_FOLLOW`).
/// @return Zero on success, or `-1`.
int linkat(int olddirfd, const char* oldpath, int newdirfd, const char* newpath, int flags);

/// @brief Create a symbolic link at `linkpath` pointing to `target`.
/// @param target Symbolic link target string.
/// @param linkpath New symbolic link path.
/// @return Zero on success, or `-1`.
int symlink(const char* target, const char* linkpath);

/// @brief Create a symbolic link relative to `newdirfd`.
/// @param target Symbolic link target string.
/// @param newdirfd Destination directory descriptor or `AT_FDCWD`.
/// @param linkpath New symbolic link path.
/// @return Zero on success, or `-1`.
int symlinkat(const char* target, int newdirfd, const char* linkpath);

/// @brief Read symbolic link target of `pathname` into `buf`.
/// @param pathname Symbolic link path.
/// @param buf Destination buffer.
/// @param bufsiz Byte capacity of `buf`.
/// @return Target byte count excluding null terminator, or `-1`.
ssize_t readlink(const char* pathname, char* buf, size_t bufsiz);

/// @brief Read symbolic link target relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Symbolic link path.
/// @param buf Destination buffer.
/// @param bufsiz Byte capacity of `buf`.
/// @return Target byte count excluding null terminator, or `-1`.
ssize_t readlinkat(int dirfd, const char* pathname, char* buf, size_t bufsiz);

/// @brief Truncate file `path` to `length` bytes.
/// @param path Target file path.
/// @param length New byte length.
/// @return Zero on success, or `-1`.
int truncate(const char* path, off_t length);

/// @brief Truncate open file `fd` to `length` bytes.
/// @param fd Open writable file descriptor.
/// @param length New byte length.
/// @return Zero on success, or `-1`.
int ftruncate(int fd, off_t length);

/// @brief Update owner user and group IDs on `pathname`.
/// @param pathname Target path.
/// @param owner New owner user ID, or `(uid_t)-1`.
/// @param group New owner group ID, or `(gid_t)-1`.
/// @return Zero on success, or `-1`.
int chown(const char* pathname, uid_t owner, gid_t group);

/// @brief Update owner user and group IDs without following symbolic links.
/// @param pathname Target path.
/// @param owner New owner user ID, or `(uid_t)-1`.
/// @param group New owner group ID, or `(gid_t)-1`.
/// @return Zero on success, or `-1`.
int lchown(const char* pathname, uid_t owner, gid_t group);

/// @brief Update owner user and group IDs on open descriptor `fd`.
/// @param fd Open file descriptor.
/// @param owner New owner user ID, or `(uid_t)-1`.
/// @param group New owner group ID, or `(gid_t)-1`.
/// @return Zero on success, or `-1`.
int fchown(int fd, uid_t owner, gid_t group);

/// @brief Update owner user and group IDs relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target path.
/// @param owner New owner user ID, or `(uid_t)-1`.
/// @param group New owner group ID, or `(gid_t)-1`.
/// @param flags Lookup flags (`AT_SYMLINK_NOFOLLOW`).
/// @return Zero on success, or `-1`.
int fchownat(int dirfd, const char* pathname, uid_t owner, gid_t group, int flags);

/// @brief Flush all dirty filesystem metadata and data to disk.
void sync(void);

/// @brief Flush modified buffers for open descriptor `fd` to disk.
/// @param fd Open file descriptor.
/// @return Zero on success, or `-1`.
int fsync(int fd);

/// @brief Flush modified file data for open descriptor `fd` to disk.
/// @param fd Open file descriptor.
/// @return Zero on success, or `-1`.
int fdatasync(int fd);

/// @brief Stop the calling process immediately without running exit handlers.
/// @param status Process exit status code.
[[noreturn]] void _exit(int status);

/// @brief Duplicate the calling process address space and descriptors.
/// @return Child `PID` to parent, `0` to child, or `-1` on error.
pid_t fork(void);

#ifdef _VICTORIOS_LEGACY_ISSUE7
/// @brief Create a child process sharing memory briefly until `execve` or `_exit`.
/// @return Child `PID` to parent, `0` to child, or `-1` on error.
pid_t vfork(void);
#endif

/// @brief Replace the current process image with executable `pathname`.
/// @param pathname Executable path.
/// @param argv Null-terminated argument vector.
/// @param envp Null-terminated environment vector.
/// @return Only returns `-1` on error.
int execve(const char* pathname, char* const argv[], char* const envp[]);

/// @brief Replace process image using current `environ`.
/// @param pathname Executable path.
/// @param argv Null-terminated argument vector.
/// @return Only returns `-1` on error.
int execv(const char* pathname, char* const argv[]);

/// @brief Replace process image searching `PATH` when `file` lacks `'/'`.
/// @param file Executable filename or path.
/// @param argv Null-terminated argument vector.
/// @return Only returns `-1` on error.
int execvp(const char* file, char* const argv[]);

/// @brief Replace process image with variadic arguments.
/// @param pathname Executable path.
/// @param arg First argument followed by `NULL`-terminated list.
/// @return Only returns `-1` on error.
int execl(const char* pathname, const char* arg, ...);

/// @brief Replace process image searching `PATH` with variadic arguments.
/// @param file Executable filename or path.
/// @param arg First argument followed by `NULL`-terminated list.
/// @return Only returns `-1` on error.
int execlp(const char* file, const char* arg, ...);
/// @brief Replace process image with variadic arguments and caller environment.
/// @param pathname Executable path.
/// @param arg First argument followed by `NULL`-terminated list.
/// @return Only returns `-1` on error.
int execle(const char* pathname, const char* arg, ...);
/// @brief Detach from terminal: `chdir("/")`, redirect standard descriptors, fork, `setsid`.
/// @param nochdir Non-zero to skip `chdir("/")`.
/// @param noclose Non-zero to skip redirecting standard descriptors to `/dev/null`.
/// @return Zero in the daemon child, `-1` on error.
int daemon(int nochdir, int noclose);
/// @brief Replace process image searching `PATH` with variadic arguments and caller environment.
/// @param file Executable filename or path.
/// @param arg First argument followed by `NULL`-terminated list.
/// @return Only returns `-1` on error.
int execvpe(const char* file, char* const argv[], char* const envp[]);
/// @brief Replace process image using an open file descriptor.
/// @param fd Open executable file descriptor.
/// @param argv Argument vector.
/// @param envp Environment vector.
/// @return Only returns `-1` on error.
int fexecve(int fd, char* const argv[], char* const envp[]);
/// @brief Get the login name of the current user.
/// @return Static login name string, or `NULL` with `errno` set.
char* getlogin(void);
/// @brief Encrypt a password string with `DES` or `MD5` crypt.
/// @param key Password string.
/// @param salt Two-character salt.
/// @return Static encrypted string, or `NULL` with `errno` set.
char* crypt(const char* key, const char* salt);
/// @brief Encrypt or decrypt a 64-bit block in place.
/// @param block 64-bit data block.
/// @param edflag Zero to encrypt, non-zero to decrypt.
void encrypt(char block[64], int edflag);

/// @brief Query the numeric process identifier (`PID`) of the calling process.
/// @return Positive process identifier.
pid_t getpid(void);

/// @brief Query parent process identifier of the calling process.
/// @return Parent process ID.
pid_t getppid(void);

/// @brief Query real user identifier.
/// @return Real user ID.
uid_t getuid(void);

/// @brief Query effective user identifier.
/// @return Effective user ID.
uid_t geteuid(void);

/// @brief Query real group identifier.
/// @return Real group ID.
gid_t getgid(void);

/// @brief Query effective group identifier.
/// @return Effective group ID.
gid_t getegid(void);

/// @brief Set user identifier of the calling process.
/// @param uid New user ID.
/// @return Zero on success, or `-1`.
int setuid(uid_t uid);

/// @brief Set effective user identifier.
/// @param uid New effective user ID.
/// @return Zero on success, or `-1`.
int seteuid(uid_t uid);

/// @brief Set group identifier of the calling process.
/// @param gid New group ID.
/// @return Zero on success, or `-1`.
int setgid(gid_t gid);

/// @brief Set effective group identifier.
/// @param gid New effective group ID.
/// @return Zero on success, or `-1`.
int setegid(gid_t gid);

/// @brief Query supplementary group IDs into `list`.
/// @param size Slot capacity of `list`.
/// @param list Output group ID array.
/// @return Number of supplementary groups, or `-1`.
int getgroups(int size, gid_t list[]);

/// @brief Set supplementary group IDs from `list`.
/// @param size Number of entries in `list`.
/// @param list Input group ID array.
/// @return Zero on success, or `-1`.
int setgroups(size_t size, const gid_t* list);

/// @brief Query process group identifier of `pid`.
/// @param pid Target process ID (`0` for caller).
/// @return Process group ID, or `-1`.
pid_t getpgid(pid_t pid);

/// @brief Set process group identifier of `pid` to `pgid`.
/// @param pid Target process ID (`0` for caller).
/// @param pgid Target process group ID (`0` for `pid`).
/// @return Zero on success, or `-1`.
int setpgid(pid_t pid, pid_t pgid);

/// @brief Query process group identifier of the calling process.
/// @return Caller process group ID.
pid_t getpgrp(void);
/// @brief Set the process group ID of the calling process (`setpgrp`).
pid_t setpgrp(void);

/// @brief Query session identifier of `pid`.
/// @param pid Target process ID (`0` for caller).
/// @return Session ID, or `-1`.
pid_t getsid(pid_t pid);

/// @brief Create a new session and set caller as session leader.
/// @return New session ID, or `-1`.
pid_t setsid(void);

/// @brief Query foreground process group ID of terminal `fd`.
/// @param fd Open terminal descriptor.
/// @return Foreground process group ID, or `-1`.
pid_t tcgetpgrp(int fd);

/// @brief Set foreground process group ID of terminal `fd` to `pgrp`.
/// @param fd Open terminal descriptor.
/// @param pgrp Target process group ID.
/// @return Zero on success, or `-1`.
int tcsetpgrp(int fd, pid_t pgrp);

/// @brief Query session ID of the controlling terminal of `fd`.
/// @param fd Open terminal descriptor.
/// @return Session ID, or `-1`.
pid_t tcgetsid(int fd);

/// @brief Test whether descriptor `fd` refers to a terminal device.
/// @param fd Open file descriptor.
/// @return `1` for terminal, `0` otherwise.
int isatty(int fd);

/// @brief Return terminal pathname for `fd` in static buffer.
/// @param fd Open terminal descriptor.
/// @return Terminal pathname, or `NULL`.
char* ttyname(int fd);

/// @brief Copy terminal pathname for `fd` into `buf`.
/// @param fd Open terminal descriptor.
/// @param buf Destination buffer.
/// @param buflen Byte capacity of `buf`.
/// @return Zero on success, or positive `errno`.
int ttyname_r(int fd, char* buf, size_t buflen);

/// @brief Sleep for at least `seconds` elapsed seconds.
/// @param seconds Sleep duration in seconds.
/// @return Unelapsed seconds remaining when interrupted.
unsigned int sleep(unsigned int seconds);

/// @brief Sleep for at least `usec` microseconds.
/// @param usec Sleep duration in microseconds.
/// @return Zero on success, or `-1`.
int usleep(useconds_t usec);

/// @brief Schedule `SIGALRM` delivery after `seconds`.
/// @param seconds Delay in seconds (`0` cancels alarm).
/// @return Remaining seconds from any previous alarm.
unsigned int alarm(unsigned int seconds);

/// @brief Suspend calling thread until a signal arrives.
/// @return Always `-1` with `errno = EINTR`.
int pause(void);

/// @brief Adjust calling process scheduling priority by `inc`.
/// @param inc Priority increment.
/// @return New priority value, or `-1`.
int nice(int inc);

/// @brief Query runtime system configuration value for `name`.
/// @param name Configuration parameter identifier (`_SC_*`).
/// @return Configuration value, or `-1`.
long sysconf(int name);

/// @brief Query a system configuration string for `name`.
/// @param name `_CS_*` identifier.
/// @param buf Destination buffer.
/// @param len Byte capacity of `buf`.
/// @return Bytes written (excluding null), or `0` when unknown.
size_t confstr(int name, char* buf, size_t len);

/// @brief Query a path-dependent configuration value for `path`.
/// @param path Target path.
/// @param name `_PC_*` identifier.
/// @return Configuration value, or `-1`.
long pathconf(const char* path, int name);

/// @brief Query a descriptor-dependent configuration value for `fd`.
/// @param fd Open file descriptor.
/// @param name `_PC_*` identifier.
/// @return Configuration value, or `-1`.
long fpathconf(int fd, int name);

/// @brief Advise the kernel about expected access patterns for `fd`.
/// @param fd Open file descriptor.
/// @param offset Start byte offset.
/// @param len Byte length (`0` for to end).
/// @param advice `POSIX_FADV_*` advice code.
/// @return Zero on success, or an `errno` code.
int posix_fadvise(int fd, off_t offset, off_t len, int advice);

/// @brief Advise the kernel about memory usage for the address range.
/// @param addr Page-aligned start address.
/// @param len Byte length.
/// @param advice `POSIX_MADV_*` advice code.
/// @return Zero on success, or an `errno` code.
int posix_madvise(void* addr, size_t len, int advice);

/// @brief Preallocate storage for `fd` up to `offset + len` bytes.
/// @param fd Open file descriptor.
/// @param offset Start byte offset.
/// @param len Byte length to reserve.
/// @return Zero on success, or an `errno` code.
int posix_fallocate(int fd, off_t offset, off_t len);

/// @brief Copy system hostname into `name`.
/// @param name Destination buffer.
/// @param len Byte capacity of `name`.
/// @return Zero on success, or `-1`.
int gethostname(char* name, size_t len);

/// @brief Set system hostname to `name`.
/// @param name Source hostname string.
/// @param len Byte length of `name`.
/// @return Zero on success, or `-1`.
int sethostname(const char* name, size_t len);

/// @brief Return unique 32-bit host identifier.
/// @return Host identifier integer.
long gethostid(void);

/// @brief Copy calling user login name into `buf`.
/// @param buf Destination buffer.
/// @param bufsize Byte capacity of `buf`.
/// @return Zero on success, or positive `errno`.
int getlogin_r(char* buf, size_t bufsize);

/// @brief Change root directory of the calling process to `path`.
/// @param path Target directory path.
/// @return Zero on success, or `-1`.
int chroot(const char* path);

/// @brief Return system memory page size in bytes.
/// @return Page size (`4096`).
int getpagesize(void);

/// @brief X/Open feature-test macro values.
#define _XOPEN_ENH_I18N 1
#define _XOPEN_UNIX 1
#define _XOPEN_REALTIME 1
#define _XOPEN_REALTIME_THREADS 1
#define _XOPEN_XCU_VERSION 4

/// @brief POSIX.1-2008 option group macros.
#define _POSIX_ADVISORY_INFO 200809L
#define _POSIX_ASYNCHRONOUS_IO 200809L
#define _POSIX_BARRIERS 200809L
#define _POSIX_CHOWN_RESTRICTED 1
#define _POSIX_CLOCK_SELECTION 200809L
#define _POSIX_CPUTIME 200809L
#define _POSIX_FSYNC 200809L
#define _POSIX_IPV6 200809L
#define _POSIX_JOB_CONTROL 1
#define _POSIX_MAPPED_FILES 200809L
#define _POSIX_MEMLOCK 200809L
#define _POSIX_MEMLOCK_RANGE 200809L
#define _POSIX_MEMORY_PROTECTION 200809L
#define _POSIX_MESSAGE_PASSING 200809L
#define _POSIX_MONOTONIC_CLOCK 200809L
#define _POSIX_NO_TRUNC 1
#define _POSIX_PRIORITIZED_IO 200809L
#define _POSIX_PRIORITY_SCHEDULING 200809L
#define _POSIX_RAW_SOCKETS 200809L
#define _POSIX_READER_WRITER_LOCKS 200809L
#define _POSIX_REALTIME_SIGNALS 200809L
#define _POSIX_REGEXP 1
#define _POSIX_SAVED_IDS 1
#define _POSIX_SEMAPHORES 200809L
#define _POSIX_SHARED_MEMORY_OBJECTS 200809L
#define _POSIX_SHELL 1
#define _POSIX_SPAWN 200809L
#define _POSIX_SPIN_LOCKS 200809L
#define _POSIX_SPORADIC_SERVER 200809L
#define _POSIX_SYNCHRONIZED_IO 200809L
#define _POSIX_THREAD_ATTR_STACKADDR 200809L
#define _POSIX_THREAD_ATTR_STACKSIZE 200809L
#define _POSIX_THREAD_CPUTIME 200809L
#define _POSIX_THREAD_PRIO_INHERIT -1
#define _POSIX_THREAD_PRIO_PROTECT -1
#define _POSIX_THREAD_PRIORITY_SCHEDULING 200809L
#define _POSIX_THREAD_PROCESS_SHARED 200809L
#define _POSIX_THREAD_ROBUST_PRIO_INHERIT -1
#define _POSIX_THREAD_ROBUST_PRIO_PROTECT -1
#define _POSIX_THREAD_SAFE_FUNCTIONS 200809L
#define _POSIX_THREAD_SPORADIC_SERVER 200809L
#define _POSIX_THREADS 200809L
#define _POSIX_TIMEOUTS 200809L
#define _POSIX_TIMERS 200809L
#define _POSIX_TRACE -1
#define _POSIX_TRACE_EVENT_FILTER -1
#define _POSIX_TRACE_INHERIT -1
#define _POSIX_TRACE_LOG -1
#define _POSIX_TYPED_MEMORY_OBJECTS -1
#define _POSIX_V6_ILP32_OFF32 -1
#define _POSIX_V6_ILP32_OFFBIG -1
#define _POSIX_V6_LP64_OFF64 1
#define _POSIX_V6_LPBIG_OFFBIG 1
#define _POSIX_V7_ILP32_OFF32 -1
#define _POSIX_V7_ILP32_OFFBIG -1
#define _POSIX_V7_LP64_OFF64 1
#define _POSIX_V7_LPBIG_OFFBIG 1
#define _POSIX2_BC_BASE_MAX 36
#define _POSIX2_BC_DIM_MAX 2048
#define _POSIX2_BC_SCALE_MAX 99
#define _POSIX2_BC_STRING_MAX 1000
#define _POSIX2_CHARCLASS_NAME_MAX 14
#define _POSIX2_COLL_WEIGHTS_MAX 2
#define _POSIX2_EXPR_NEST_MAX 32
#define _POSIX2_LINE_MAX 2048
#define _POSIX2_RE_DUP_MAX 255
#define _POSIX2_UPE -1

/// @brief POSIX.2 option group macros.
#define _POSIX2_C_BIND -1
#define _POSIX2_C_DEV -1
#define _POSIX2_FORT_DEV -1
#define _POSIX2_FORT_RUN -1
#define _POSIX2_LOCALEDEF -1
#define _POSIX2_SW_DEV -1

/// @brief `confstr` name constants.
#define _CS_POSIX_V7_ILP32_OFF32_CFLAGS 1
#define _CS_POSIX_V7_ILP32_OFFBIG_CFLAGS 2
#define _CS_POSIX_V7_LP64_OFF64_CFLAGS 3
#define _CS_POSIX_V7_LPBIG_OFFBIG_CFLAGS 4
#define _CS_POSIX_V6_WIDTH_RESTRICTED_ENVS 5
#define _CS_GNU_LIBC_VERSION 6
#define _CS_GNU_LIBPTHREAD_VERSION 7
#define _CS_POSIX_V5_WIDTH_RESTRICTED_ENVS 8
#define _CS_POSIX_V7_THREADS_CFLAGS 9
#define _CS_POSIX_V7_THREADS_LDFLAGS 10

/// @brief `confstr` linker-flag name constants.
#define _CS_POSIX_V7_ILP32_OFF32_LDFLAGS 11
#define _CS_POSIX_V7_ILP32_OFFBIG_LDFLAGS 12
#define _CS_POSIX_V7_LP64_OFF64_LDFLAGS 13
#define _CS_POSIX_V7_LPBIG_OFFBIG_LDFLAGS 14

/// @brief `confstr` library name constants.
#define _CS_POSIX_V7_ILP32_OFF32_LIBS 15
#define _CS_POSIX_V7_ILP32_OFFBIG_LIBS 16
#define _CS_POSIX_V7_LP64_OFF64_LIBS 17
#define _CS_POSIX_V7_LPBIG_OFFBIG_LIBS 18
#define _CS_POSIX_V6_ILP32_OFF32_LIBS 19
#define _CS_POSIX_V6_ILP32_OFFBIG_LIBS 20
#define _CS_POSIX_V6_LP64_OFF64_LIBS 21
#define _CS_POSIX_V6_LPBIG_OFFBIG_LIBS 22

/// @brief More `confstr` name constants.
#define _CS_POSIX_V7_WIDTH_RESTRICTED_ENVS 23
#define _CS_POSIX_V6_ILP32_OFF32_CFLAGS 24

/// @brief `confstr` environment constants.
#define _CS_V7_ENV 25
/// @brief `lockf` command: block until the lock is available.
#define F_LOCK 1
/// @brief `lockf` command: try the lock once.
#define F_TLOCK 2
/// @brief `lockf` command: test the lock.
#define F_TEST 3
/// @brief `lockf` command: unlock.
#define F_ULOCK 0

/// @brief Value disabling terminal special characters (`_PC_VDISABLE`).
#define _POSIX_VDISABLE 0
/// @brief Additional `sysconf` and `pathconf` name constants.
#define _PC_ALLOC_SIZE_MIN 200
#define _PC_CHOWN_RESTRICTED 201
#define _PC_MAX_CANON 202
#define _PC_MAX_INPUT 203
#define _PC_REC_INCR_XFER_SIZE 204
#define _PC_REC_MAX_XFER_SIZE 205
#define _PC_REC_MIN_XFER_SIZE 206
#define _PC_REC_XFER_ALIGN 207
#define _PC_SYMLINK_MAX 208
#define _SC_2_CHAR_TERM 209
#define _SC_2_C_BIND 210
#define _SC_2_C_DEV 211
#define _SC_2_FORT_DEV 212
#define _SC_2_FORT_RUN 213
#define _SC_2_LOCALEDEF 214
#define _SC_2_PBS 215
#define _SC_2_PBS_ACCOUNTING 216
#define _SC_2_PBS_CHECKPOINT 217
#define _SC_2_PBS_LOCATE 218
#define _SC_2_PBS_MESSAGE 219
#define _SC_2_PBS_TRACK 220
#define _SC_2_SW_DEV 221
#define _SC_2_UPE 222
#define _SC_2_VERSION 223
#define _SC_ADVISORY_INFO 224
#define _SC_AIO_LISTIO_MAX 225
#define _SC_AIO_MAX 226
#define _SC_AIO_PRIO_DELTA_MAX 227
#define _SC_ASYNCHRONOUS_IO 228
#define _SC_ATEXIT_MAX 229
#define _SC_BARRIERS 230
#define _SC_BC_BASE_MAX 231
#define _SC_BC_DIM_MAX 232
#define _SC_BC_SCALE_MAX 233
#define _SC_BC_STRING_MAX 234
#define _SC_CLOCK_SELECTION 235
#define _SC_COLL_WEIGHTS_MAX 236
#define _SC_CPUTIME 237
#define _SC_DELAYTIMER_MAX 238
#define _SC_EXPR_NEST_MAX 239
#define _SC_FSYNC 240
#define _SC_IOV_MAX 241
#define _SC_IPV6 242
#define _SC_MAPPED_FILES 243
#define _SC_MEMLOCK 244
#define _SC_MEMLOCK_RANGE 245
#define _SC_MEMORY_PROTECTION 246
#define _SC_MESSAGE_PASSING 247
#define _SC_MONOTONIC_CLOCK 248
#define _SC_MQ_OPEN_MAX 249
#define _SC_MQ_PRIO_MAX 250
#define _SC_PRIORITIZED_IO 251
#define _SC_PRIORITY_SCHEDULING 252
#define _SC_RAW_SOCKETS 253
#define _SC_READER_WRITER_LOCKS 254
#define _SC_REALTIME_SIGNALS 255
#define _SC_REGEXP 256
#define _SC_RE_DUP_MAX 257
#define _SC_RTSIG_MAX 258
#define _SC_SEMAPHORES 259
#define _SC_SEM_NSEMS_MAX 260
#define _SC_SEM_VALUE_MAX 261
#define _SC_SHARED_MEMORY_OBJECTS 262
#define _SC_SHELL 263
#define _SC_SIGQUEUE_MAX 264
#define _SC_SPAWN 265
#define _SC_SPIN_LOCKS 266
#define _SC_SPORADIC_SERVER 267
#define _SC_SS_REPL_MAX 268
#define _SC_SYNCHRONIZED_IO 269
#define _SC_THREADS 270
#define _SC_THREAD_ATTR_STACKADDR 271
#define _SC_THREAD_ATTR_STACKSIZE 272
#define _SC_THREAD_CPUTIME 273
#define _SC_THREAD_DESTRUCTOR_ITERATIONS 274
#define _SC_THREAD_KEYS_MAX 275
#define _SC_THREAD_PRIORITY_SCHEDULING 276
#define _SC_THREAD_PRIO_INHERIT 277
#define _SC_THREAD_PRIO_PROTECT 278
#define _SC_THREAD_PROCESS_SHARED 279
#define _SC_THREAD_ROBUST_PRIO_INHERIT 280
#define _SC_THREAD_ROBUST_PRIO_PROTECT 281
#define _SC_THREAD_SAFE_FUNCTIONS 282
#define _SC_THREAD_SPORADIC_SERVER 283
#define _SC_THREAD_STACK_MIN 284
#define _SC_THREAD_THREADS_MAX 285
#define _SC_TIMEOUTS 286
#define _SC_TIMERS 287
#define _SC_TIMER_MAX 288
#define _SC_TRACE 289
#define _SC_TRACE_EVENT_FILTER 290
#define _SC_TRACE_EVENT_NAME_MAX 291
#define _SC_TRACE_INHERIT 292
#define _SC_TRACE_LOG 293
#define _SC_TRACE_NAME_MAX 294
#define _SC_TRACE_SYS_MAX 295
#define _SC_TRACE_USER_EVENT_MAX 296
#define _SC_TTY_NAME_MAX 297
#define _SC_TYPED_MEMORY_OBJECTS 298
#define _SC_V7_ILP32_OFF32 299
#define _SC_V7_ILP32_OFFBIG 300
#define _SC_V7_LP64_OFF64 301
#define _SC_V7_LPBIG_OFFBIG 302
#define _SC_XOPEN_CRYPT 303
#define _SC_XOPEN_ENH_I18N 304
#define _SC_XOPEN_REALTIME 305
#define _SC_XOPEN_REALTIME_THREADS 306
#define _SC_XOPEN_SHM 307
#define _SC_XOPEN_STREAMS 308
#define _SC_XOPEN_UNIX 309
#define _SC_XOPEN_UUCP 310
#define _SC_XOPEN_VERSION 311

/// @brief `pathconf` name: maximum symbolic links in a path.
#define _PC_2_SYMLINKS 30
/// @brief `pathconf` name: maximum asynchronous I/O operations.
#define _PC_ASYNC_IO2 31
/// @brief `pathconf` name: maximum prioritised I/O operations.
#define _PC_PRIO_IO 32
/// @brief `pathconf` name: timestamp resolution in nanoseconds.
#define _PC_TIMESTAMP_RESOLUTION 33
#define _CS_V6_ENV 26

/// @brief Parse command-line options (declared here per `POSIX`).
/// @param argc Argument count.
/// @param argv Argument vector.
/// @param optstring Option string.
/// @return Next option character, or `-1` when done.
int getopt(int argc, char* const argv[], const char* optstring);
/// @brief `lockf` function: record-lock a file section.
/// @param fd Open file descriptor.
/// @param cmd `F_LOCK`, `F_TLOCK`, `F_TEST`, or `F_ULOCK`.
/// @param len Byte count.
/// @return Zero on success, or `-1` with `errno` set.
int lockf(int fd, int cmd, off_t len);
/// @brief `setregid` function.
int setregid(gid_t x0, gid_t x1);
/// @brief `setreuid` function.
int setreuid(uid_t x0, uid_t x1);
/// @brief `swab` function.
void swab(const void* __restrict x0, void* __restrict x1, ssize_t x2);

#ifdef __cplusplus
}
#endif

#endif
