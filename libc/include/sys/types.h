#ifndef _VICTORIOS_SYS_TYPES_H
#define _VICTORIOS_SYS_TYPES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Signed byte count or error return type.
typedef long ssize_t;
/// @brief Signed file offset type.
typedef long off_t;
/// @brief Process identifier type.
typedef int pid_t;
/// @brief User identifier type.
typedef unsigned int uid_t;
/// @brief Group identifier type.
typedef unsigned int gid_t;
/// @brief File mode and permission bits type.
typedef unsigned int mode_t;
/// @brief Device identifier type.
typedef unsigned long dev_t;
/// @brief File serial inode number type.
typedef unsigned long ino_t;
/// @brief Hard link count type.
typedef unsigned long nlink_t;
/// @brief Preferred filesystem block size type.
typedef long blksize_t;
/// @brief Allocated 512-byte block count type.
typedef long blkcnt_t;
/// @brief Seconds since the POSIX epoch.
typedef long time_t;
/// @brief Microseconds field type.
typedef long suseconds_t;
/// @brief Process clock tick count type.
typedef long clock_t;
/// @brief Clock identifier type.
typedef int clockid_t;

/// @brief Generic identifier type for users, groups, and processes.
typedef unsigned int id_t;
/// @brief System V Inter-Process Communication (`IPC`) key type.
typedef int key_t;
/// @brief Timer identifier type.
typedef void* timer_t;
/// @brief Filesystem block count type.
typedef unsigned long fsblkcnt_t;
/// @brief Filesystem file count type.
typedef unsigned long fsfilcnt_t;
/// @brief Microsecond interval count type.
typedef unsigned int useconds_t;

/// @brief Opaque thread handle referencing a `ThreadControlBlock`.
typedef uintptr_t pthread_t;

/// @brief Thread creation attributes object.
typedef struct {
    /// @brief Detach state (`PTHREAD_CREATE_JOINABLE` or `PTHREAD_CREATE_DETACHED`).
    int detachstate;
    /// @brief Requested stack size in bytes (`0` uses default `256 kB`).
    size_t stacksize;
    /// @brief Optional caller-supplied stack base pointer.
    void* stackaddr;
    /// @brief Contention scope (`PTHREAD_SCOPE_SYSTEM` or `PTHREAD_SCOPE_PROCESS`).
    int scope;
    /// @brief Scheduling inheritance (`PTHREAD_INHERIT_SCHED` or `PTHREAD_EXPLICIT_INHERIT`).
    int inheritsched;
    /// @brief Scheduling policy for explicit inheritance (`SCHED_*`).
    int schedpolicy;
    /// @brief Scheduling priority for explicit inheritance.
    int sched_priority;
    /// @brief Guard area size in bytes at the stack top.
    size_t guardsize;
} pthread_attr_t;

/// @brief Mutex attribute object.
typedef struct {
    /// @brief Mutex behaviour type (`PTHREAD_MUTEX_*`).
    int type;
    /// @brief Sharing scope (`PTHREAD_PROCESS_PRIVATE` or `PTHREAD_PROCESS_SHARED`).
    int pshared;
    /// @brief Robust attribute (`PTHREAD_MUTEX_STALLED` or `PTHREAD_MUTEX_ROBUST`).
    int robust;
    /// @brief Priority protocol (`PTHREAD_PRIO_NONE`, `PTHREAD_PRIO_INHERIT`, `PTHREAD_PRIO_PROTECT`).
    int protocol;
} pthread_mutexattr_t;

/// @brief Mutual exclusion lock matching `victorios::libc::MutexState`.
typedef struct {
    /// @brief Atomic lock state word (`0` unlocked, `1` locked, `2` contended).
    int state;
    /// @brief Mutex behaviour mode (`PTHREAD_MUTEX_*`).
    int type;
    /// @brief Current owner thread identifier.
    uint64_t owner;
    /// @brief Nested lock recursion depth.
    uint32_t recursion;
    /// @brief Robust attribute (`PTHREAD_MUTEX_STALLED` or `PTHREAD_MUTEX_ROBUST`).
    int robust;
    /// @brief Non-zero when the last owner died while holding a robust mutex.
    int ownerDead;
} pthread_mutex_t;

/// @brief Condition variable attribute object.
typedef struct {
    /// @brief Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
    clockid_t clock_id;
    /// @brief Sharing scope (`PTHREAD_PROCESS_PRIVATE` or `PTHREAD_PROCESS_SHARED`).
    int pshared;
} pthread_condattr_t;

/// @brief Condition variable matching `victorios::libc::CondState`.
typedef struct {
    /// @brief Monotonic wakeup sequence counter.
    int seq;
    /// @brief Target clock identifier.
    clockid_t clock_id;
} pthread_cond_t;

/// @brief Read-write lock attribute object.
typedef struct {
    /// @brief Sharing scope (`PTHREAD_PROCESS_PRIVATE` or `PTHREAD_PROCESS_SHARED`).
    int pshared;
    /// @brief Non-portable rwlock kind (`PTHREAD_RWLOCK_*_NP`, glibc extension).
    int kind_np;
} pthread_rwlockattr_t;

/// @brief Read-write lock matching `victorios::libc::RwLockState`.
typedef struct {
    /// @brief Reader count or `-1` for active writer.
    int state;
    /// @brief Active writer thread identifier.
    uint64_t writer_owner;
    /// @brief Futex wait word incremented on unlock.
    int wait_word;
} pthread_rwlock_t;

/// @brief Barrier attribute object.
typedef struct {
    /// @brief Sharing scope (`PTHREAD_PROCESS_PRIVATE` or `PTHREAD_PROCESS_SHARED`).
    int pshared;
} pthread_barrierattr_t;

/// @brief Thread synchronisation barrier matching `victorios::libc::BarrierState`.
typedef struct {
    /// @brief Target thread count per barrier generation.
    unsigned int count;
    /// @brief Current waiting thread count.
    unsigned int arrived;
    /// @brief Monotonic generation counter.
    int generation;
    /// @brief Internal spinlock word.
    int lock_word;
} pthread_barrier_t;

/// @brief Lightweight atomic spinlock matching `victorios::libc::SpinState`.
typedef struct {
    /// @brief Atomic lock flag (`0` unlocked, `1` locked).
    int locked;
} pthread_spinlock_t;

/// @brief One-time initialisation control word (`0` = not yet run).
typedef int pthread_once_t;

/// @brief Thread-Specific Data (`TSD`) key index type.
typedef unsigned int pthread_key_t;

#ifdef __cplusplus
}
#endif

#endif
