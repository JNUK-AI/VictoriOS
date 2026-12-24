#ifndef _VICTORIOS_SPAWN_H
#define _VICTORIOS_SPAWN_H

#include <signal.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief `POSIX_SPAWN_SETPGROUP` attribute flag: set the child process group.
#define POSIX_SPAWN_SETPGROUP 0x01
/// @brief `POSIX_SPAWN_SETSIGDEF` attribute flag: reset signal dispositions in the child.
#define POSIX_SPAWN_SETSIGDEF 0x04
/// @brief `POSIX_SPAWN_SETSIGMASK` attribute flag: set the child signal mask.
#define POSIX_SPAWN_SETSIGMASK 0x02
/// @brief `POSIX_SPAWN_RESETIDS` attribute flag: reset effective ids in the child.
#define POSIX_SPAWN_RESETIDS 0x08

/// @brief Opaque spawn attribute object.
typedef struct {
    /// @brief Active `POSIX_SPAWN_*` flag bits.
    short __flags;
    /// @brief Process group for `POSIX_SPAWN_SETPGROUP`.
    pid_t __pgrp;
    /// @brief Signal mask words for `POSIX_SPAWN_SETSIGMASK`.
    uint64_t __sigmask[8];
    /// @brief Signal numbers to reset for `POSIX_SPAWN_SETSIGDEF`.
    unsigned char __sigdef[64];
} posix_spawnattr_t;

/// @brief Opaque spawn file-action object.
typedef struct {
    /// @brief Queued action count.
    size_t __count;
    /// @brief Serialised actions (kind, fd, srcFd, path, oflag, mode).
    unsigned char __data[16 * 160];
} posix_spawn_file_actions_t;

/// @brief Initialise a spawn attribute object to defaults.
/// @param attr Attribute object to initialise.
/// @return Zero on success, or an `errno` code.
int posix_spawnattr_init(posix_spawnattr_t* attr);

/// @brief Destroy a spawn attribute object.
/// @param attr Attribute object to destroy.
/// @return Zero on success, or an `errno` code.
int posix_spawnattr_destroy(posix_spawnattr_t* attr);

/// @brief Set attribute flags.
/// @param attr Attribute object.
/// @param flags `POSIX_SPAWN_*` flag bits.
/// @return Zero on success, or an `errno` code.
int posix_spawnattr_setflags(posix_spawnattr_t* attr, short flags);

/// @brief Query attribute flags.
/// @param attr Attribute object.
/// @param flags Output flag bits.
/// @return Zero on success, or an `errno` code.
int posix_spawnattr_getflags(const posix_spawnattr_t* attr, short* flags);

/// @brief Set the child process group attribute.
/// @param attr Attribute object.
/// @param pgrp Process group identifier.
/// @return Zero on success, or an `errno` code.
int posix_spawnattr_setpgroup(posix_spawnattr_t* attr, pid_t pgrp);

/// @brief Query the child process group attribute.
/// @param attr Attribute object.
/// @param pgrp Output process group identifier.
/// @return Zero on success, or an `errno` code.
int posix_spawnattr_getpgroup(const posix_spawnattr_t* attr, pid_t* pgrp);

/// @brief Set the child signal mask attribute.
/// @param attr Attribute object.
/// @param sigmask Signal set to apply.
/// @return Zero on success, or an `errno` code.
int posix_spawnattr_setsigmask(posix_spawnattr_t* attr, const sigset_t* sigmask);

/// @brief Query the child signal mask attribute.
/// @param attr Attribute object.
/// @param sigmask Output signal set.
/// @return Zero on success, or an `errno` code.
int posix_spawnattr_getsigmask(const posix_spawnattr_t* attr, sigset_t* sigmask);

/// @brief Set the reset signal dispositions attribute.
/// @param attr Attribute object.
/// @param sigdefault Signal set to reset to default.
/// @return Zero on success, or an `errno` code.
int posix_spawnattr_setsigdefault(posix_spawnattr_t* attr, const sigset_t* sigdefault);

/// @brief Query the reset signal dispositions attribute.
/// @param attr Attribute object.
/// @param sigdefault Output signal set.
/// @return Zero on success, or an `errno` code.
int posix_spawnattr_getsigdefault(const posix_spawnattr_t* attr, sigset_t* sigdefault);

/// @brief Initialise an empty file-action object.
/// @param file_actions File-action object.
/// @return Zero on success, or an `errno` code.
int posix_spawn_file_actions_init(posix_spawn_file_actions_t* file_actions);

/// @brief Destroy a file-action object.
/// @param file_actions File-action object.
/// @return Zero on success, or an `errno` code.
int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t* file_actions);

/// @brief Queue an open action: open `path` onto descriptor `fd` in the child.
/// @param file_actions File-action object.
/// @param fd Target descriptor.
/// @param path Path to open.
/// @param oflag Open flags.
/// @param mode Creation mode.
/// @return Zero on success, or an `errno` code.
int posix_spawn_file_actions_addopen(posix_spawn_file_actions_t* file_actions, int fd,
    const char* path, int oflag, mode_t mode);

/// @brief Queue a dup2 action: duplicate `newfd` from `oldfd` in the child.
/// @param file_actions File-action object.
/// @param fd Target descriptor.
/// @param oldfd Source descriptor.
/// @return Zero on success, or an `errno` code.
int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t* file_actions, int fd,
    int oldfd);

/// @brief Queue a close action: close `fd` in the child.
/// @param file_actions File-action object.
/// @param fd Descriptor to close.
/// @return Zero on success, or an `errno` code.
int posix_spawn_file_actions_addclose(posix_spawn_file_actions_t* file_actions, int fd);

/// @brief Queue a `chdir` action: change directory to `path` in the child.
/// @param file_actions File-action object.
/// @param path Target directory path.
/// @return Zero on success, or an `errno` code.
int posix_spawn_file_actions_addchdir(posix_spawn_file_actions_t* file_actions,
    const char* path);

/// @brief Queue an `fchdir` action: change directory to `fildes` in the child.
/// @param file_actions File-action object.
/// @param fildes Open directory descriptor.
/// @return Zero on success, or an `errno` code.
int posix_spawn_file_actions_addfchdir(posix_spawn_file_actions_t* file_actions, int fildes);

/// @brief Spawn a new process running `path` with `argv`/`envp`.
/// @param pid Output child process identifier.
/// @param path Executable path.
/// @param file_actions Optional file actions, or `NULL`.
/// @param attrp Optional attributes, or `NULL`.
/// @param argv Null-terminated argument vector.
/// @param envp Null-terminated environment vector.
/// @return Zero on success, or an `errno` code.
int posix_spawn(pid_t* pid, const char* path,
    const posix_spawn_file_actions_t* file_actions, const posix_spawnattr_t* attrp,
    char* const argv[], char* const envp[]);

/// @brief Spawn a new process searching `PATH` for `file`.
/// @param pid Output child process identifier.
/// @param file Executable name searched in `PATH`.
/// @param file_actions Optional file actions, or `NULL`.
/// @param attrp Optional attributes, or `NULL`.
/// @param argv Null-terminated argument vector.
/// @param envp Null-terminated environment vector.
/// @return Zero on success, or an `errno` code.
int posix_spawnp(pid_t* pid, const char* file,
    const posix_spawn_file_actions_t* file_actions, const posix_spawnattr_t* attrp,
    char* const argv[], char* const envp[]);

#ifdef __cplusplus
}
#endif

#endif
