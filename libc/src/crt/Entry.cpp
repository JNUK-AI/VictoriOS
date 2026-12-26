#include "../ipc/IpcClient.hpp"

#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>

extern "C" {

/// @brief Weak legacy `.init` hook emitted by `crti.S` and `crtn.S`.
/// @satisfies POSIX-2024-C17-001-107
__attribute__((weak)) void _init(void);

/// @brief Constructor function pointer type stored in `.init_array`.
using InitArrayFn = void (*)(void);

/// @brief Global stack-protector canary seeded from `AT_RANDOM` during C runtime entry.
extern "C" uint64_t __stack_chk_guard;

/// @brief Start symbol of the ELF `.init_array` table.
__attribute__((weak)) extern InitArrayFn __init_array_start[];

/// @brief End symbol of the ELF `.init_array` table.
__attribute__((weak)) extern InitArrayFn __init_array_end[];

} // extern "C"

namespace {

/// @brief Parsed startup stack information captured by earlyInit.
victorios::libc::StartupStackInfo g_startupInfo {};

/// @brief Raw initial stack pointer captured by earlyInit.
uintptr_t* g_initialStack = nullptr;

} // namespace

namespace victorios::libc::detail {

/// @brief Initialise early C runtime state for the calling thread and capture the startup stack.
namespace {

/// @brief Derive a non-zero stack canary value from `AT_RANDOM` auxiliary vector bytes.
/// @param info Parsed startup stack metadata containing `auxv`.
/// @return Canary word with its lowest byte cleared to stop string overflows.
/// @satisfies POSIX-2024-C17-001-107
__attribute__((no_stack_protector)) uint64_t readStackGuardFromAuxv(const StartupStackInfo& info) noexcept
{
    uint64_t atRandomPtr = 0ULL;
    if (info.findAuxv(25ULL, atRandomPtr) && atRandomPtr != 0ULL) {
        const auto* bytes = __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(atRandomPtr));
        uint64_t guard    = 0ULL;
        for (size_t i = 0U; i < 8U; ++i)
            guard |= static_cast<uint64_t>(bytes[i]) << (i * 8U);
        guard &= ~0xFFULL;
        if (guard != 0ULL)
            return guard;
    }
    return __stack_chk_guard;
}

/// @brief Adopt an active loader-configured TLS block when present.
/// @param safeTid Registered thread identifier.
/// @param stackGuard Active stack-protector canary value.
/// @return True when an existing loader TLS block was adopted.
/// @satisfies POSIX-2024-C17-001-107
__attribute__((no_stack_protector)) bool tryAdoptLoaderTls(uint64_t safeTid, uint64_t stackGuard) noexcept
{
    uint64_t atBase = 0ULL;
    if (!g_startupInfo.findAuxv(7ULL, atBase) || atBase == 0ULL)
        return false;
    ThreadControlBlock* existingTcb = nullptr;
    asm volatile("mov %%fs:0, %0" : "=r"(existingTcb));
    if (existingTcb == nullptr || existingTcb->tlsAllocBase == nullptr)
        return false;
    existingTcb->tid        = safeTid;
    existingTcb->tidReady   = 1;
    existingTcb->stackGuard = stackGuard;
    markFsBaseReady();
    return true;
}

/// @brief Locate the static ELF load bias for program headers.
/// @param phSpan Span of ELF program headers.
/// @param phdrAddr Runtime virtual address of the program header table.
/// @return Computed static load bias in bytes.
/// @satisfies POSIX-2024-C17-001-107
__attribute__((no_stack_protector)) uint64_t findStaticPhdrBias(
    victorios::types::Span<const victorios::elf::Elf64ProgramHeader> phSpan, uint64_t phdrAddr) noexcept
{
    for (size_t i = 0U; i < phSpan.size(); ++i) {
        if (phSpan[i].type == victorios::elf::kProgramTypePhdr && phdrAddr >= phSpan[i].vaddr)
            return phdrAddr - phSpan[i].vaddr;
    }
    return 0ULL;
}

/// @brief Allocate and activate a static TLS block from `AT_PHDR` when present.
/// @param safeTid Registered thread identifier.
/// @param stackGuard Active stack-protector canary value.
/// @satisfies POSIX-2024-C17-001-107
__attribute__((no_stack_protector)) void initStaticTlsFromAuxv(uint64_t safeTid, uint64_t stackGuard) noexcept
{
    uint64_t phdrAddr = 0ULL;
    uint64_t phnum    = 0ULL;
    if (!g_startupInfo.findAuxv(3ULL, phdrAddr) || !g_startupInfo.findAuxv(5ULL, phnum) || phdrAddr == 0ULL
        || phnum == 0ULL) {
        return;
    }
    const auto* phdrs = __builtin_bit_cast(const victorios::elf::Elf64ProgramHeader*, static_cast<uintptr_t>(phdrAddr));
    const victorios::types::Span<const victorios::elf::Elf64ProgramHeader> phSpan(phdrs, static_cast<size_t>(phnum));
    victorios::elf::TlsSegmentInfo tlsInfo {};
    if (victorios::elf::TlsOps::parseTlsSegmentPhdrs(phSpan, tlsInfo) != victorios::elf::TlsError::Ok
        || !tlsInfo.present || tlsInfo.memsz == 0ULL) {
        return;
    }
    setStaticTlsSegment(tlsInfo, findStaticPhdrBias(phSpan, phdrAddr));
    if (ThreadControlBlock* tlsTcb = allocateThreadTcb(); tlsTcb != nullptr) {
        tlsTcb->tid        = safeTid;
        tlsTcb->tidReady   = 1;
        tlsTcb->stackGuard = stackGuard;
        (void)ipcClient().setFsBase(tlsTcb);
    }
}

/// @brief Initialise early C runtime state for the calling thread and capture the startup stack.
/// @param entryStack Raw initial stack pointer at process entry.
/// @param checkExistingTls True when called from `__victorios_libc_start` after possible loader setup.
/// @satisfies POSIX-2024-C17-001-107
__attribute__((no_stack_protector)) void earlyInitImpl(uintptr_t* entryStack, bool checkExistingTls) noexcept
{
    auto& client = ipcClient();
    (void)client.mapClientFrame();
    const int64_t tid      = client.registerTid();
    const uint64_t safeTid = tid > 0LL ? static_cast<uint64_t>(tid) : 1ULL;

    g_startupInfo             = parseStartupStack(entryStack);
    g_initialStack            = entryStack;
    environ                   = g_startupInfo.envp;
    const uint64_t stackGuard = readStackGuardFromAuxv(g_startupInfo);
    __stack_chk_guard         = stackGuard;

    if (checkExistingTls && tryAdoptLoaderTls(safeTid, stackGuard))
        return;

    auto& tcb = mainTcb();
    initMainTcb(tcb, safeTid);
    tcb.stackGuard = stackGuard;
    (void)client.setFsBase(&tcb);
    markFsBaseReady();
    initStaticTlsFromAuxv(safeTid, stackGuard);
}

} // namespace

/// @brief Initialise early C runtime state for the calling thread and capture the startup stack.
/// @satisfies POSIX-2024-C17-001-107
__attribute__((no_stack_protector)) void earlyInit(uintptr_t* entryStack) noexcept
{
    earlyInitImpl(entryStack, false);
}

/// @brief Return the startup stack info captured by earlyInit.
/// @satisfies POSIX-2024-C17-001-107
const StartupStackInfo& startupInfo() noexcept
{
    return g_startupInfo;
}

/// @brief Return the raw initial stack pointer captured by earlyInit.
/// @satisfies POSIX-2024-C17-001-107
uintptr_t* initialStack() noexcept
{
    return g_initialStack;
}

} // namespace victorios::libc::detail

/// @brief Primary C runtime (`CRT`) entry point invoked by `crt0.S` before `main()`.
/// @param entryStack Initial System V stack pointer holding `argc`, `argv`, `envp`, and `auxv`.
/// @param mainFn Application `main(argc, argv, envp)` entry pointer.
/// @satisfies POSIX-2024-C17-001-107
extern "C" __attribute__((no_stack_protector)) void __victorios_libc_start(
    uintptr_t* entryStack, int (*mainFn)(int, char**, char**))
{
    victorios::libc::detail::earlyInitImpl(entryStack, true);

    if (_init != nullptr)
        _init();

    if (__init_array_start != nullptr && __init_array_end != nullptr) {
        for (InitArrayFn* fn = __init_array_start; fn < __init_array_end; ++fn) {
            if (*fn != nullptr)
                (*fn)();
        }
    }

    const int status = mainFn(g_startupInfo.argc, g_startupInfo.argv, environ);
    exit(status);
}
