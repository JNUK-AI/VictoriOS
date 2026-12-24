#ifndef _VICTORIOS_SEMAPHORE_H
#define _VICTORIOS_SEMAPHORE_H

#include <fcntl.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Error sentinel returned by `sem_open` on failure.
#define SEM_FAILED ((sem_t*)0)

/// @brief Maximum value of a named semaphore (`SEM_VALUE_MAX`).
#define SEM_VALUE_MAX 32767

/// @brief Counting semaphore matching `victorios::libc::SemState` plus a named handle.
typedef struct {
    /// @brief Current available semaphore permit count.
    int count;
    /// @brief Active waiter count sleeping on `count`.
    int waiters;
    /// @brief Named semaphore handle in `posix.elf`, or `-1` for unnamed semaphores.
    int namedId;
    /// @brief Shared page mapped for named semaphores, or `NULL` for unnamed ones.
    void* sharedMap;
} sem_t;

/// @brief Initialise unnamed semaphore `sem` with initial `value`.
/// @param sem Semaphore pointer.
/// @param pshared Process sharing flag (`0` for thread-shared).
/// @param value Initial non-negative permit count.
/// @return Zero on success, or `-1` with `errno = EINVAL`.
int sem_init(sem_t* sem, int pshared, unsigned int value);

/// @brief Destroy unnamed semaphore `sem`.
/// @param sem Semaphore pointer.
/// @return Zero on success, or `-1` on error.
int sem_destroy(sem_t* sem);

/// @brief Decrement `sem`, blocking until a permit is available.
/// @param sem Semaphore pointer.
/// @return Zero on success, or `-1` on error.
int sem_wait(sem_t* sem);

/// @brief Decrement `sem` without blocking when a permit is available.
/// @param sem Semaphore pointer.
/// @return Zero on success, or `-1` with `errno = EAGAIN`.
int sem_trywait(sem_t* sem);

/// @brief Decrement `sem`, blocking until `abs_timeout` expires.
/// @param sem Semaphore pointer.
/// @param abs_timeout Absolute `CLOCK_REALTIME` deadline.
/// @return Zero on success, or `-1` with `errno = ETIMEDOUT`.
int sem_timedwait(sem_t* sem, const struct timespec* abs_timeout);

/// @brief Decrement `sem`, blocking until `abs_timeout` on `clock_id` expires.
/// @param sem Semaphore pointer.
/// @param clock_id Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abs_timeout Absolute timeout deadline.
/// @return Zero on success, or `-1` with `errno` set.
int sem_clockwait(sem_t* sem, clockid_t clock_id, const struct timespec* abs_timeout);

/// @brief Increment `sem` and wake one waiting thread when present.
/// @param sem Semaphore pointer.
/// @return Zero on success, or `-1` on error.
int sem_post(sem_t* sem);

/// @brief Read current permit count of `sem` into `sval`.
/// @param sem Semaphore pointer.
/// @param sval Output integer pointer.
/// @return Zero on success, or `-1` with `errno = EINVAL`.
int sem_getvalue(sem_t* sem, int* sval);

/// @brief Open or create a named semaphore backed by `posix.elf`.
/// @param name Semaphore name beginning with '/'.
/// @param oflag Open flags (`O_CREAT`, `O_EXCL`).
/// @param mode Creation permission bits (used with `O_CREAT`).
/// @param value Initial permit count (used with `O_CREAT`).
/// @return Pointer to a static-allocated `sem_t`, or `SEM_FAILED` on error.
sem_t* sem_open(const char* name, int oflag, ...);

/// @brief Close a named semaphore handle without removing the name.
/// @param sem Semaphore pointer from `sem_open`.
/// @return Zero on success, or `-1`.
int sem_close(sem_t* sem);

/// @brief Remove a named semaphore from the namespace.
/// @param name Semaphore name.
/// @return Zero on success, or `-1`.
int sem_unlink(const char* name);

#ifdef __cplusplus
}
#endif

#endif
