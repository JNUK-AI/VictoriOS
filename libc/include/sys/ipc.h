#ifndef _VICTORIOS_SYS_IPC_H
#define _VICTORIOS_SYS_IPC_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Private key creating a new `IPC` object.
#define IPC_PRIVATE ((key_t)0)
/// @brief Create `IPC` key when missing.
#define IPC_CREAT 01000
/// @brief Fail with `EEXIST` when `IPC` key already exists.
#define IPC_EXCL 02000
/// @brief Non-blocking `IPC` flag.
#define IPC_NOWAIT 04000

/// @brief Remove `IPC` object control command.
#define IPC_RMID 0
/// @brief Set `IPC` object permissions control command.
#define IPC_SET 1
/// @brief Query `IPC` object metadata control command.
#define IPC_STAT 2

/// @brief System V `IPC` permission and ownership metadata.
struct ipc_perm {
    /// @brief `IPC` key.
    key_t __key;
    /// @brief Owner user ID.
    uid_t uid;
    /// @brief Owner group ID.
    gid_t gid;
    /// @brief Creator user ID.
    uid_t cuid;
    /// @brief Creator group ID.
    gid_t cgid;
    /// @brief Access permission bits.
    mode_t mode;
    /// @brief Slot sequence number.
    unsigned short __seq;
};

/// @brief Generate an interprocess communication key from a path and id.
/// @param path Existing file path.
/// @param proj_id Project identifier byte.
/// @return The generated key, or `(key_t)-1` with `errno` set.
key_t ftok(const char* path, int proj_id);
#ifdef __cplusplus
}
#endif

#endif
