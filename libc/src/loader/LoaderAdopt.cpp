#include "LoaderCore.hpp"

/// @brief Exported handoff that receives the runtime linker state inside `libc.so`.
/// @param snapshot Loader state snapshot owned by the runtime linker.
/// @note The runtime linker never runs again after control transfer, so the
/// mirrored state stays authoritative for all later `dlfcn` calls.
extern "C" void __victorios_libc_loader_adopt(const victorios::libc::loader::LoaderSnapshot* snapshot) noexcept
{
    if (snapshot != nullptr)
        victorios::libc::loader::importState(*snapshot);
}
