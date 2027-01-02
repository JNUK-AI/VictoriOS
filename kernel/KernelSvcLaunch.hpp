#pragma once

#include "KernelDeclarations.hpp"

namespace victorios::kernel {

/// @brief Record the preloaded `svc.elf` boot module for Milestone 6 (`M6`) passes.
/// @param mod Boot module descriptor for `svc.elf`, or `nullptr` when absent.
/// @satisfies VICTORIOS-SVC-003-08
void setM6SvcModule(const victorios::boot::BootModule* mod) noexcept;

/// @brief Allocate badged `svc.elf` capabilities and initialise its protected Ring-3 thread.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param posixEpId Active `posix.elf` endpoint object identifier.
/// @param vfsEpId Active `vfs.elf` endpoint object identifier.
/// @param initEpId Active `init.elf` endpoint object identifier.
/// @return True when `svc.elf` initialised cleanly or was omitted from boot modules.
/// @satisfies VICTORIOS-SVC-003-08
bool initM6SvcServer(const KernelPageBackend& pageBackend,
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, uint64_t posixEpId, uint64_t vfsEpId,
    uint64_t initEpId) noexcept;

/// @brief Register the active `svc.elf` protected server thread with the global scheduler.
/// @return True when registered cleanly or when `svc.elf` is inactive.
/// @satisfies VICTORIOS-SVC-003-08
bool registerM6SvcInScheduler() noexcept;

/// @brief Unlink and retire the `svc.elf` server thread when an `M6` pass completes.
/// @satisfies VICTORIOS-SVC-003-08
void shutdownM6SvcServer() noexcept;

} // namespace victorios::kernel
