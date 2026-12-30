#pragma once

#include "KernelInternal.hpp"

/// @brief Cross-unit declarations for software `EDAC`, redundancy groups, fault injection, and live standby failover.
namespace victorios::kernel {

/// @brief Initialise permanent quarantine storage, parse `/etc/edac.conf`, and screen free `DRAM` frames.
/// @param bootInfo Validated boot descriptor.
/// @param tarSpan Read-only view of `ramdisk.tar`.
/// @param pmm Active physical frame allocator.
/// @param pageBackend Active physical page backend.
void initEdacSubsystem(const victorios::boot::BootInfo* bootInfo, victorios::types::Span<const uint8_t> tarSpan,
    victorios::mm::PhysicalAllocator& pmm, KernelPageBackend& pageBackend) noexcept;

/// @brief Run the bounded boot-time software `EDAC` fault-injection self-test.
/// @param pageBackend Active physical page backend.
void runEdacBootSelfTest(KernelPageBackend& pageBackend) noexcept;

/// @brief Register eligible user pages of `pml4Phys` under the resolved domain or program policy.
/// @param pml4Phys Target user `PML4` physical address.
/// @param domain Default domain classification (`Servers` or `Userspace`).
/// @param programPath Optional executable path checked for per-program overrides.
void edacRegisterUserPages(
    uint64_t pml4Phys, victorios::mm::EdacDomain domain, victorios::types::StringView programPath) noexcept;

/// @brief Attempt to verify, heal, and unseal an `EDAC`-sealed page on `#PF`.
/// @param cur Active faulting thread.
/// @param frame Saved interrupt frame for the `#PF`.
/// @param cr2 Faulting virtual address from `CR2`.
/// @return True when handled as an `EDAC` fault.
bool tryResolveEdacPageFault(
    victorios::sched::ThreadControlBlock* cur, victorios::arch::x86_64::InterruptFrame* frame, uint64_t cr2) noexcept;

/// @brief Re-encode and re-seal `strict_trap` pages on single-step `#DB` (vector 1).
/// @param frame Saved interrupt frame for `#DB`.
/// @return True when handled for an active `EDAC` step window.
bool handleEdacDebugStep(victorios::arch::x86_64::InterruptFrame* frame) noexcept;

/// @brief Execute one bounded background `EDAC` scrub pass inside the timer interrupt.
void edacScrubTick() noexcept;

/// @brief Migrate frames flagged by `EDAC` error thresholds and permanently quarantine degraded frames.
void edacDrainPendingMigrations() noexcept;

/// @brief Unregister a single unmapped virtual page from the `EDAC` tracker.
/// @param pml4Phys Owning `PML4` physical address.
/// @param pageVirt 4 kB-aligned unmapped virtual page address.
void edacUnregisterPage(uint64_t pml4Phys, uint64_t pageVirt) noexcept;

/// @brief Unregister every tracked page belonging to an exiting `PML4` address space.
/// @param pml4Phys Exiting `PML4` physical address.
void edacUnregisterAddressSpace(uint64_t pml4Phys) noexcept;

/// @brief Copy live `EdacTelemetry` counters into the Ring-3 buffer requested by `SyscallNumber::EdacInfo`.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleEdacInfo(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;

/// @brief Parse `/etc/redundancy.conf` from ramdisk and register configured `(V, K, S)` groups.
/// @param tarSpan Read-only view of `ramdisk.tar`.
void initRedundancySubsystem(victorios::types::Span<const uint8_t> tarSpan) noexcept;

/// @brief Verify Active-Standby, Lockstep, `TMR` voting, and Simplex fallback on scratch state.
void runRedundancyBootSelfTest() noexcept;

/// @brief Trigger immediate cutover for any redundancy replica owning `pml4Phys` after `EDAC` `UE`.
/// @param pml4Phys Physical `PML4` address experiencing an uncorrectable `EDAC` fault.
/// @return True when a redundancy group initiated cutover for `pml4Phys`.
bool redundancyNotifyEdacUe(uint64_t pml4Phys) noexcept;

/// @brief Trigger cutover using non-blocking locks inside the timer-interrupt scrubber.
/// @param pml4Phys Physical `PML4` address experiencing an uncorrectable `EDAC` fault.
/// @return True when a redundancy group initiated cutover for `pml4Phys`.
bool redundancyNotifyEdacUeNonBlocking(uint64_t pml4Phys) noexcept;

/// @brief Perform non-blocking heartbeat expiry checks inside the bootstrap timer interrupt.
/// @param nowTick Current monotonic scheduler tick.
void redundancyHeartbeatTick(uint64_t nowTick) noexcept;

/// @brief Copy live `RedundancyTelemetry` counters to Ring-3 for `SyscallNumber::RedundancyInfo`.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleRedundancyInfo(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;

/// @brief Refresh the calling replica's kernel heartbeat and return recommended idle wait ticks.
/// @param cur Active calling thread authenticated by `(tid, pml4Physical)`.
/// @return Recommended idle receive timeout in ticks, `0` when unmanaged, or negative errno.
/// @satisfies VICTORIOS-REDUND-003-05
int64_t handleRedundancyHeartbeat(const victorios::sched::ThreadControlBlock* cur) noexcept;

/// @brief Execute the gated live fault-injection suite verifying `EDAC` migration, quarantine, and cutover.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active user address-space helper.
void runLiveReliabilityFaultInjection(
    KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace) noexcept;

/// @brief Parameters used to launch the output-gated Hot-Standby `drv.elf` replica.
/// @satisfies VICTORIOS-REDUND-003-05
struct DrvStandbyLaunchSpec {
    /// @brief Driver boot module descriptor.
    const victorios::boot::BootModule* drvMod { nullptr };
    /// @brief Live endpoint ID serving `drv.elf` requests after promotion.
    uint64_t drvEpId { 0ULL };
    /// @brief Shared `vfs`-to-`drv` IPC buffer frame ID.
    uint64_t vfsDrvFrameId { 0ULL };
    /// @brief Read-only ramdisk module frame ID.
    uint64_t ramdiskFrameId { 0ULL };
};

/// @brief Spawn the output-gated Hot-Standby `drv.elf` replica when group `1` configures a standby.
/// @param userSpace Active user address-space helper.
/// @param spec Launch resources for the standby replica.
/// @return True when standby setup succeeded or was not requested by policy.
/// @satisfies VICTORIOS-REDUND-003-05
bool initDrvStandbyReplica(
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, const DrvStandbyLaunchSpec& spec) noexcept;

/// @brief Execute revoke-before-promote failover for `drv.elf` when pending `EDAC` `UE` or crash triggers.
/// @satisfies VICTORIOS-REDUND-003-05
void serviceDrvStandbyFailover() noexcept;

/// @brief Inject a live uncorrectable `EDAC` fault into the quiescent Primary `drv.elf` when armed.
/// @satisfies VICTORIOS-REDUND-003-05
void maybeInjectLiveDrvUeFault() noexcept;

/// @brief Stop an unpromoted Hot-Standby `drv.elf` replica before APs drain at Milestone 6 shutdown.
/// @satisfies VICTORIOS-REDUND-003-05
void shutdownUnpromotedDrvStandby() noexcept;

/// @brief Reclaim standby `drv.elf` `EDAC`, scheduler, FPU, and `PML4` state after APs return to idle.
/// @satisfies VICTORIOS-REDUND-003-05
void reclaimDrvStandbyAfterDrain() noexcept;

/// @brief Return true atomically when a Hot-Standby `drv.elf` replica is active for this `M6` pass.
/// @return Active standby flag.
/// @satisfies VICTORIOS-REDUND-003-05
bool isDrvStandbyActive() noexcept;

/// @brief Return true atomically once Hot-Standby `drv.elf` owns `drvLiveEpId`.
/// @return Promoted standby flag.
/// @satisfies VICTORIOS-REDUND-003-05
bool isDrvStandbyPromoted() noexcept;

} // namespace victorios::kernel
