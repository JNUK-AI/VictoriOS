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

/// @brief Return the currently active `drv.elf` replica slot index (`0` or `1`).
/// @return Active replica slot index.
/// @satisfies VICTORIOS-REDUND-004-06
uint8_t activeDrvSlot() noexcept;

/// @brief Return the `ThreadControlBlock` bound to `drv.elf` replica slot `slot`.
/// @param slot Replica slot index (`0` or `1`).
/// @return Mutable thread control block reference.
/// @satisfies VICTORIOS-REDUND-004-06
victorios::sched::ThreadControlBlock& drvThreadForSlot(uint8_t slot) noexcept;

/// @brief Return true when the currently active `drv.elf` replica has exited.
/// @return Exited state flag for the active driver slot.
/// @satisfies VICTORIOS-REDUND-004-06
bool isActiveDrvExited() noexcept;

/// @brief Return true when the currently active `drv.elf` replica exited with status zero.
/// @return Clean-exit status flag for the active driver slot.
/// @satisfies VICTORIOS-REDUND-004-06
bool didActiveDrvExitZero() noexcept;

/// @brief Execute revoke-before-promote failover and bounded standby respawn for `drv.elf`.
/// @param userSpace Active user address-space helper used for standby respawn.
/// @satisfies VICTORIOS-REDUND-003-05
void serviceDrvStandbyFailover(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace) noexcept;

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

/// @brief Parameters used to launch live voted `net.elf` replicas for Lockstep or `TMR`.
/// @satisfies VICTORIOS-REDUND-004-06
struct VotedNetLaunchSpec {
    /// @brief Network server boot module descriptor.
    const victorios::boot::BootModule* netMod { nullptr };
    /// @brief Front-door endpoint ID held by `posix.elf`.
    uint64_t frontDoorEpId { 0ULL };
    /// @brief Primary `posix`-to-`net` shared buffer frame ID.
    uint64_t posixNetFrameId { 0ULL };
    /// @brief Extra `posix`-to-`net` worker buffer frame IDs.
    uint64_t extraNetFrameIds[victorios::ipc::kMaxServerWorkers - 1U] {};
};

/// @brief Provision isolated Lockstep or `TMR` `net.elf` replicas when `group 4` configures `V >= 2`.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active user address-space helper.
/// @param spec Launch resources for the voted network ensemble.
/// @return True when setup succeeded or voting is disabled by policy.
/// @satisfies VICTORIOS-REDUND-004-06
bool initVotedNetReplicas(KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const VotedNetLaunchSpec& spec) noexcept;

/// @brief Return true atomically when live voted `net.elf` IPC is active.
/// @return Active voted-net flag.
/// @satisfies VICTORIOS-REDUND-004-06
bool isVotedNetActive() noexcept;

/// @brief Return true atomically when `epId` is the intercepted voted `net.elf` front door.
/// @param epId Candidate endpoint object ID.
/// @return True when `executeIpcCall` must route through `KernelVotedIpc.cpp`.
/// @satisfies VICTORIOS-REDUND-004-06
bool isVotedFrontDoorEndpoint(uint64_t epId) noexcept;

/// @brief Quarantine the voted `net.elf` slot owning `pml4Phys` under `st.redundancyLock`.
/// @satisfies VICTORIOS-REDUND-004-06
uint8_t notifyVotedNetEdacUeUnlocked(KernelState& st, uint64_t pml4Phys) noexcept VICTORIOS_REQUIRES(st.redundancyLock);

/// @brief Return the `ThreadControlBlock` bound to voted `net.elf` slot `slot` (`0..3`).
/// @satisfies VICTORIOS-REDUND-004-06
victorios::sched::ThreadControlBlock& votedNetThreadForSlot(uint8_t slot) noexcept;

/// @brief Return true when `pml4Phys` belongs to any active voted `net.elf` replica.
/// @param pml4Phys Caller address-space `PML4` physical address.
/// @return True for deterministic entropy seed replay.
/// @satisfies VICTORIOS-REDUND-004-07
bool isVotedNetReplicaPml4(uint64_t pml4Phys) noexcept;

/// @brief Add extra voted `net.elf` replica threads to the global scheduler.
/// @return True when all extra replicas were added cleanly.
/// @satisfies VICTORIOS-REDUND-004-07
bool registerVotedNetInScheduler() noexcept;

/// @brief Linearise, fan out, vote, and commit one synchronous `net.elf` IPC call.
/// @param cur Active caller thread (`posix.elf`).
/// @param cap Front-door endpoint capability snapshot.
/// @param reqCopy Request message payload.
/// @param kernelReply Output winning reply message payload.
/// @return Zero on quorum commit or passthrough success, or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-004-07
int64_t executeVotedIpcCall(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability& cap,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply) noexcept;

/// @brief Tear down any dissenting voted `net.elf` replicas queued for quarantine.
/// @satisfies VICTORIOS-REDUND-004-07
void serviceVotedNetQuarantine() noexcept;

/// @brief Return true while any live voted `net.elf` replica has not yet exited.
/// @return Active voted ensemble flag.
/// @satisfies VICTORIOS-REDUND-004-07
bool isVotedNetEnsembleActive() noexcept;

/// @brief Return true when every live (non-quarantined) voted `net.elf` replica exited with status zero.
/// @return Clean-exit status flag.
/// @satisfies VICTORIOS-REDUND-004-07
bool didVotedNetExitZero() noexcept;

/// @brief Stop any remaining un-exited voted `net.elf` replicas before AP drain at shutdown.
/// @satisfies VICTORIOS-REDUND-004-07
void shutdownUnpromotedVotedNetReplicas() noexcept;

/// @brief Execute a synchronous `Endpoint::call` with direct-handoff scheduling.
/// @satisfies VICTORIOS-REDUND-004-07
int64_t executeIpcCall(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability& cap,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept;

/// @brief Reclaim extra voted `net.elf` `EDAC`, scheduler, FPU, and `PML4` state after AP drain.
/// @satisfies VICTORIOS-REDUND-004-07
void reclaimVotedNetAfterDrain() noexcept;

/// @brief Plant fault bits silently into one readable server page for timer-scrub detection.
/// @param targetPml4 Target server address-space `PML4` physical address.
/// @return True when a tracked slot was corrupted cleanly.
/// @satisfies VICTORIOS-REDUND-005-06
bool plantServerUeForScrub(uint64_t targetPml4) noexcept;

/// @brief Inject a live scrub `EDAC UE` fault into voted `net.elf` voter slot `1` when armed.
/// @satisfies VICTORIOS-REDUND-005-06
void maybeInjectLiveVotedNetUeFault() noexcept;

/// @brief Inject a live scrub `CRC32C UE` fault into a child user process when armed.
/// @satisfies VICTORIOS-REDUND-005-06
void maybeInjectLiveUserSigBusFault() noexcept;

/// @brief Parameters used to launch live Active-Standby or `TMR` `vfs.elf` replicas.
/// @satisfies VICTORIOS-REDUND-005-06
struct VotedVfsLaunchSpec {
    /// @brief VFS server boot module descriptor.
    const victorios::boot::BootModule* vfsMod { nullptr };
    /// @brief Front-door endpoint ID held by `posix.elf`.
    uint64_t frontDoorEpId { 0ULL };
    /// @brief Real downstream `drv.elf` endpoint object ID.
    uint64_t drvEpId { 0ULL };
    /// @brief Real downstream `blk.elf` endpoint object ID.
    uint64_t blkEpId { 0ULL };
    /// @brief Primary `posix`-to-`vfs` shared buffer frame ID.
    uint64_t posixVfsFrameId { 0ULL };
    /// @brief Real `vfs`-to-`drv` shared buffer frame ID.
    uint64_t vfsDrvFrameId { 0ULL };
    /// @brief Real `vfs`-to-`blk` shared buffer frame ID.
    uint64_t vfsBlkFrameId { 0ULL };
    /// @brief Extra `posix`-to-`vfs` worker buffer frame IDs.
    uint64_t extraVfsFrameIds[victorios::ipc::kMaxServerWorkers - 1U] {};
};

/// @brief Provision isolated Active-Standby or `TMR` `vfs.elf` replicas when `group 3` configures `V + S >= 2`.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active user address-space helper.
/// @param spec Launch resources for the replicated VFS ensemble.
/// @return True when setup succeeded or replication is disabled by policy.
/// @satisfies VICTORIOS-REDUND-005-06
bool initVotedVfsReplicas(KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const VotedVfsLaunchSpec& spec) noexcept;

/// @brief Return the `ThreadControlBlock` bound to replicated `vfs.elf` slot `slot` (`0..3`).
/// @param slot Replica slot index (`0..3`).
/// @return Mutable thread control block reference.
/// @satisfies VICTORIOS-REDUND-005-06
victorios::sched::ThreadControlBlock& votedVfsThreadForSlot(uint8_t slot) noexcept;

/// @brief Return true atomically when live replicated `vfs.elf` IPC is active.
/// @return Active voted-VFS flag.
/// @satisfies VICTORIOS-REDUND-005-06
bool isVotedVfsActive() noexcept;

/// @brief Return true atomically when `epId` is the intercepted `vfs.elf` front door.
/// @param epId Candidate endpoint object ID.
/// @return True when `executeIpcCall` must route through `KernelVotedVfs.cpp`.
/// @satisfies VICTORIOS-REDUND-005-06
bool isVotedVfsFrontDoorEndpoint(uint64_t epId) noexcept;

/// @brief Return true atomically when `epId` is an outbound `drv`/`blk` proxy endpoint for `vfs.elf`.
/// @param epId Candidate endpoint object ID.
/// @return True when `executeIpcCall` must route through outbound replay.
/// @satisfies VICTORIOS-REDUND-005-06
bool isVotedVfsOutboundProxyEndpoint(uint64_t epId) noexcept;

/// @brief Return true when `pml4Phys` belongs to any active replicated `vfs.elf` slot.
/// @param pml4Phys Caller address-space `PML4` physical address.
/// @return True for deterministic entropy and frozen wall-clock reads.
/// @satisfies VICTORIOS-REDUND-005-11
bool isVotedVfsReplicaPml4(uint64_t pml4Phys) noexcept;

/// @brief Quarantine the replicated `vfs.elf` slot owning `pml4Phys` under `st.redundancyLock`.
/// @param st Global kernel state owning `redundancyLock` and `votedVfsProxy`.
/// @param pml4Phys Physical `PML4` address experiencing an uncorrectable `EDAC` fault.
/// @return Bitmask of the quarantined slot, or zero when unmatched.
/// @satisfies VICTORIOS-REDUND-005-06
uint8_t notifyVotedVfsEdacUeUnlocked(KernelState& st, uint64_t pml4Phys) noexcept VICTORIOS_REQUIRES(st.redundancyLock);

/// @brief Add extra replicated `vfs.elf` threads to the global scheduler.
/// @return True when all extra replicas were added cleanly.
/// @satisfies VICTORIOS-REDUND-005-11
bool registerVotedVfsInScheduler() noexcept;

/// @brief Intercept an outbound `drv.elf` or `blk.elf` IPC call from a replicated `vfs.elf` slot.
/// @param cur Calling `vfs.elf` replica thread.
/// @param cap Proxy endpoint capability snapshot.
/// @param reqCopy Request message payload.
/// @param kernelReply Output reply message payload.
/// @param allowGrant True when capability transfer is permitted.
/// @return Zero on success or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-005-11
int64_t executeVotedVfsOutboundCall(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability& cap,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept;

/// @brief Linearise, freeze wall clock, fan out, vote, and commit one synchronous `vfs.elf` IPC call.
/// @param cur Active caller thread (`posix.elf`).
/// @param cap Front-door endpoint capability snapshot.
/// @param reqCopy Request message payload.
/// @param kernelReply Output winning reply message.
/// @param allowGrant True when capability transfer is permitted (`IpcCall`).
/// @return Zero on success or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-005-11
int64_t executeVotedVfsCall(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability& cap,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept;

/// @brief Tear down any dissenting or EDAC-faulted replicated `vfs.elf` slots.
/// @satisfies VICTORIOS-REDUND-005-11
void serviceVotedVfsQuarantine() noexcept;

/// @brief Return true while any non-quarantined replicated `vfs.elf` slot has not yet exited.
/// @return Active voted-VFS ensemble flag.
/// @satisfies VICTORIOS-REDUND-005-11
bool isVotedVfsEnsembleActive() noexcept;

/// @brief Return true when every non-quarantined replicated `vfs.elf` slot exited with status zero.
/// @return Clean-exit status flag.
/// @satisfies VICTORIOS-REDUND-005-11
bool didVotedVfsExitZero() noexcept;

/// @brief Stop any remaining un-exited replicated `vfs.elf` threads before AP drain at shutdown.
/// @satisfies VICTORIOS-REDUND-005-11
void shutdownUnpromotedVotedVfsReplicas() noexcept;

/// @brief Inject a live scrub `EDAC UE` fault into a replicated `vfs.elf` slot when armed.
/// @satisfies VICTORIOS-REDUND-005-11
void maybeInjectLiveVotedVfsUeFault() noexcept;

/// @brief Reclaim extra replicated `vfs.elf` `EDAC`, scheduler, FPU, and `PML4` state after AP drain.
/// @satisfies VICTORIOS-REDUND-005-11
void reclaimVotedVfsAfterDrain() noexcept;

/// @brief Parameters used to launch the output-gated Hot-Standby `blk.elf` replica.
/// @satisfies VICTORIOS-REDUND-006-04
struct BlkStandbyLaunchSpec {
    /// @brief Block server boot module descriptor.
    const victorios::boot::BootModule* blkMod { nullptr };
    /// @brief Live endpoint ID serving `blk.elf` requests after promotion.
    uint64_t blkEpId { 0ULL };
    /// @brief Shared `vfs`-to-`blk` IPC buffer frame ID.
    uint64_t vfsBlkFrameId { 0ULL };
    /// @brief Read-only ramdisk module frame ID.
    uint64_t ramdiskFrameId { 0ULL };
};

/// @brief Spawn the output-gated Hot-Standby `blk.elf` replica when group `2` configures a standby.
/// @param userSpace Active user address-space helper.
/// @param spec Launch resources for the standby block server replica.
/// @return True when standby setup succeeded or was not requested by policy.
/// @satisfies VICTORIOS-REDUND-006-04
bool initBlkStandbyReplica(
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, const BlkStandbyLaunchSpec& spec) noexcept;

/// @brief Return the currently active `blk.elf` replica slot index (`0` or `1`).
/// @return Active replica slot index.
/// @satisfies VICTORIOS-REDUND-006-04
uint8_t activeBlkSlot() noexcept;

/// @brief Return the `ThreadControlBlock` bound to `blk.elf` replica slot `slot`.
/// @param slot Replica slot index (`0` or `1`).
/// @return Mutable thread control block reference.
/// @satisfies VICTORIOS-REDUND-006-04
victorios::sched::ThreadControlBlock& blkThreadForSlot(uint8_t slot) noexcept;

/// @brief Return true when the currently active `blk.elf` replica has exited.
/// @return Exited state flag for the active block server slot.
/// @satisfies VICTORIOS-REDUND-006-04
bool isActiveBlkExited() noexcept;

/// @brief Return true when the currently active `blk.elf` replica exited with status zero.
/// @return Clean-exit status flag for the active block server slot.
/// @satisfies VICTORIOS-REDUND-006-04
bool didActiveBlkExitZero() noexcept;

/// @brief Return true atomically when a Hot-Standby `blk.elf` replica is active for this `M6` pass.
/// @return Active block standby flag.
/// @satisfies VICTORIOS-REDUND-006-04
bool isBlkStandbyActive() noexcept;

/// @brief Return true atomically once Hot-Standby `blk.elf` owns `blkStandby.liveEpId`.
/// @return Promoted block standby flag.
/// @satisfies VICTORIOS-REDUND-006-04
bool isBlkStandbyPromoted() noexcept;

/// @brief Execute revoke-before-promote failover and bounded standby respawn for `blk.elf`.
/// @param userSpace Active user address-space helper used for standby respawn.
/// @satisfies VICTORIOS-REDUND-006-04
void serviceBlkStandbyFailover(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace) noexcept;

/// @brief Inject a live scrub `EDAC UE` fault into the quiescent Primary `blk.elf` when armed.
/// @satisfies VICTORIOS-REDUND-006-04
void maybeInjectLiveBlkUeFault() noexcept;

/// @brief Stop an unpromoted Hot-Standby `blk.elf` replica before APs drain at Milestone 6 shutdown.
/// @satisfies VICTORIOS-REDUND-006-07
void shutdownUnpromotedBlkStandby() noexcept;

/// @brief Reclaim standby `blk.elf` `EDAC`, scheduler, FPU, and `PML4` state after APs return to idle.
/// @satisfies VICTORIOS-REDUND-006-07
void reclaimBlkStandbyAfterDrain() noexcept;

/// @brief Return true when Milestone 6 server slot `i` (`0..4`) uses live redundancy supervision.
/// @param i Server slot index (`0..4`).
/// @return True when cold restart must skip slot `i`.
/// @satisfies VICTORIOS-REDUND-006-07
bool isM6SlotRedundancyManaged(size_t i) noexcept;

/// @brief Return true while the live redundancy ensemble for Milestone 6 slot `i` remains active.
/// @param i Managed server slot index (`0..4`).
/// @return True when at least one active replica has not exited.
/// @satisfies VICTORIOS-REDUND-006-07
bool isM6RedundancySlotActive(size_t i) noexcept;

/// @brief Return true when the live redundancy ensemble for Milestone 6 slot `i` exited zero.
/// @param i Managed server slot index (`0..4`).
/// @return Clean-exit status flag for slot `i`.
/// @satisfies VICTORIOS-REDUND-006-07
bool didM6RedundancySlotExitZero(size_t i) noexcept;

/// @brief Register all active live standby and voted replica threads in the global scheduler.
/// @return True when every active replica thread was scheduled cleanly.
/// @satisfies VICTORIOS-REDUND-006-07
bool registerM6RedundancyInScheduler() noexcept;

/// @brief Run live fault injection, standby failover, and voted quarantine checks on BSP ticks.
/// @param userSpace Active user address-space helper.
/// @satisfies VICTORIOS-REDUND-006-07
void serviceM6RedundancyAndFaults(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace) noexcept;

/// @brief Stop all unpromoted standby and voted replica threads before AP drain.
/// @satisfies VICTORIOS-REDUND-006-07
void shutdownM6RedundancyReplicas() noexcept;

/// @brief Reclaim all standby and voted replica state after APs drain at Milestone 6 exit.
/// @satisfies VICTORIOS-REDUND-006-07
void reclaimM6RedundancyAfterDrain() noexcept;

} // namespace victorios::kernel
