#ifndef _VICTORIOS_SYS_SEM_H
#define _VICTORIOS_SYS_SEM_H

#include <sys/ipc.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Get single semaphore value command.
#define GETVAL 12
/// @brief Get semaphore count of waiters command.
#define GETNCNT 14
/// @brief Set single semaphore value command.
#define SETVAL 16
/// @brief Set all semaphore values command.
#define SETALL 17
/// @brief Get all semaphore values command.
#define GETALL 13

/// @brief System V semaphore set status structure.
struct semid_ds {
    /// @brief `IPC` permissions.
    struct ipc_perm sem_perm;
    /// @brief Last `semop` time.
    time_t sem_otime;
    /// @brief Last change time.
    time_t sem_ctime;
    /// @brief Number of semaphores in set.
    unsigned short sem_nsems;
};

/// @brief Semaphore operation descriptor passed to `semop`.
struct sembuf {
    /// @brief Zero-based semaphore index.
    unsigned short sem_num;
    /// @brief Signed semaphore delta (`< 0`, `0`, or `> 0`).
    short sem_op;
    /// @brief Operation flags (`IPC_NOWAIT`).
    short sem_flg;
};

/// @brief Obtain or create a System V semaphore set identifier.
/// @param key Semaphore key or `IPC_PRIVATE`.
/// @param nsems Semaphore count in set.
/// @param semflg Flags and permission bits.
/// @return Semaphore set ID, or `-1`.
int semget(key_t key, int nsems, int semflg);

/// @brief Perform control operation `cmd` on semaphore set `semid`.
/// @param semid Semaphore set identifier.
/// @param semnum Target semaphore index.
/// @param cmd Control command (`IPC_RMID`, `GETVAL`, `SETVAL`, `IPC_STAT`).
/// @return Command result or zero, or `-1`.
int semctl(int semid, int semnum, int cmd, ...);

/// @brief Perform atomic array of semaphore operations on `semid`.
/// @param semid Semaphore set identifier.
/// @param sops Operation array.
/// @param nsops Element count in `sops`.
/// @return Zero on success, or `-1`.
int semop(int semid, struct sembuf* sops, size_t nsops);

/// @brief `semop` flag: undo the operation on process exit.
#define SEM_UNDO 0x1000

/// @brief `semctl` command constants.
#define GETPID 11
#define GETZCNT 15
#define SEM_STAT 18
#define SEM_INFO 19

#ifdef __cplusplus
}
#endif

#endif
