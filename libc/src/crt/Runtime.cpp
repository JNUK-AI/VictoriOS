#include "../ipc/IpcClient.hpp"

#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>

extern "C" {

/// @brief Weak legacy `.fini` hook emitted by `crti.S` and `crtn.S`.
/// @satisfies VICTORIOS-CXXABI-002-03
__attribute__((weak)) void _fini(void);

/// @brief Destructor function pointer type stored in `.fini_array`.
using FiniArrayFn = void (*)(void);

/// @brief Start symbol of the ELF `.fini_array` table.
__attribute__((weak)) extern FiniArrayFn __fini_array_start[];

/// @brief End symbol of the ELF `.fini_array` table.
__attribute__((weak)) extern FiniArrayFn __fini_array_end[];

/// @brief Weak hook flushing all open `stdio` streams before process exit.
/// @satisfies VICTORIOS-CXXABI-002-03
__attribute__((weak)) void __victorios_stdio_flush_all(void);

/// @brief Null-terminated process environment array.
char** environ = nullptr;

/// @brief Shared object handle symbol referenced by compiler-generated `__cxa_atexit` calls.
__attribute__((weak)) void* __dso_handle = nullptr;

/// @brief Global stack-protector canary initialised from `AT_RANDOM` at startup.
uint64_t __stack_chk_guard = 0x595E9FBD94FDA766ULL;

/// @brief Stop the process when stack-protector canary verification fails.
/// @satisfies VICTORIOS-CXXABI-002-03
[[noreturn]] void __stack_chk_fail(void)
{
    static const char kMsg[] = "[VICTORIOS] stack smashing detected\n";
    auto& transport          = victorios::libc::detail::syscallTransport();
    (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::WriteDebug),
        __builtin_bit_cast(uint64_t, &kMsg[0]), sizeof(kMsg) - 1U, 0ULL);
    _exit(134);
    for (;;) {}
}

} // extern "C"

namespace victorios::libc::detail {

namespace {

/// @brief Primary thread `ThreadControlBlock` instance.
ThreadControlBlock g_mainTcb {};

/// @brief Process-wide `atexit` and `__cxa_atexit` callback registry.
AtExitRegistry g_atExitRegistry {};

/// @brief Atomic guard preventing recursive `exit()` invocations.
int g_exiting = 0;

/// @brief Static executable `PT_TLS` descriptor when no dynamic linker is active.
victorios::elf::TlsSegmentInfo g_staticTlsInfo {};

/// @brief Static executable Variant 2 layout when no dynamic linker is active.
victorios::elf::TlsStaticLayout g_staticTlsLayout {};

/// @brief Runtime load bias of the static executable.
uint64_t g_staticTlsLoadBias { 0ULL };

} // namespace

} // namespace victorios::libc::detail

/// @brief Weak hook overridden by the dynamic loader to allocate a `TCB` with static `TLS`.
/// @return Pointer to the allocated `ThreadControlBlock`, or `nullptr` in static binaries.
/// @satisfies VICTORIOS-CXXABI-002-03
extern "C" __attribute__((weak)) victorios::libc::ThreadControlBlock* __victorios_loader_allocate_tcb(void)
{
    return nullptr;
}

/// @brief Weak fallback for general-dynamic `TLS` lookup in static binaries.
/// @param rawTi Pointer to the `tls_index` pair.
/// @return `nullptr` when no dynamic linker is active.
/// @satisfies VICTORIOS-CXXABI-002-03
extern "C" __attribute__((weak)) void* __tls_get_addr(void* rawTi)
{
    (void)rawTi;
    return nullptr;
}

namespace victorios::libc::detail {

/// @brief Return the calling thread control block through `%fs:0`, falling back to `mainTcb()`.
/// @return Non-null pointer to the active `ThreadControlBlock`.
/// @satisfies VICTORIOS-CXXABI-002-03
static ThreadControlBlock* activeThreadControlBlock() noexcept
{
    ThreadControlBlock* tcb = nullptr;
    asm volatile("mov %%fs:0, %0" : "=r"(tcb));
    return (tcb != nullptr) ? tcb : &mainTcb();
}

/// @brief Execute and clear all per-thread C++ destructors on the calling thread.
/// @satisfies VICTORIOS-CXXABI-002-03
void drainCurrentThreadAtExit() noexcept
{
    activeThreadControlBlock()->tlsAtExit.runAll();
}

/// @brief Execute per-thread C++ destructors matching `[rangeStart, rangeEnd)` on the calling thread.
/// @satisfies VICTORIOS-CXXABI-002-03
void drainCurrentThreadRangeAtExit(uint64_t rangeStart, uint64_t rangeEnd) noexcept
{
    (void)activeThreadControlBlock()->tlsAtExit.runMatchingRange(rangeStart, rangeEnd);
}

/// @brief Return the primary thread `ThreadControlBlock` singleton.
/// @return Reference to the main thread control block.
/// @satisfies VICTORIOS-CXXABI-002-03
ThreadControlBlock& mainTcb() noexcept
{
    return g_mainTcb;
}

/// @brief Return the process-wide `AtExitRegistry` singleton.
/// @return Reference to the exit handler registry.
/// @satisfies POSIX-2024-C17-001-108
AtExitRegistry& atExitRegistry() noexcept
{
    return g_atExitRegistry;
}

/// @brief Record the static `PT_TLS` segment for a non-dynamic executable.
/// @satisfies POSIX-2024-C17-001-108
void setStaticTlsSegment(const victorios::elf::TlsSegmentInfo& info, uint64_t loadBias) noexcept
{
    g_staticTlsInfo     = info;
    g_staticTlsLoadBias = loadBias;
    const victorios::types::Span<const victorios::elf::TlsSegmentInfo> mods(&g_staticTlsInfo, 1U);
    (void)victorios::elf::TlsOps::computeStaticLayout(mods, g_staticTlsLayout);
}

/// @brief Allocate raw zeroed backing storage for a static `TLS` + `TCB` block.
/// @param totalBytes Total byte size including the `TCB`.
/// @param safeAlign Required alignment (at least `16`).
/// @param mapped Output flag set to `1` when backed by `VmMap`.
/// @param allocSize Output tracked allocation byte size.
/// @return Zeroed base pointer, or `nullptr` on failure.
/// @satisfies POSIX-2024-C17-001-108
static uint8_t* allocateTlsStorage(size_t totalBytes, uint64_t safeAlign, int& mapped, size_t& allocSize) noexcept
{
    constexpr size_t kPageMask = 4095U;
    if (safeAlign >= 4096ULL) {
        const size_t mapBytes = (totalBytes + kPageMask) & ~kPageMask;
        const int64_t addr    = syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMap), 0ULL, static_cast<uint64_t>(mapBytes), 3ULL);
        if (addr < 0LL)
            return nullptr;
        mapped    = 1;
        allocSize = mapBytes;
        return __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(addr));
    }
    auto* base = static_cast<uint8_t*>(aligned_alloc(static_cast<size_t>(safeAlign), totalBytes));
    if (base == nullptr)
        return nullptr;
    for (size_t i = 0U; i < totalBytes; ++i)
        base[i] = 0U;
    mapped    = 0;
    allocSize = totalBytes;
    return base;
}

/// @brief Copy initial static `TLS` module images into a newly allocated `TCB` block.
/// @param tcb Target thread control block pointer.
/// @param spec Static `TLS` module specification.
/// @satisfies POSIX-2024-C17-001-108
static void populateStaticTlsModules(ThreadControlBlock* tcb, const TlsTcbSpec& spec) noexcept
{
    auto* tcbBytes = static_cast<uint8_t*>(static_cast<void*>(tcb));
    for (size_t i = 0U; i < spec.count; ++i) {
        if (!spec.mods[i].present || spec.mods[i].memsz == 0ULL || spec.offsets[i] == 0ULL)
            continue;
        uint8_t* dst = tcbBytes - spec.offsets[i];
        const auto* src
            = __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(spec.loadBiases[i] + spec.mods[i].vaddr));
        for (size_t b = 0U; b < spec.mods[i].filesz; ++b)
            dst[b] = src[b];
        for (size_t b = spec.mods[i].filesz; b < spec.mods[i].memsz; ++b)
            dst[b] = 0U;
    }
}

/// @brief Allocate and initialise a `ThreadControlBlock` with static `TLS` storage.
/// @satisfies POSIX-2024-C17-001-108
ThreadControlBlock* allocateTlsTcbBlock(const TlsTcbSpec& spec) noexcept
{
    constexpr size_t kPageMask = 4095U;
    if (spec.totalSize > static_cast<uint64_t>(SIZE_MAX - sizeof(ThreadControlBlock) - kPageMask))
        return nullptr;
    const uint64_t safeAlign = spec.maxAlign >= 16ULL ? spec.maxAlign : 16ULL;
    const size_t totalBytes  = static_cast<size_t>(spec.totalSize) + sizeof(ThreadControlBlock);
    int mapped               = 0;
    size_t allocSize         = 0U;
    uint8_t* base            = allocateTlsStorage(totalBytes, safeAlign, mapped, allocSize);
    if (base == nullptr)
        return nullptr;

    auto* tcb           = static_cast<ThreadControlBlock*>(static_cast<void*>(base + spec.totalSize));
    *tcb                = ThreadControlBlock {};
    tcb->self           = tcb;
    tcb->tlsAllocBase   = base;
    tcb->tlsAllocSize   = allocSize;
    tcb->tlsAllocMapped = mapped;
    populateStaticTlsModules(tcb, spec);
    return tcb;
}

/// @brief Allocate a `ThreadControlBlock` and static `TLS` block for a new thread.
/// @satisfies POSIX-2024-C17-001-108
ThreadControlBlock* allocateThreadTcb() noexcept
{
    if (ThreadControlBlock* loaderTcb = __victorios_loader_allocate_tcb(); loaderTcb != nullptr)
        return loaderTcb;
    return allocateTlsTcbBlock(TlsTcbSpec { &g_staticTlsInfo, g_staticTlsLayout.moduleOffsets, &g_staticTlsLoadBias, 1U,
        g_staticTlsLayout.totalSize, g_staticTlsLayout.maxAlign });
}

/// @brief Release a `ThreadControlBlock`, its `DTV` entries, and its static `TLS` block.
/// @satisfies POSIX-2024-C17-001-108
void freeThreadTcb(ThreadControlBlock* tcb) noexcept
{
    if (tcb == nullptr)
        return;
    if (tcb->dtv != nullptr) {
        auto* entries = static_cast<victorios::elf::DtvEntry*>(tcb->dtv);
        for (size_t i = 0U; i < tcb->dtvCapacity; ++i) {
            if (entries[i].pointer != 0ULL) {
                // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
                free(__builtin_bit_cast(void*, static_cast<uintptr_t>(entries[i].pointer)));
            }
        }
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(tcb->dtv);
        tcb->dtv         = nullptr;
        tcb->dtvCapacity = 0U;
    }
    if (tcb->tlsAllocBase != nullptr) {
        void* base        = tcb->tlsAllocBase;
        const size_t size = tcb->tlsAllocSize;
        const int mapped  = tcb->tlsAllocMapped;
        if (mapped != 0) {
            auto& transport = syscallTransport();
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap),
                __builtin_bit_cast(uint64_t, base), static_cast<uint64_t>(size), 0ULL);
        } else {
            // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
            free(base);
        }
        return;
    }
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(tcb);
}

} // namespace victorios::libc::detail

/// @brief Return a pointer to the calling thread `errno` slot via `%fs:0`.
/// @return Pointer to thread-local `errno` integer.
/// @satisfies POSIX-2024-C17-001-108
extern "C" int* __errno_location(void)
{
    victorios::libc::ThreadControlBlock* tcb = nullptr;
    asm volatile("mov %%fs:0, %0" : "=r"(tcb));
    if (tcb != nullptr)
        return &tcb->errNo;
    return &victorios::libc::detail::mainTcb().errNo;
}

/// @brief Register a zero-argument function called at normal process exit.
/// @param func Callback function pointer.
/// @return Zero on success, or `-1` on registration failure.
/// @satisfies POSIX-2024-C17-001-108
extern "C" int atexit(void (*func)(void))
{
    return victorios::libc::detail::atExitRegistry().registerSimple(func) ? 0 : -1;
}

/// @brief Register a parameterized destructor callback called at process exit.
/// @param func Destructor callback pointer.
/// @param arg Opaque object pointer forwarded to `func`.
/// @param dsoHandle Shared object token.
/// @return Zero on success, or `-1` on registration failure.
/// @satisfies POSIX-2024-C17-001-108
extern "C" int __cxa_atexit(void (*func)(void*), void* arg, void* dsoHandle)
{
    return victorios::libc::detail::atExitRegistry().registerCxa(func, arg, dsoHandle) ? 0 : -1;
}

/// @brief Register a per-thread C++ destructor callback on the calling thread.
/// @satisfies VICTORIOS-CXXABI-002-03
/// @param func Destructor callback pointer.
/// @param obj Object pointer passed to `func`.
/// @param dsoToken Shared-object token identifying the owning binary.
/// @return Zero on success, or `-1` when full or null.
extern "C" int __cxa_thread_atexit_impl(void (*func)(void*), void* obj, void* dsoToken)
{
    return victorios::libc::detail::activeThreadControlBlock()->tlsAtExit.registerDtor(func, obj, dsoToken) ? 0 : -1;
}

/// @brief Stop the calling process immediately without running exit handlers.
/// @param status Process exit status code.
/// @satisfies POSIX-2024-C17-001-126
extern "C" void _exit(int status)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::libc::detail::ipcClient().exitProcess(status);
    for (;;) {}
}

/// @brief Stop the calling process immediately without running `atexit` handlers.
/// @param status Process exit status code.
/// @satisfies POSIX-2024-C17-001-126
extern "C" void _Exit(int status)
{
    _exit(status);
}

/// @brief Run registered exit handlers and stop the calling process cleanly.
/// @param status Process exit status code.
/// @satisfies POSIX-2024-C17-001-126
extern "C" void exit(int status)
{
    if (__atomic_exchange_n(&victorios::libc::detail::g_exiting, 1, __ATOMIC_ACQ_REL) == 0) {
        victorios::libc::detail::drainCurrentThreadAtExit();
        victorios::libc::detail::atExitRegistry().runAll();
        if (__fini_array_start != nullptr && __fini_array_end != nullptr) {
            for (FiniArrayFn* fn = __fini_array_end; fn > __fini_array_start;) {
                --fn;
                if (*fn != nullptr)
                    (*fn)();
            }
        }
        if (_fini != nullptr)
            _fini();
        if (__victorios_stdio_flush_all != nullptr)
            __victorios_stdio_flush_all();
    }
    _exit(status);
}

/// @brief Stop the calling process abnormally with signal `SIGABRT` exit status.
/// @satisfies POSIX-2024-C17-001-126
extern "C" void abort(void)
{
    _exit(134);
}

/// @brief Weak thread entry trampoline invoked by `thread_entry.S` until Phase 5 threading lands.
/// @param fn Thread start routine pointer.
/// @param arg Opaque thread argument.
/// @param tcb Thread control block pointer.
/// @satisfies POSIX-2024-C17-001-126
extern "C" __attribute__((weak)) void __victorios_thread_trampoline(void* fn, void* arg, void* tcb)
{
    (void)fn;
    (void)arg;
    (void)tcb;
    auto& transport = victorios::libc::detail::syscallTransport();
    (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::ThreadExit), 0ULL, 0ULL, 0ULL);
    for (;;) {}
}
