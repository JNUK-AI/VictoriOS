#ifndef _VICTORIOS_PTHREAD_H
#define _VICTORIOS_PTHREAD_H

#include <sched.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Joinable thread detach-state attribute value.
#define PTHREAD_CREATE_JOINABLE 0
/// @brief Detached thread detach-state attribute value.
#define PTHREAD_CREATE_DETACHED 1

/// @brief Standard non-recursive mutex type.
#define PTHREAD_MUTEX_NORMAL 0
/// @brief Recursive mutex type allowing nested owner locks.
#define PTHREAD_MUTEX_RECURSIVE 1
/// @brief Error-checking mutex type reporting deadlock and permission errors.
#define PTHREAD_MUTEX_ERRORCHECK 2
/// @brief Default mutex type alias for `PTHREAD_MUTEX_NORMAL`.
#define PTHREAD_MUTEX_DEFAULT PTHREAD_MUTEX_NORMAL
/// @brief Stalled robust mutex type.
#define PTHREAD_MUTEX_STALLED 3
/// @brief Robust mutex type.
#define PTHREAD_MUTEX_ROBUST 4
/// @brief `pthread_mutex_*` status: owner died, lock not recovered.
#define PTHREAD_MUTEX_NOTRECOVERABLE 5
/// @brief `pthread_mutex_*` status: owner died, lock recovered.
#define PTHREAD_MUTEX_OWNERDEAD 6

/// @brief Process-private synchronisation scope attribute value.
#define PTHREAD_PROCESS_PRIVATE 0
/// @brief No priority inheritance protocol.
#define PTHREAD_PRIO_NONE 0
/// @brief Priority inheritance protocol.
#define PTHREAD_PRIO_INHERIT 1
/// @brief Priority protection protocol.
#define PTHREAD_PRIO_PROTECT 2
/// @brief Process-shared synchronisation scope attribute value.
#define PTHREAD_PROCESS_SHARED 1

/// @brief System-wide contention scope attribute value.
#define PTHREAD_SCOPE_SYSTEM 0
/// @brief Process-wide contention scope attribute value.
#define PTHREAD_SCOPE_PROCESS 1
/// @brief Inherit scheduling attributes from the creating thread.
#define PTHREAD_INHERIT_SCHED 0
/// @brief Use scheduling attributes stored in the attribute object.
#define PTHREAD_EXPLICIT_SCHED 1
/// @brief Legacy alias for `PTHREAD_EXPLICIT_SCHED`.
#define PTHREAD_EXPLICIT_INHERIT PTHREAD_EXPLICIT_SCHED

/// @brief Return code delivered to one designated thread on barrier release.
#define PTHREAD_BARRIER_SERIAL_THREAD (-1)
/// @brief Exit pointer sentinel returned by a cancelled thread.
#define PTHREAD_CANCELED ((void*)(intptr_t)-1)

/// @brief Enable thread cancellation requests.
#define PTHREAD_CANCEL_ENABLE 0
/// @brief Disable thread cancellation requests.
#define PTHREAD_CANCEL_DISABLE 1
/// @brief Defer thread cancellation until the next cancellation point.
#define PTHREAD_CANCEL_DEFERRED 0
/// @brief Deliver thread cancellation asynchronously.
#define PTHREAD_CANCEL_ASYNCHRONOUS 1

/// @brief Maximum number of Thread-Specific Data (`TSD`) keys per process.
#define PTHREAD_KEYS_MAX 64
/// @brief Maximum `TSD` destructor pass count at thread exit.
#define PTHREAD_DESTRUCTOR_ITERATIONS 4
/// @brief Minimum user thread stack byte size.
#define PTHREAD_STACK_MIN 16384

/// @brief Static initialiser for `pthread_mutex_t`.
#define PTHREAD_MUTEX_INITIALIZER { 0, 0, 0ULL, 0U, 0, 0 }
/// @brief Static initialiser for `pthread_cond_t`.
#define PTHREAD_COND_INITIALIZER { 0, 0 }
/// @brief Static initialiser for `pthread_rwlock_t`.
#define PTHREAD_RWLOCK_INITIALIZER { 0, 0ULL, 0 }
/// @brief Non-portable rwlock kind: prefer readers (glibc `_NP` extension).
#define PTHREAD_RWLOCK_PREFER_READER_NP 0
/// @brief Non-portable rwlock kind: prefer writers (glibc `_NP` extension).
#define PTHREAD_RWLOCK_PREFER_WRITER_NP 1
/// @brief Non-portable rwlock kind: prefer non-recursive writers (glibc `_NP` extension).
#define PTHREAD_RWLOCK_PREFER_WRITER_NONRECURSIVE_NP 2
/// @brief Non-portable rwlock kind: default (glibc `_NP` extension).
#define PTHREAD_RWLOCK_DEFAULT_NP PTHREAD_RWLOCK_PREFER_READER_NP
/// @brief Static initialiser for `pthread_once_t`.
#define PTHREAD_ONCE_INIT 0

/// @brief Registered thread cancellation cleanup handler node.
struct _pthread_cleanup_node {
    /// @brief Cleanup routine function pointer.
    void (*routine)(void*);
    /// @brief Opaque argument forwarded to `routine`.
    void* arg;
    /// @brief Next outer cleanup handler in the stack.
    struct _pthread_cleanup_node* next;
};

/// @brief Push a thread cancellation cleanup handler onto the current thread stack.
#define pthread_cleanup_push(fn, a)                                                                                    \
    do {                                                                                                               \
        struct _pthread_cleanup_node _pcn = { (fn), (a), __victorios_cleanup_top() };                                  \
        __victorios_cleanup_push(&_pcn);

/// @brief Pop and optionally execute the top thread cancellation cleanup handler.
#define pthread_cleanup_pop(execute)                                                                                   \
    __victorios_cleanup_pop((execute));                                                                                \
    }                                                                                                                  \
    while (0)

/// @brief Return the top cleanup node pointer for the calling thread.
/// @return Top cleanup node, or `NULL`.
struct _pthread_cleanup_node* __victorios_cleanup_top(void);
/// @brief Push cleanup node `node` onto the calling thread stack.
/// @param node Cleanup node pointer.
void __victorios_cleanup_push(struct _pthread_cleanup_node* node);
/// @brief Pop and optionally run the top cleanup node.
/// @param execute Non-zero to run `routine(arg)` before popping.
void __victorios_cleanup_pop(int execute);

/// @brief Create a new thread running `start_routine(arg)`.
/// @param thread Output thread handle.
/// @param attr Optional thread attributes, or `NULL`.
/// @param start_routine Thread entry function.
/// @param arg Opaque user argument.
/// @return Zero on success, or positive error number.
int pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start_routine)(void*), void* arg);
/// @brief End the calling thread with result `retval`.
/// @param retval Exit value returned to `pthread_join`.
void pthread_exit(void* retval) __attribute__((noreturn));
/// @brief Wait for `thread` to end and store its exit value in `retval`.
/// @param thread Target thread handle.
/// @param retval Optional output pointer receiving thread exit value.
/// @return Zero on success, or positive error number.
int pthread_join(pthread_t thread, void** retval);
/// @brief Mark `thread` as detached so its resources reclaim automatically.
/// @param thread Target thread handle.
/// @return Zero on success, or positive error number.
int pthread_detach(pthread_t thread);
/// @brief Return the handle of the calling thread.
/// @return Calling thread `pthread_t` handle.
pthread_t pthread_self(void);
/// @brief Compare two thread handles for equality.
/// @param t1 First thread handle.
/// @param t2 Second thread handle.
/// @return Non-zero when equal, or `0` when different.
int pthread_equal(pthread_t t1, pthread_t t2);

/// @brief Initialise thread attributes `attr` with defaults.
/// @param attr Attribute object pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_init(pthread_attr_t* attr);
/// @brief Destroy thread attributes object `attr`.
/// @param attr Attribute object pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_destroy(pthread_attr_t* attr);
/// @brief Set detach state on `attr`.
/// @param attr Attribute object pointer.
/// @param detachstate `PTHREAD_CREATE_JOINABLE` or `PTHREAD_CREATE_DETACHED`.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_setdetachstate(pthread_attr_t* attr, int detachstate);
/// @brief Read detach state from `attr`.
/// @param attr Attribute object pointer.
/// @param detachstate Output detach state pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_getdetachstate(const pthread_attr_t* attr, int* detachstate);
/// @brief Set contention scope on `attr`.
/// @param attr Attribute object pointer.
/// @param scope `PTHREAD_SCOPE_SYSTEM` or `PTHREAD_SCOPE_PROCESS`.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_setscope(pthread_attr_t* attr, int scope);
/// @brief Read contention scope from `attr`.
/// @param attr Attribute object pointer.
/// @param scope Output scope pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_getscope(const pthread_attr_t* attr, int* scope);
/// @brief Set scheduling inheritance on `attr`.
/// @param attr Attribute object pointer.
/// @param inherit `PTHREAD_INHERIT_SCHED` or `PTHREAD_EXPLICIT_INHERIT`.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_setinheritsched(pthread_attr_t* attr, int inherit);
/// @brief Read scheduling inheritance from `attr`.
/// @param attr Attribute object pointer.
/// @param inherit Output inherit pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_getinheritsched(const pthread_attr_t* attr, int* inherit);
/// @brief Set scheduling policy on `attr`.
/// @param attr Attribute object pointer.
/// @param policy `SCHED_*` policy constant.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_setschedpolicy(pthread_attr_t* attr, int policy);
/// @brief Read scheduling policy from `attr`.
/// @param attr Attribute object pointer.
/// @param policy Output policy pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_getschedpolicy(const pthread_attr_t* attr, int* policy);
/// @brief Set stack size on `attr`.
/// @param attr Attribute object pointer.
/// @param stacksize Requested stack byte size.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_setstacksize(pthread_attr_t* attr, size_t stacksize);
/// @brief Read stack size from `attr`.
/// @param attr Attribute object pointer.
/// @param stacksize Output stack byte size pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_getstacksize(const pthread_attr_t* attr, size_t* stacksize);
/// @brief Set explicit stack address and size on `attr`.
/// @param attr Attribute object pointer.
/// @param stackaddr Caller-allocated stack base address.
/// @param stacksize Stack byte size.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_setstack(pthread_attr_t* attr, void* stackaddr, size_t stacksize);
/// @brief Read stack address and size from `attr`.
/// @param attr Attribute object pointer.
/// @param stackaddr Output stack base pointer.
/// @param stacksize Output stack byte size pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_getstack(const pthread_attr_t* attr, void** stackaddr, size_t* stacksize);

/// @brief Initialise mutex `mutex` with optional attributes `attr`.
/// @param mutex Mutex object pointer.
/// @param attr Optional mutex attributes, or `NULL`.
/// @return Zero on success, or positive error number.
int pthread_mutex_init(pthread_mutex_t* mutex, const pthread_mutexattr_t* attr);
/// @brief Destroy mutex `mutex`.
/// @param mutex Mutex object pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_mutex_destroy(pthread_mutex_t* mutex);
/// @brief Acquire `mutex`, blocking until available.
/// @param mutex Mutex object pointer.
/// @return Zero on success, or positive error number.
int pthread_mutex_lock(pthread_mutex_t* mutex);
/// @brief Try acquiring `mutex` without blocking.
/// @param mutex Mutex object pointer.
/// @return Zero on success, or `EBUSY`.
int pthread_mutex_trylock(pthread_mutex_t* mutex);
/// @brief Acquire `mutex` before absolute `CLOCK_REALTIME` deadline `abstime`.
/// @param mutex Mutex object pointer.
/// @param abstime Absolute timeout deadline.
/// @return Zero on success, or `ETIMEDOUT`.
int pthread_mutex_timedlock(pthread_mutex_t* mutex, const struct timespec* abstime);
/// @brief Acquire `mutex` before `abstime` measured on `clock_id`.
/// @param mutex Mutex object pointer.
/// @param clock_id Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abstime Absolute timeout deadline.
/// @return Zero on success, `EINVAL`, or `ETIMEDOUT`.
int pthread_mutex_clocklock(pthread_mutex_t* mutex, clockid_t clock_id, const struct timespec* abstime);
/// @brief Release `mutex`.
/// @param mutex Mutex object pointer.
/// @return Zero on success, or positive error number.
int pthread_mutex_unlock(pthread_mutex_t* mutex);
/// @brief Initialise mutex attributes `attr`.
/// @param attr Mutex attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_init(pthread_mutexattr_t* attr);
/// @brief Destroy mutex attributes `attr`.
/// @param attr Mutex attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_destroy(pthread_mutexattr_t* attr);
/// @brief Set mutex type on `attr`.
/// @param attr Mutex attributes pointer.
/// @param type `PTHREAD_MUTEX_*` type constant.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_settype(pthread_mutexattr_t* attr, int type);
/// @brief Read mutex type from `attr`.
/// @param attr Mutex attributes pointer.
/// @param type Output mutex type pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_gettype(const pthread_mutexattr_t* attr, int* type);
/// @brief Set the priority protocol of a mutex attribute object.
/// @param attr Attribute object.
/// @param protocol `PTHREAD_PRIO_NONE`, `PTHREAD_PRIO_INHERIT`, or `PTHREAD_PRIO_PROTECT`.
/// @return Zero on success, or an error number.
int pthread_mutexattr_setprotocol(pthread_mutexattr_t* attr, int protocol);
/// @brief Get the priority protocol of a mutex attribute object.
/// @param attr Attribute object.
/// @param protocol Output protocol.
/// @return Zero on success, or an error number.
int pthread_mutexattr_getprotocol(const pthread_mutexattr_t* attr, int* protocol);
/// @brief Set sharing scope on `attr`.
/// @param attr Mutex attributes pointer.
/// @param pshared `PTHREAD_PROCESS_PRIVATE` or `PTHREAD_PROCESS_SHARED`.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_setpshared(pthread_mutexattr_t* attr, int pshared);
/// @brief Mark a robust mutex consistent after owner death.
/// @param mutex Mutex object.
/// @return Zero on success, or an error number.
int pthread_mutex_consistent(pthread_mutex_t* mutex);
/// @brief Get the process-shared attribute of a condition attribute object.
/// @param attr Attribute object.
/// @param pshared Output process-shared flag.
/// @return Zero on success, or an error number.
int pthread_condattr_getpshared(const pthread_condattr_t* attr, int* pshared);
/// @brief Read sharing scope from `attr`.
/// @param attr Mutex attributes pointer.
/// @param pshared Output scope pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_getpshared(const pthread_mutexattr_t* attr, int* pshared);

/// @brief Initialise condition variable `cond` with optional `attr`.
/// @param cond Condition variable pointer.
/// @param attr Optional condition attributes, or `NULL`.
/// @return Zero on success, or `EINVAL`.
int pthread_cond_init(pthread_cond_t* cond, const pthread_condattr_t* attr);
/// @brief Destroy condition variable `cond`.
/// @param cond Condition variable pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_cond_destroy(pthread_cond_t* cond);
/// @brief Atomically unlock `mutex` and wait for `cond` notification.
/// @param cond Condition variable pointer.
/// @param mutex Locked mutex pointer.
/// @return Zero on success, or positive error number.
int pthread_cond_wait(pthread_cond_t* cond, pthread_mutex_t* mutex);
/// @brief Wait on `cond` until absolute deadline `abstime`.
/// @param cond Condition variable pointer.
/// @param mutex Locked mutex pointer.
/// @param abstime Absolute timeout deadline.
/// @return Zero on wakeup, or `ETIMEDOUT`.
int pthread_cond_timedwait(pthread_cond_t* cond, pthread_mutex_t* mutex, const struct timespec* abstime);
/// @brief Wait on `cond` before `abstime` measured on `clock_id`.
/// @param cond Condition variable pointer.
/// @param mutex Locked mutex pointer.
/// @param clock_id Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abstime Absolute timeout deadline.
/// @return Zero on success, `EINVAL`, or `ETIMEDOUT`.
int pthread_cond_clockwait(
    pthread_cond_t* cond, pthread_mutex_t* mutex, clockid_t clock_id, const struct timespec* abstime);
/// @brief Wake one thread waiting on `cond`.
/// @param cond Condition variable pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_cond_signal(pthread_cond_t* cond);
/// @brief Wake all threads waiting on `cond`.
/// @param cond Condition variable pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_cond_broadcast(pthread_cond_t* cond);
/// @brief Initialise condition variable attributes `attr`.
/// @param attr Attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_condattr_init(pthread_condattr_t* attr);
/// @brief Destroy condition variable attributes `attr`.
/// @param attr Attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_condattr_destroy(pthread_condattr_t* attr);
/// @brief Set clock source on `attr`.
/// @param attr Attributes pointer.
/// @param clock_id `CLOCK_REALTIME` or `CLOCK_MONOTONIC`.
/// @return Zero on success, or `EINVAL`.
int pthread_condattr_setclock(pthread_condattr_t* attr, clockid_t clock_id);
/// @brief Read clock source from `attr`.
/// @param attr Attributes pointer.
/// @param clock_id Output clock identifier pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_condattr_getclock(const pthread_condattr_t* attr, clockid_t* clock_id);
/// @brief Set sharing scope on `attr`.
/// @param attr Attributes pointer.
/// @param pshared Sharing scope constant.
/// @return Zero on success, or `EINVAL`.
int pthread_condattr_setpshared(pthread_condattr_t* attr, int pshared);

/// @brief Initialise read-write lock `rwlock`.
/// @param rwlock Read-write lock pointer.
/// @param attr Optional attributes, or `NULL`.
/// @return Zero on success, or `EINVAL`.
int pthread_rwlock_init(pthread_rwlock_t* rwlock, const pthread_rwlockattr_t* attr);
/// @brief Destroy read-write lock `rwlock`.
/// @param rwlock Read-write lock pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_rwlock_destroy(pthread_rwlock_t* rwlock);
/// @brief Acquire shared read lock on `rwlock`.
/// @param rwlock Read-write lock pointer.
/// @return Zero on success, or positive error number.
int pthread_rwlock_rdlock(pthread_rwlock_t* rwlock);
/// @brief Try acquiring shared read lock without blocking.
/// @param rwlock Read-write lock pointer.
/// @return Zero on success, or `EBUSY`.
int pthread_rwlock_tryrdlock(pthread_rwlock_t* rwlock);
/// @brief Acquire shared read lock before absolute deadline `abstime`.
/// @param rwlock Read-write lock pointer.
/// @param abstime Absolute timeout deadline.
/// @return Zero on success, or `ETIMEDOUT`.
int pthread_rwlock_timedrdlock(pthread_rwlock_t* rwlock, const struct timespec* abstime);
/// @brief Acquire read lock on `rwlock` before `abstime` measured on `clock_id`.
/// @param rwlock Read-write lock pointer.
/// @param clock_id Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abstime Absolute timeout deadline.
/// @return Zero on success, `EINVAL`, or `ETIMEDOUT`.
int pthread_rwlock_clockrdlock(pthread_rwlock_t* rwlock, clockid_t clock_id, const struct timespec* abstime);
/// @brief Acquire exclusive write lock on `rwlock`.
/// @param rwlock Read-write lock pointer.
/// @return Zero on success, or positive error number.
int pthread_rwlock_wrlock(pthread_rwlock_t* rwlock);
/// @brief Try acquiring exclusive write lock without blocking.
/// @param rwlock Read-write lock pointer.
/// @return Zero on success, or `EBUSY`.
int pthread_rwlock_trywrlock(pthread_rwlock_t* rwlock);
/// @brief Acquire exclusive write lock before absolute deadline `abstime`.
/// @param rwlock Read-write lock pointer.
/// @param abstime Absolute timeout deadline.
/// @return Zero on success, or `ETIMEDOUT`.
int pthread_rwlock_timedwrlock(pthread_rwlock_t* rwlock, const struct timespec* abstime);
/// @brief Acquire write lock on `rwlock` before `abstime` measured on `clock_id`.
/// @param rwlock Read-write lock pointer.
/// @param clock_id Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abstime Absolute timeout deadline.
/// @return Zero on success, `EINVAL`, or `ETIMEDOUT`.
int pthread_rwlock_clockwrlock(pthread_rwlock_t* rwlock, clockid_t clock_id, const struct timespec* abstime);
/// @brief Release shared or exclusive hold on `rwlock`.
/// @param rwlock Read-write lock pointer.
/// @return Zero on success, or `EPERM`.
int pthread_rwlock_unlock(pthread_rwlock_t* rwlock);
/// @brief Initialise read-write lock attributes `attr`.
/// @param attr Attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_rwlockattr_init(pthread_rwlockattr_t* attr);
/// @brief Destroy read-write lock attributes `attr`.
/// @param attr Attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_rwlockattr_destroy(pthread_rwlockattr_t* attr);

/// @brief Initialise barrier `barrier` for `count` threads.
/// @param barrier Barrier pointer.
/// @param attr Optional attributes, or `NULL`.
/// @param count Non-zero participant count.
/// @return Zero on success, or `EINVAL`.
int pthread_barrier_init(pthread_barrier_t* barrier, const pthread_barrierattr_t* attr, unsigned int count);
/// @brief Destroy barrier `barrier`.
/// @param barrier Barrier pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_barrier_destroy(pthread_barrier_t* barrier);
/// @brief Wait at `barrier` until all participants arrive.
/// @param barrier Barrier pointer.
/// @return `PTHREAD_BARRIER_SERIAL_THREAD` or `0` on success, or `EINVAL`.
int pthread_barrier_wait(pthread_barrier_t* barrier);
/// @brief Initialise barrier attributes `attr`.
/// @param attr Attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_barrierattr_init(pthread_barrierattr_t* attr);
/// @brief Destroy barrier attributes `attr`.
/// @param attr Attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_barrierattr_destroy(pthread_barrierattr_t* attr);

/// @brief Initialise spinlock `lock`.
/// @param lock Spinlock pointer.
/// @param pshared Sharing scope constant.
/// @return Zero on success, or `EINVAL`.
int pthread_spin_init(pthread_spinlock_t* lock, int pshared);
/// @brief Destroy spinlock `lock`.
/// @param lock Spinlock pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_spin_destroy(pthread_spinlock_t* lock);
/// @brief Spin until `lock` is acquired.
/// @param lock Spinlock pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_spin_lock(pthread_spinlock_t* lock);
/// @brief Try acquiring `lock` once without spinning.
/// @param lock Spinlock pointer.
/// @return Zero on success, or `EBUSY`.
int pthread_spin_trylock(pthread_spinlock_t* lock);
/// @brief Release spinlock `lock`.
/// @param lock Spinlock pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_spin_unlock(pthread_spinlock_t* lock);

/// @brief Execute `init_routine` once using `once_control`.
/// @param once_control Control variable pointer.
/// @param init_routine One-time initialisation callback.
/// @return Zero on success, or `EINVAL`.
int pthread_once(pthread_once_t* once_control, void (*init_routine)(void));
/// @brief Allocate a `TSD` key with optional destructor.
/// @param key Output key pointer.
/// @param destructor Optional value destructor callback, or `NULL`.
/// @return Zero on success, `EAGAIN`, or `EINVAL`.
int pthread_key_create(pthread_key_t* key, void (*destructor)(void*));
/// @brief Release `TSD` key `key`.
/// @param key Key to delete.
/// @return Zero on success, or `EINVAL`.
int pthread_key_delete(pthread_key_t key);
/// @brief Read current thread value associated with `key`.
/// @param key Target `TSD` key.
/// @return Stored pointer value, or `NULL`.
void* pthread_getspecific(pthread_key_t key);
/// @brief Store `value` for `key` in the calling thread.
/// @param key Target `TSD` key.
/// @param value Pointer value to store.
/// @return Zero on success, or `EINVAL`.
int pthread_setspecific(pthread_key_t key, const void* value);

/// @brief Register callbacks invoked around `fork()`.
/// @param prepare Callback before `fork`, or `NULL`.
/// @param parent Callback in parent after `fork`, or `NULL`.
/// @param child Callback in child after `fork`, or `NULL`.
/// @return Zero on success, or `ENOMEM`.
int pthread_atfork(void (*prepare)(void), void (*parent)(void), void (*child)(void));
/// @brief Examine or modify the calling thread blocked signal mask.
/// @param how `SIG_BLOCK`, `SIG_UNBLOCK`, or `SIG_SETMASK`.
/// @param set New signal set, or `NULL`.
/// @param oldset Output previous signal set, or `NULL`.
/// @return Zero on success, or positive error number.
int pthread_sigmask(int how, const sigset_t* set, sigset_t* oldset);
/// @brief Send signal `sig` to `thread`.
/// @param thread Target thread handle.
/// @param sig Signal number (`0` to validate).
/// @return Zero on success, or positive error number.
int pthread_kill(pthread_t thread, int sig);
/// @brief Request cancellation of `thread`.
/// @param thread Target thread handle.
/// @return Zero on success, or positive error number.
int pthread_cancel(pthread_t thread);
/// @brief Set cancellation enable state for the calling thread.
/// @param state `PTHREAD_CANCEL_ENABLE` or `PTHREAD_CANCEL_DISABLE`.
/// @param oldstate Optional output previous state pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_setcancelstate(int state, int* oldstate);
/// @brief Set cancellation type for the calling thread.
/// @param type `PTHREAD_CANCEL_DEFERRED` or `PTHREAD_CANCEL_ASYNCHRONOUS`.
/// @param oldtype Optional output previous type pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_setcanceltype(int type, int* oldtype);
/// @brief Test for a pending cancellation request on the calling thread.
void pthread_testcancel(void);

/// @brief Get the guard size attribute.
/// @param attr Attribute object.
/// @param guardsize Output guard size in bytes.
/// @return Zero on success, or an error number.
int pthread_attr_getguardsize(const pthread_attr_t* attr, size_t* guardsize);
/// @brief Set the guard size attribute.
/// @param attr Attribute object.
/// @param guardsize Guard size in bytes.
/// @return Zero on success, or an error number.
int pthread_attr_setguardsize(pthread_attr_t* attr, size_t guardsize);
/// @brief Get the scheduling parameter attribute.
/// @param attr Attribute object.
/// @param param Output scheduling parameters.
/// @return Zero on success, or an error number.
int pthread_attr_getschedparam(const pthread_attr_t* attr, struct sched_param* param);
/// @brief Set the scheduling parameter attribute.
/// @param attr Attribute object.
/// @param param Scheduling parameters.
/// @return Zero on success, or an error number.
int pthread_attr_setschedparam(pthread_attr_t* attr, const struct sched_param* param);
/// @brief Get the process-shared attribute of a barrier attribute object.
/// @param attr Attribute object.
/// @param pshared Output process-shared flag.
/// @return Zero on success, or an error number.
int pthread_barrierattr_getpshared(const pthread_barrierattr_t* attr, int* pshared);
/// @brief Set the process-shared attribute of a barrier attribute object.
/// @param attr Attribute object.
/// @param pshared Process-shared flag.
/// @return Zero on success, or an error number.
int pthread_barrierattr_setpshared(pthread_barrierattr_t* attr, int pshared);
/// @brief Get the process-shared attribute of a condition attribute object.
/// @param attr Attribute object.
/// @param pshared Output process-shared flag.
/// @return Zero on success, or an error number.
int pthread_condattr_getpshared(const pthread_condattr_t* attr, int* pshared);
/// @brief Get the robust attribute of a mutex attribute object.
/// @param attr Attribute object.
/// @param robust Output robust flag.
/// @return Zero on success, or an error number.
int pthread_mutexattr_getrobust(const pthread_mutexattr_t* attr, int* robust);
/// @brief Set the robust attribute of a mutex attribute object.
/// @param attr Attribute object.
/// @param robust Robust flag.
/// @return Zero on success, or an error number.
int pthread_mutexattr_setrobust(pthread_mutexattr_t* attr, int robust);
/// @brief Get the process-shared attribute of a rwlock attribute object.
/// @param attr Attribute object.
/// @param pshared Output process-shared flag.
/// @return Zero on success, or an error number.
int pthread_rwlockattr_getpshared(const pthread_rwlockattr_t* attr, int* pshared);
/// @brief Set the process-shared attribute of a rwlock attribute object.
/// @param attr Attribute object.
/// @param pshared Process-shared flag.
/// @return Zero on success, or an error number.
int pthread_rwlockattr_setpshared(pthread_rwlockattr_t* attr, int pshared);
/// @brief Set the non-portable rwlock kind of a rwlock attribute object (glibc `_NP` extension).
/// @param attr Attribute object.
/// @param kind One of the `PTHREAD_RWLOCK_*_NP` constants.
/// @return Zero on success, or an error number.
int pthread_rwlockattr_setkind_np(pthread_rwlockattr_t* attr, int kind);
/// @brief Get the non-portable rwlock kind of a rwlock attribute object (glibc `_NP` extension).
/// @param attr Attribute object.
/// @param kind Output kind constant.
/// @return Zero on success, or an error number.
int pthread_rwlockattr_getkind_np(const pthread_rwlockattr_t* attr, int* kind);
/// @brief Set the priority of a thread.
/// @param thread Target thread.
/// @param prio New priority.
/// @return Zero on success, or an error number.
int pthread_setschedprio(pthread_t thread, int prio);
/// @brief Set scheduling policy and parameters of a thread.
/// @param thread Target thread.
/// @param policy Scheduling policy (`SCHED_*`).
/// @param param Priority parameter.
/// @return Zero on success, or an error number.
int pthread_setschedparam(pthread_t thread, int policy, const struct sched_param* param);
/// @brief Get scheduling policy and parameters of a thread.
/// @param thread Target thread.
/// @param policy Output scheduling policy.
/// @param param Output priority parameter.
/// @return Zero on success, or an error number.
int pthread_getschedparam(pthread_t thread, int* policy, struct sched_param* param);
/// @brief Get the CPU-time clock id of a thread.
/// @param thread Target thread.
/// @param clock_id Output clock id.
/// @return Zero on success, or an error number.
int pthread_getcpuclockid(pthread_t thread, clockid_t* clock_id);
#ifdef __cplusplus
}
#endif

#endif
