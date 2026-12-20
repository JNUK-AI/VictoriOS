#ifndef _VICTORIOS_SYS_SHM_H
#define _VICTORIOS_SYS_SHM_H

#include <sys/ipc.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Attach shared memory segment read-only.
#define SHM_RDONLY 010000
/// @brief `shmat` flag: round the attach address down to a page boundary.
#define SHM_RND 020000
/// @brief `shmat` flag: allow read-write attach of a read-only segment.
#define SHM_REMAP 040000
/// @brief `shmat` flag: allow execute access.
#define SHM_EXEC 0100000

/// @brief Shared memory attach count type.
typedef unsigned long shmatt_t;

/// @brief System V shared memory segment status structure.
struct shmid_ds {
    /// @brief `IPC` permissions.
    struct ipc_perm shm_perm;
    /// @brief Segment size in bytes.
    size_t shm_segsz;
    /// @brief Last `shmat` time.
    time_t shm_atime;
    /// @brief Last `shmdt` time.
    time_t shm_dtime;
    /// @brief Last change time.
    time_t shm_ctime;
    /// @brief Creator process ID.
    pid_t shm_cpid;
    /// @brief Last operator process ID.
    pid_t shm_lpid;
    /// @brief Current attached process count.
    shmatt_t shm_nattch;
};

/// @brief Obtain or create a System V shared memory segment identifier.
/// @param key Segment key or `IPC_PRIVATE`.
/// @param size Minimum byte size.
/// @param shmflg Flags and permission bits.
/// @return Shared memory ID, or `-1`.
int shmget(key_t key, size_t size, int shmflg);

/// @brief Control or query System V shared memory segment `shmid`.
/// @param shmid Segment identifier.
/// @param cmd Control command (`IPC_STAT`, `IPC_SET`, `IPC_RMID`).
/// @param buf Optional status buffer.
/// @return Zero on success, or `-1`.
int shmctl(int shmid, int cmd, struct shmid_ds* buf);

/// @brief Attach shared memory segment `shmid` into caller address space.
/// @param shmid Segment identifier.
/// @param shmaddr Optional address hint (`NULL` for automatic).
/// @param shmflg Attach flags (`SHM_RDONLY`).
/// @return Mapped address, or `(void*)-1` on error.
void* shmat(int shmid, const void* shmaddr, int shmflg);

/// @brief Detach shared memory segment at `shmaddr`.
/// @param shmaddr Mapped segment address.
/// @return Zero on success, or `-1`.
int shmdt(const void* shmaddr);

/// @brief Shared memory segment alignment.
#define SHMLBA 4096

#ifdef __cplusplus
}
#endif

#endif
