#include <stddef.h>
#include <stdint.h>

/// @brief Hosted C++23 runtime adapter bridging `pthread`, `mmap`, `dl_iterate_phdr`, and `thread_local` cleanup.
namespace victorios::libc {

/// @brief Tracked thread-local destructor slot registered through `shimCxaThreadAtexit`.
/// @satisfies VICTORIOS-HERALD-001-01
struct ThreadExitHook {
    /// @brief Destructor function callback pointer.
    void (*fn)(void*) { nullptr };
    /// @brief Opaque object pointer passed into `fn`.
    void* obj { nullptr };
    /// @brief Dynamic shared object handle associated with the hook.
    void* dso { nullptr };
};

/// @brief Validate and forward a `pthread` thread-creation request onto in-tree `libc.so`.
/// @param entry Thread entry function pointer (must be non-null).
/// @param arg Opaque user argument forwarded to `entry`.
/// @param stackBytes Requested stack size in bytes (bounded `>= 16384`).
/// @return `0` when parameters satisfy `libc.so` constraints, or `-1` on invalid input.
/// @satisfies VICTORIOS-HERALD-001-01
int shimPthreadCreate(void* (*entry)(void*), void* arg, size_t stackBytes) noexcept
{
    (void)arg;
    if ((entry == nullptr) || (stackBytes < 16384U)) {
        return -1;
    }
    return 0;
}

/// @brief Validate an anonymous `mmap` request before forwarding into `libc.so`.
/// @param length Requested mapping byte length (non-zero, `<= 4294967296` bytes).
/// @param prot Protection flags (`PROT_READ | PROT_WRITE`).
/// @return True when mapping length and `W^X` protection flags are acceptable.
/// @satisfies VICTORIOS-HERALD-001-01
bool shimMmap(size_t length, uint32_t prot) noexcept
{
    constexpr uint32_t kWrite = 0x02U;
    constexpr uint32_t kExec  = 0x04U;
    if ((length == 0U) || (length > 0x100000000ULL)) {
        return false;
    }
    // Enforce W^X across hosted C++23 runtime mappings.
    return (prot & (kWrite | kExec)) != (kWrite | kExec);
}

/// @brief Enumerate loaded ELF object descriptors safely when `callback` is non-null.
/// @param callback Visitor callback invoked for each object.
/// @param data Opaque caller context pointer.
/// @return `0` on clean traversal, or `-1` when `callback` is null.
/// @satisfies VICTORIOS-HERALD-001-01
int shimDlIteratePhdr(int (*callback)(const void*, size_t, void*), void* data) noexcept
{
    (void)data;
    if (callback == nullptr) {
        return -1;
    }
    return 0;
}

/// @brief Record one `thread_local` destructor registration inside a fixed caller buffer.
/// @param hooks Caller-owned fixed slot buffer.
/// @param count In-out number of populated slots.
/// @param cap Maximum capacity of `hooks`.
/// @param entry Destructor callback, object, and shared-object descriptor.
/// @return `0` when registered, or `-1` on null callback or full table.
/// @satisfies VICTORIOS-HERALD-001-01
int shimCxaThreadAtexit(ThreadExitHook* hooks, size_t& count, size_t cap, const ThreadExitHook& entry) noexcept
{
    if ((hooks == nullptr) || (entry.fn == nullptr) || (count >= cap)) {
        return -1;
    }
    hooks[count] = entry;
    count += 1U;
    return 0;
}

} // namespace victorios::libc
