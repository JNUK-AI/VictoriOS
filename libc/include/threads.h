#ifndef _VICTORIOS_THREADS_H
#define _VICTORIOS_THREADS_H

#include <pthread.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief `ISO` C11/C17 thread handle mapped to `pthread_t`.
typedef pthread_t thrd_t;
/// @brief `ISO` C11/C17 mutex handle mapped to `pthread_mutex_t`.
typedef pthread_mutex_t mtx_t;
/// @brief `ISO` C11/C17 condition variable handle mapped to `pthread_cond_t`.
typedef pthread_cond_t cnd_t;
/// @brief `ISO` C11/C17 thread-specific storage key mapped to `pthread_key_t`.
typedef pthread_key_t tss_t;
/// @brief `ISO` C11/C17 one-time initialization flag mapped to `pthread_once_t`.
typedef pthread_once_t once_flag;

/// @brief `ISO` C11/C17 thread start callback signature.
typedef int (*thrd_start_t)(void*);
/// @brief `ISO` C11/C17 thread-specific storage destructor signature.
typedef void (*tss_dtor_t)(void*);

/// @brief Static initializer for `once_flag`.
#define ONCE_FLAG_INIT PTHREAD_ONCE_INIT

/// @brief Return codes for `ISO` C11/C17 threading operations.
enum {
    /// @brief Operation succeeded.
    thrd_success = 0,
    /// @brief Timed wait expired.
    thrd_timedout = 1,
    /// @brief Resource is busy.
    thrd_busy = 2,
    /// @brief Unspecified threading error.
    thrd_error = 3,
    /// @brief Insufficient memory.
    thrd_nomem = 4
};

/// @brief Mutex type bit flags for `mtx_init`.
enum {
    /// @brief Non-recursive plain mutex.
    mtx_plain = 0,
    /// @brief Recursive mutex flag.
    mtx_recursive = 1,
    /// @brief Timed lock support flag.
    mtx_timed = 2
};

/// @brief Create a new thread executing `func(arg)`.
/// @param thr Output thread handle.
/// @param func Thread entry function.
/// @param arg User argument passed to `func`.
/// @return `thrd_success` or `thrd_error`.
int thrd_create(thrd_t* thr, thrd_start_t func, void* arg);
/// @brief Wait for thread `thr` to stop.
/// @param thr Target thread handle.
/// @param res Optional output receiving thread exit status.
/// @return `thrd_success` or `thrd_error`.
int thrd_join(thrd_t thr, int* res);
/// @brief Detach thread `thr`.
/// @param thr Target thread handle.
/// @return `thrd_success` or `thrd_error`.
int thrd_detach(thrd_t thr);
/// @brief Return the calling thread handle.
/// @return Current `thrd_t`.
thrd_t thrd_current(void);
/// @brief Compare two thread handles for equality.
/// @param lhs First handle.
/// @param rhs Second handle.
/// @return Non-zero when equal.
int thrd_equal(thrd_t lhs, thrd_t rhs);
/// @brief Yield execution to another runnable thread.
void thrd_yield(void);

/// @brief Initialize mutex `mtx` with `type`.
/// @param mtx Target mutex handle.
/// @param type Combination of `mtx_plain`, `mtx_recursive`, and `mtx_timed`.
/// @return `thrd_success` or `thrd_error`.
int mtx_init(mtx_t* mtx, int type);
/// @brief Lock mutex `mtx`.
/// @param mtx Target mutex handle.
/// @return `thrd_success` or `thrd_error`.
int mtx_lock(mtx_t* mtx);
/// @brief Unlock mutex `mtx`.
/// @param mtx Target mutex handle.
/// @return `thrd_success` or `thrd_error`.
int mtx_unlock(mtx_t* mtx);
/// @brief Destroy mutex `mtx`.
/// @param mtx Target mutex handle.
void mtx_destroy(mtx_t* mtx);

/// @brief Initialize condition variable `cond`.
/// @param cond Target condition variable.
/// @return `thrd_success` or `thrd_error`.
int cnd_init(cnd_t* cond);
/// @brief Wake one thread waiting on `cond`.
/// @param cond Target condition variable.
/// @return `thrd_success` or `thrd_error`.
int cnd_signal(cnd_t* cond);
/// @brief Wake all threads waiting on `cond`.
/// @param cond Target condition variable.
/// @return `thrd_success` or `thrd_error`.
int cnd_broadcast(cnd_t* cond);
/// @brief Atomically unlock `mtx` and wait on `cond`.
/// @param cond Target condition variable.
/// @param mtx Locked mutex.
/// @return `thrd_success` or `thrd_error`.
int cnd_wait(cnd_t* cond, mtx_t* mtx);
/// @brief Destroy condition variable `cond`.
/// @param cond Target condition variable.
void cnd_destroy(cnd_t* cond);

/// @brief Invoke `func` exactly once for `flag`.
/// @param flag One-time initialization state.
/// @param func Callback executed once.
void call_once(once_flag* flag, void (*func)(void));

#ifdef __cplusplus
}
#endif

#endif
