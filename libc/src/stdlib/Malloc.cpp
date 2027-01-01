#include "victorios/libc/Allocator.hpp"
#include "victorios/libc/StdlibOps.hpp"

#include "../ipc/IpcClient.hpp"

#include <errno.h>
#include <stdlib.h>

namespace victorios::libc::detail {

namespace {

/// @brief Virtual page mapper delegating anonymous allocations to microkernel `VmMap` and `VmUnmap`.
/// @satisfies POSIX-2024-C17-001-114
class KernelPageMapper {
public:
    /// @brief Map `bytes` of read-write anonymous virtual memory.
    /// @param bytes Byte size to map.
    /// @return Mapped base pointer, or `nullptr` on failure.
    void* mapPages(size_t bytes) noexcept
    {
        const int64_t addr = syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMap), 0ULL, static_cast<uint64_t>(bytes), 3ULL);
        if (addr < 0LL)
            return nullptr;
        noteLibcMapping(static_cast<uint64_t>(addr), static_cast<uint64_t>(bytes));
        return __builtin_bit_cast(void*, static_cast<uintptr_t>(addr));
    }

    /// @brief Unmap `bytes` starting at `ptr`.
    /// @param ptr Base virtual address returned by `mapPages`.
    /// @param bytes Byte size to unmap.
    void unmapPages(void* ptr, size_t bytes) noexcept
    {
        if (ptr == nullptr || bytes == 0U)
            return;
        const uint64_t addr = __builtin_bit_cast(uint64_t, ptr);
        unnoteLibcMapping(addr);
        (void)syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap), addr, static_cast<uint64_t>(bytes), 0ULL);
    }
};

/// @brief Kernel thread identifier currently owning the heap lock.
uint32_t g_heapLockOwner = 0U;

/// @brief Number of threads waiting on `g_heapLockOwner`.
uint32_t g_heapLockWaiters = 0U;

/// @brief Reentrant lock depth held by `g_heapLockOwner`.
uint32_t g_heapLockDepth = 0U;

/// @brief Global kernel page mapper instance.
KernelPageMapper g_pageMapper {};

/// @brief Global `HeapAllocator` instance.
victorios::libc::HeapAllocator<KernelPageMapper> g_heapAllocator(g_pageMapper);

/// @brief Reentrant spin-yield guard serialising heap operations.
/// @satisfies POSIX-2024-C17-001-114
class HeapLockGuard {
public:
    /// @brief Acquire the heap lock for the calling thread.
    HeapLockGuard() noexcept
    {
        const uint32_t myTid = fastSelfTid();
        for (;;) {
            if (__atomic_load_n(&g_heapLockOwner, __ATOMIC_RELAXED) == myTid) {
                g_heapLockDepth = g_heapLockDepth + 1U;
                return;
            }
            uint32_t expected = 0U;
            if (__atomic_compare_exchange_n(
                    &g_heapLockOwner, &expected, myTid, false, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) {
                g_heapLockDepth = 1U;
                return;
            }
            __atomic_fetch_add(&g_heapLockWaiters, 1U, __ATOMIC_SEQ_CST);
            (void)syscallTransport().syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
                __builtin_bit_cast(uint64_t, &g_heapLockOwner), static_cast<uint64_t>(expected), ~0ULL);
            __atomic_fetch_sub(&g_heapLockWaiters, 1U, __ATOMIC_SEQ_CST);
        }
    }

    /// @brief Release one recursion level of the heap lock.
    ~HeapLockGuard() noexcept
    {
        if (g_heapLockDepth > 0U) {
            g_heapLockDepth = g_heapLockDepth - 1U;
            if (g_heapLockDepth == 0U) {
                __atomic_store_n(&g_heapLockOwner, 0U, __ATOMIC_SEQ_CST);
                if (__atomic_load_n(&g_heapLockWaiters, __ATOMIC_RELAXED) > 0U) {
                    (void)syscallTransport().syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake),
                        __builtin_bit_cast(uint64_t, &g_heapLockOwner), 1ULL, 0ULL);
                }
            }
        }
    }

    /// @brief Deleted copy constructor preventing lock duplication.
    HeapLockGuard(const HeapLockGuard&) = delete;

    /// @brief Deleted copy assignment preventing lock duplication.
    HeapLockGuard& operator=(const HeapLockGuard&) = delete;
};

} // namespace

/// @brief Reset the heap lock state after `fork` in the child process.
/// @satisfies POSIX-2024-C17-001-114
void resetHeapLock() noexcept
{
    g_heapLockDepth = 0U;
    __atomic_store_n(&g_heapLockWaiters, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&g_heapLockOwner, 0U, __ATOMIC_RELEASE);
}

} // namespace victorios::libc::detail

/// @brief Allocate `size` bytes of uninitialized heap storage.
/// @param size Byte count to allocate.
/// @return Allocated pointer, or `NULL` with `errno = ENOMEM`.
/// @satisfies POSIX-2024-C17-001-114
// misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" __attribute__((weak)) void* malloc(size_t size)
{
    victorios::libc::detail::HeapLockGuard lock;
    void* ptr = victorios::libc::detail::g_heapAllocator.allocate(size);
    if (ptr == nullptr)
        errno = ENOMEM;
    return ptr;
}

/// @brief Allocate zero-initialised storage for `nmemb` items of `size` bytes.
/// @param nmemb Element count.
/// @param size Byte size per element.
/// @return Zeroed pointer, or `NULL` with `errno = ENOMEM`.
/// @satisfies POSIX-2024-C17-001-114
// misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" __attribute__((weak)) void* calloc(size_t nmemb, size_t size)
{
    victorios::libc::detail::HeapLockGuard lock;
    void* ptr = victorios::libc::detail::g_heapAllocator.allocateZeroed(nmemb, size);
    if (ptr == nullptr)
        errno = ENOMEM;
    return ptr;
}

/// @brief Resize an allocated heap block to `size` bytes.
/// @param ptr Existing heap pointer, or `NULL`.
/// @param size Requested new byte size.
/// @return Resized pointer, or `NULL` when freed or out of memory.
/// @satisfies POSIX-2024-C17-001-114
// misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" __attribute__((weak)) void* realloc(void* ptr, size_t size)
{
    victorios::libc::detail::HeapLockGuard lock;
    void* next = victorios::libc::detail::g_heapAllocator.reallocate(ptr, size);
    if (next == nullptr && size != 0U)
        errno = ENOMEM;
    return next;
}

/// @brief Release a previously allocated heap pointer.
/// @param ptr Pointer returned by `malloc`, `calloc`, `realloc`, `posix_memalign`, or `aligned_alloc`.
/// @satisfies POSIX-2024-C17-001-114
// misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" __attribute__((weak)) void free(void* ptr)
{
    victorios::libc::detail::HeapLockGuard lock;
    victorios::libc::detail::g_heapAllocator.deallocate(ptr);
}

/// @brief Allocate `size` bytes aligned to `alignment`.
/// @param memptr Output pointer receiving the allocated address.
/// @param alignment Power-of-two alignment at least `sizeof(void*)`.
/// @param size Requested byte count.
/// @return Zero on success, or positive `errno` (`EINVAL` or `ENOMEM`).
/// @satisfies POSIX-2024-C17-001-114
extern "C" __attribute__((weak)) int posix_memalign(void** memptr, size_t alignment, size_t size)
{
    victorios::libc::detail::HeapLockGuard lock;
    return victorios::libc::detail::g_heapAllocator.alignedAllocate(memptr, alignment, size);
}

/// @brief Allocate `size` bytes aligned to `alignment`.
/// @param alignment Power-of-two alignment.
/// @param size Requested byte count.
/// @return Aligned pointer, or `NULL` with `errno` set.
/// @satisfies POSIX-2024-C17-001-114
extern "C" __attribute__((weak)) void* aligned_alloc(size_t alignment, size_t size)
{
    if ((alignment == 0U) || ((alignment & (alignment - 1U)) != 0U)) {
        errno = EINVAL;
        return nullptr;
    }
    void* out    = nullptr;
    const int rc = posix_memalign(&out, alignment < sizeof(void*) ? sizeof(void*) : alignment, size);
    if (rc != 0) {
        errno = rc;
        return nullptr;
    }
    return out;
}

/// @brief Resize an array allocation with multiplication overflow checking.
/// @param ptr Existing allocation pointer, or `NULL`.
/// @param nmemb Element count.
/// @param size Byte size of each element.
/// @return Resized pointer, or `NULL` with `errno` set to `ENOMEM`.
/// @satisfies POSIX-2024-C17-001-114
extern "C" __attribute__((weak)) void* reallocarray(void* ptr, size_t nmemb, size_t size)
{
    size_t total = 0U;
    if (!victorios::libc::checkedMulSize(nmemb, size, total)) {
        errno = ENOMEM;
        return nullptr;
    }
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    return realloc(ptr, total);
}
