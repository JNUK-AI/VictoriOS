#include "LoaderCore.hpp"

/// @brief Global stack-protector canary inside `libc.so` seeded before `.init_array` runs.
extern "C" uint64_t __stack_chk_guard;

/// @brief Exported handoff that receives the runtime linker state inside `libc.so`.
/// @param snapshot Loader state snapshot owned by the runtime linker.
/// @note The runtime linker never runs again after control transfer, so the
/// mirrored state stays authoritative for all later `dlfcn` calls.
/// @satisfies VICTORIOS-ELF-001-10
extern "C" __attribute__((no_stack_protector)) void __victorios_libc_loader_adopt(
    const victorios::libc::loader::LoaderSnapshot* snapshot) noexcept
{
    if (snapshot != nullptr) {
        if (snapshot->stackGuard != 0ULL)
            __stack_chk_guard = snapshot->stackGuard;
        victorios::libc::loader::importState(*snapshot);
    }
}
