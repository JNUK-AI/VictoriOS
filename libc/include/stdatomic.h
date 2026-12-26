#ifndef _VICTORIOS_STDATOMIC_H
#define _VICTORIOS_STDATOMIC_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief `ISO` C11/C17 atomic memory ordering constants.
typedef enum memory_order {
    /// @brief No ordering constraints.
    memory_order_relaxed = __ATOMIC_RELAXED,
    /// @brief Data-dependency consume ordering.
    memory_order_consume = __ATOMIC_CONSUME,
    /// @brief Acquire ordering for loads.
    memory_order_acquire = __ATOMIC_ACQUIRE,
    /// @brief Release ordering for stores.
    memory_order_release = __ATOMIC_RELEASE,
    /// @brief Combined acquire and release ordering.
    memory_order_acq_rel = __ATOMIC_ACQ_REL,
    /// @brief Sequentially consistent global ordering.
    memory_order_seq_cst = __ATOMIC_SEQ_CST
} memory_order;

#ifdef __cplusplus
/// @brief Internal boolean alias for C++23 `<stdatomic.h>` compatibility.
typedef bool __victorios_atomic_bool_t;
#else
/// @brief Internal boolean alias for C11/C17 `<stdatomic.h>`.
typedef _Bool __victorios_atomic_bool_t;
#endif

/// @brief Atomic boolean type.
typedef _Atomic(__victorios_atomic_bool_t) atomic_bool;
/// @brief Atomic character type.
typedef _Atomic(char) atomic_char;
/// @brief Atomic signed character type.
typedef _Atomic(signed char) atomic_schar;
/// @brief Atomic unsigned character type.
typedef _Atomic(unsigned char) atomic_uchar;
/// @brief Atomic short integer type.
typedef _Atomic(short) atomic_short;
/// @brief Atomic unsigned short integer type.
typedef _Atomic(unsigned short) atomic_ushort;
/// @brief Atomic integer type.
typedef _Atomic(int) atomic_int;
/// @brief Atomic unsigned integer type.
typedef _Atomic(unsigned int) atomic_uint;
/// @brief Atomic long integer type.
typedef _Atomic(long) atomic_long;
/// @brief Atomic unsigned long integer type.
typedef _Atomic(unsigned long) atomic_ulong;
/// @brief Atomic long long integer type.
typedef _Atomic(long long) atomic_llong;
/// @brief Atomic unsigned long long integer type.
typedef _Atomic(unsigned long long) atomic_ullong;
/// @brief Atomic `size_t` type.
typedef _Atomic(size_t) atomic_size_t;
/// @brief Atomic `ptrdiff_t` type.
typedef _Atomic(ptrdiff_t) atomic_ptrdiff_t;
/// @brief Atomic `intptr_t` type.
typedef _Atomic(intptr_t) atomic_intptr_t;
/// @brief Atomic `uintptr_t` type.
typedef _Atomic(uintptr_t) atomic_uintptr_t;

/// @brief Atomic flag structure for lock-free test-and-set operations.
typedef struct atomic_flag {
    /// @brief Backing atomic byte storage.
    _Atomic(__victorios_atomic_bool_t) _value;
} atomic_flag;

/// @brief Static initialiser for a cleared `atomic_flag`.
#ifdef __cplusplus
#define ATOMIC_FLAG_INIT { false }
#else
#define ATOMIC_FLAG_INIT { 0 }
#endif

/// @brief Initialise atomic object `obj` non-atomically with `value`.
#define atomic_init(obj, value) __c11_atomic_init((obj), (value))
/// @brief Insert a thread-level atomic memory fence.
#define atomic_thread_fence(order) __c11_atomic_thread_fence(order)
/// @brief Insert a signal-handler-level memory fence.
#define atomic_signal_fence(order) __c11_atomic_signal_fence(order)
/// @brief Atomically load the value stored in `obj`.
#define atomic_load(obj) __c11_atomic_load((obj), memory_order_seq_cst)
/// @brief Atomically load from `obj` with explicit memory ordering.
#define atomic_load_explicit(obj, order) __c11_atomic_load((obj), (order))
/// @brief Atomically store `desired` into `obj`.
#define atomic_store(obj, desired) __c11_atomic_store((obj), (desired), memory_order_seq_cst)
/// @brief Atomically store `desired` into `obj` with explicit memory ordering.
#define atomic_store_explicit(obj, desired, order) __c11_atomic_store((obj), (desired), (order))
/// @brief Atomically replace `*obj` with `desired` and return the old value.
#define atomic_exchange(obj, desired) __c11_atomic_exchange((obj), (desired), memory_order_seq_cst)
/// @brief Atomically replace `*obj` with `desired` using explicit ordering.
#define atomic_exchange_explicit(obj, desired, order) __c11_atomic_exchange((obj), (desired), (order))
/// @brief Perform a strong atomic compare-and-exchange.
#define atomic_compare_exchange_strong(obj, expected, desired)                                                         \
    __c11_atomic_compare_exchange_strong((obj), (expected), (desired), memory_order_seq_cst, memory_order_seq_cst)
/// @brief Perform a weak atomic compare-and-exchange.
#define atomic_compare_exchange_weak(obj, expected, desired)                                                           \
    __c11_atomic_compare_exchange_weak((obj), (expected), (desired), memory_order_seq_cst, memory_order_seq_cst)
/// @brief Atomically add `arg` to `*obj` and return the previous value.
#define atomic_fetch_add(obj, arg) __c11_atomic_fetch_add((obj), (arg), memory_order_seq_cst)
/// @brief Atomically subtract `arg` from `*obj` and return the previous value.
#define atomic_fetch_sub(obj, arg) __c11_atomic_fetch_sub((obj), (arg), memory_order_seq_cst)
/// @brief Atomically apply bitwise `OR` with `arg` to `*obj` and return the old value.
#define atomic_fetch_or(obj, arg) __c11_atomic_fetch_or((obj), (arg), memory_order_seq_cst)
/// @brief Atomically XOR `arg` into `*obj` and return the previous value.
#define atomic_fetch_xor(obj, arg) __c11_atomic_fetch_xor((obj), (arg), memory_order_seq_cst)
/// @brief Atomically apply bitwise `AND` with `arg` to `*obj` and return the old value.
#define atomic_fetch_and(obj, arg) __c11_atomic_fetch_and((obj), (arg), memory_order_seq_cst)

/// @brief Atomically set `flag` and return its previous value.
/// @param flag Target atomic flag pointer.
/// @return Previous flag state.
static inline __victorios_atomic_bool_t atomic_flag_test_and_set(volatile atomic_flag* flag)
{
    return __c11_atomic_exchange(&flag->_value, 1, memory_order_seq_cst);
}

/// @brief Atomically clear `flag` to false.
/// @param flag Target atomic flag pointer.
static inline void atomic_flag_clear(volatile atomic_flag* flag)
{
    __c11_atomic_store(&flag->_value, 0, memory_order_seq_cst);
}

#ifdef __cplusplus
}
#endif

#endif
