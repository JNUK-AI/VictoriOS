#pragma once

#include "victorios/mm/EdacConfig.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Lifecycle phase of an Active-Standby driver replica pair.
/// @satisfies VICTORIOS-REDUND-002-03
enum class FailoverPhase : uint8_t {
    /// @brief No live standby replica is armed.
    Inactive = 0U,
    /// @brief Primary serves live requests while Standby waits with a closed gate.
    Armed = 1U,
    /// @brief Primary output gate is revoked; controller waits for Primary off-CPU drain.
    RevokingPrimary = 2U,
    /// @brief Standby owns the live endpoint and hardware output capabilities.
    Promoted = 3U,
    /// @brief Unpromoted Standby is stopping and awaiting off-CPU drain before reclamation.
    ShuttingDown = 4U
};

/// @brief Concrete kernel action returned by `StandbyFailoverController` transitions.
/// @satisfies VICTORIOS-REDUND-002-03
enum class FailoverStep : uint8_t {
    /// @brief No state transition required on this tick.
    None = 0U,
    /// @brief Revoke Primary endpoint and device capabilities and stop the Primary thread.
    RevokePrimary = 1U,
    /// @brief Primary still executes on a CPU or owns live siblings; defer promotion.
    WaitPrimaryOffCpu = 2U,
    /// @brief Primary drained off-CPU; open Standby output gate and wake Standby.
    PromoteStandby = 3U,
    /// @brief Unlink and exit an unpromoted Standby replica.
    StopStandby = 4U,
    /// @brief Standby still executes on a CPU; defer `PML4` reclamation.
    WaitStandbyOffCpu = 5U,
    /// @brief Standby drained off-CPU; reclaim address space and reset controller state.
    ReclaimStandby = 6U
};

/// @brief Maximum automatic Hot-Standby respawns permitted per Active-Standby session.
/// @satisfies VICTORIOS-REDUND-002-03
inline constexpr uint32_t kMaxStandbyRespawns = 4U;

/// @brief Live fault-injection detection path requested by `etc/edac_fault_inject`.
/// @satisfies VICTORIOS-REDUND-002-03
enum class LiveFaultInjectMode : uint8_t {
    /// @brief Live Primary `drv.elf` fault injection is disabled.
    None = 0U,
    /// @brief Inject silently into a readable page so the timer-interrupt scrubber detects `UE`.
    Scrub = 1U,
    /// @brief Seal and corrupt an active writable page so Ring-3 `#PF` detects `UE`.
    PageFault = 2U,
    /// @brief Stall Primary `drv.elf` while idle to trigger heartbeat watchdog expiry.
    IdleStall = 3U,
    /// @brief Stall Primary `drv.elf` mid-`IPC` to trigger in-flight watchdog expiry.
    InflightStall = 4U,
    /// @brief Inject two sequential scrub `UE` faults to prove respawned standby failover.
    DoubleScrub = 5U,
    /// @brief Inject silent data corruption into one live Lockstep `(2, 2, 1)` voter reply.
    VoteLockstep = 6U,
    /// @brief Inject silent data corruption into one live `TMR` `(3, 2, 1)` voter reply.
    VoteTmr = 7U,
    /// @brief Inject a live scrub `EDAC UE` fault into voted `net.elf` voter slot `1`.
    NetEdacUe = 8U,
    /// @brief Inject a live scrub `CRC32C UE` fault into a child user process for `SIGBUS` containment.
    UserSigBus = 9U,
    /// @brief Inject a live scrub `EDAC UE` fault into Active-Standby `(1, 1, 1)` `vfs.elf` primary slot `0`.
    VfsStandbyUe = 10U,
    /// @brief Inject silent data corruption into one live `TMR` `(3, 2, 1)` `vfs.elf` voter reply.
    VfsTmrSdc = 11U,
    /// @brief Inject a live scrub `EDAC UE` fault into `TMR` `(3, 2, 1)` `vfs.elf` voter slot `1`.
    VfsTmrUe = 12U,
    /// @brief Inject a live scrub `EDAC UE` fault into Active-Standby `(1, 1, 1)` `blk.elf` primary.
    BlkScrub = 13U,
    /// @brief Stall Primary `blk.elf` while idle to trigger heartbeat watchdog expiry.
    BlkIdleStall = 14U,
    /// @brief Stall Primary `blk.elf` mid-`IPC` to trigger in-flight watchdog expiry.
    BlkInflightStall = 15U,
    /// @brief Inject a live scrub `EDAC UE` fault into Active-Standby `(1, 1, 1)` `posix.elf` primary.
    PosixStandbyUe = 16U,
    /// @brief Inject a live single-bit `SECDED CE` fault into a Ring-3 server page to verify live migration.
    CeMigrate = 17U
};

/// @brief Return true when `view` matches the null-terminated literal `lit` exactly.
/// @param view Candidate character view.
/// @param lit Null-terminated ASCII literal.
/// @return True on exact length and byte equality.
/// @satisfies VICTORIOS-REDUND-002-03
constexpr bool faultModeEquals(victorios::types::StringView view, const char* lit) noexcept
{
    size_t i = 0U;
    while ((i < view.size()) && (lit[i] != '\0')) {
        if (view[i] != lit[i]) {
            return false;
        }
        ++i;
    }
    return (i == view.size()) && (lit[i] == '\0');
}

/// @brief Return true for ASCII whitespace trimmed around `etc/edac_fault_inject` mode tokens.
/// @param ch Input character.
/// @return True for space, tab, carriage return, or newline.
/// @satisfies VICTORIOS-REDUND-002-03
constexpr bool isFaultModeWhitespace(char ch) noexcept
{
    return (ch == ' ') || (ch == '\t') || (ch == '\r') || (ch == '\n');
}

/// @brief Parse the trimmed mode token from `etc/edac_fault_inject`.
/// @param payload Raw file contents from `ramdisk.tar`.
/// @return Parsed `LiveFaultInjectMode`, defaulting to `Scrub` for unknown tokens.
/// @satisfies VICTORIOS-REDUND-002-03
constexpr LiveFaultInjectMode parseLiveFaultInjectMode(victorios::types::StringView payload) noexcept
{
    size_t begin = 0U;
    size_t end   = payload.size();
    while ((begin < end) && isFaultModeWhitespace(payload[begin])) {
        ++begin;
    }
    while ((end > begin) && isFaultModeWhitespace(payload[end - 1U])) {
        --end;
    }
    const victorios::types::StringView trimmed(payload.data() + begin, end - begin);
    struct ModeToken {
        const char* token;
        LiveFaultInjectMode mode;
    };
    constexpr ModeToken kTokens[] {
        { "pf", LiveFaultInjectMode::PageFault },
        { "page_fault", LiveFaultInjectMode::PageFault },
        { "idle_stall", LiveFaultInjectMode::IdleStall },
        { "heartbeat_stall", LiveFaultInjectMode::IdleStall },
        { "inflight_stall", LiveFaultInjectMode::InflightStall },
        { "double_scrub", LiveFaultInjectMode::DoubleScrub },
        { "vote_lockstep", LiveFaultInjectMode::VoteLockstep },
        { "vote_tmr", LiveFaultInjectMode::VoteTmr },
        { "net_edac_ue", LiveFaultInjectMode::NetEdacUe },
        { "user_sigbus", LiveFaultInjectMode::UserSigBus },
        { "vfs_standby_ue", LiveFaultInjectMode::VfsStandbyUe },
        { "vfs_tmr_sdc", LiveFaultInjectMode::VfsTmrSdc },
        { "vfs_tmr_ue", LiveFaultInjectMode::VfsTmrUe },
        { "blk_scrub", LiveFaultInjectMode::BlkScrub },
        { "blk_idle_stall", LiveFaultInjectMode::BlkIdleStall },
        { "blk_inflight_stall", LiveFaultInjectMode::BlkInflightStall },
        { "posix_standby_ue", LiveFaultInjectMode::PosixStandbyUe },
        { "ce_migrate", LiveFaultInjectMode::CeMigrate },
    };
    for (const ModeToken& entry : kTokens) {
        if (faultModeEquals(trimmed, entry.token)) {
            return entry.mode;
        }
    }
    return LiveFaultInjectMode::Scrub;
}

/// @brief Return true when a software `EDAC` codec supports live uncorrectable fault injection.
/// @param codec Active page codec tier.
/// @return True for `SecDed64`, `Crc32c`, and `ReplicaCrc`.
/// @satisfies VICTORIOS-REDUND-002-03
constexpr bool isCorruptibleEdacCodec(victorios::mm::EdacCodec codec) noexcept
{
    return (codec == victorios::mm::EdacCodec::SecDed64) || (codec == victorios::mm::EdacCodec::Crc32c)
        || (codec == victorios::mm::EdacCodec::ReplicaCrc);
}

/// @brief Decide whether an uncorrectable `EDAC` error must panic the kernel.
/// @param policy Configured uncorrectable error action policy.
/// @param cutoverTriggered True when a redundancy group initiated failover for the faulting address space.
/// @return True only when policy is `Panic` and no redundancy cutover absorbed the fault.
/// @satisfies VICTORIOS-REDUND-002-03
constexpr bool shouldPanicOnEdacUe(victorios::mm::EdacUePolicy policy, bool cutoverTriggered) noexcept
{
    return (policy == victorios::mm::EdacUePolicy::Panic) && !cutoverTriggered;
}

/// @brief Pure state machine enforcing revoke-before-promote and off-CPU reclamation for Active-Standby failover.
/// @satisfies VICTORIOS-REDUND-002-04
class StandbyFailoverController {
public:
    /// @brief Construct an inactive failover controller.
    constexpr StandbyFailoverController() noexcept = default;

    /// @brief Reset all phase, address-space, slot, and fault flags back to `Inactive`.
    constexpr void reset() noexcept
    {
        m_phase         = FailoverPhase::Inactive;
        m_primaryPml4   = 0ULL;
        m_standbyPml4   = 0ULL;
        m_activeSlot    = 0U;
        m_respawnCount  = 0U;
        m_uePending     = false;
        m_ueTriggered   = false;
        m_crashReported = false;
    }

    /// @brief Arm failover supervision for a disjoint Primary and Standby `PML4` pair.
    /// @param primaryPml4 Non-zero physical `PML4` of the Primary replica.
    /// @param standbyPml4 Non-zero physical `PML4` of the Standby replica.
    /// @return True when armed cleanly, or false on zero or aliased address spaces.
    constexpr bool arm(uint64_t primaryPml4, uint64_t standbyPml4) noexcept
    {
        if ((primaryPml4 == 0ULL) || (standbyPml4 == 0ULL) || (primaryPml4 == standbyPml4)) {
            return false;
        }
        m_phase         = FailoverPhase::Armed;
        m_primaryPml4   = primaryPml4;
        m_standbyPml4   = standbyPml4;
        m_activeSlot    = 0U;
        m_respawnCount  = 0U;
        m_uePending     = false;
        m_ueTriggered   = false;
        m_crashReported = false;
        return true;
    }

    /// @brief Record an uncorrectable `EDAC` fault against the armed Primary `PML4`.
    /// @param faultingPml4 Physical `PML4` address experiencing the uncorrectable fault.
    /// @return True when the fault matches the armed Primary and triggers failover.
    constexpr bool notifyEdacUe(uint64_t faultingPml4) noexcept
    {
        if ((m_phase != FailoverPhase::Armed) || (faultingPml4 == 0ULL) || (faultingPml4 != m_primaryPml4)) {
            return false;
        }
        m_uePending   = true;
        m_ueTriggered = true;
        return true;
    }

    /// @brief Record an idle heartbeat or in-flight IPC timeout against the armed Primary `PML4`.
    /// @param faultingPml4 Physical `PML4` address whose watchdog expired.
    /// @return True when the expiry matches the armed Primary and triggers failover.
    constexpr bool notifyHeartbeatTimeout(uint64_t faultingPml4) noexcept
    {
        return notifyEdacUe(faultingPml4);
    }

    /// @brief Advance Active-Standby failover by one supervisory tick.
    /// @param primaryCrashExited True when Primary exited with non-zero status.
    /// @param primaryOnCpu True when Primary or a sibling still executes on a logical CPU.
    /// @param outReportCrashFault Output set true once when non-`UE` crash reporting is required.
    /// @return Required kernel action for this tick.
    constexpr FailoverStep pollFailover(bool primaryCrashExited, bool primaryOnCpu, bool& outReportCrashFault) noexcept
    {
        outReportCrashFault = false;
        if (m_phase == FailoverPhase::Armed) {
            if (!m_uePending && !primaryCrashExited) {
                return FailoverStep::None;
            }
            m_phase = FailoverPhase::RevokingPrimary;
            if (!m_ueTriggered && !m_crashReported) {
                m_crashReported     = true;
                outReportCrashFault = true;
            }
            return FailoverStep::RevokePrimary;
        }
        if (m_phase == FailoverPhase::RevokingPrimary) {
            if (primaryOnCpu) {
                return FailoverStep::WaitPrimaryOffCpu;
            }
            m_activeSlot    = static_cast<uint8_t>(1U - m_activeSlot);
            m_primaryPml4   = m_standbyPml4;
            m_standbyPml4   = 0ULL;
            m_phase         = FailoverPhase::Promoted;
            m_uePending     = false;
            m_ueTriggered   = false;
            m_crashReported = false;
            return FailoverStep::PromoteStandby;
        }
        return FailoverStep::None;
    }

    /// @brief Return true when a promoted replica is eligible for bounded standby respawn.
    /// @return True when phase is `Promoted`, standby is absent, and respawn budget remains.
    constexpr bool canRespawnStandby() const noexcept
    {
        return (m_phase == FailoverPhase::Promoted) && (m_primaryPml4 != 0ULL) && (m_standbyPml4 == 0ULL)
            && (m_respawnCount < kMaxStandbyRespawns);
    }

    /// @brief Re-arm a freshly spawned standby replica on a disjoint `PML4`.
    /// @param newStandbyPml4 Non-zero physical `PML4` of the replacement standby.
    /// @return True when re-armed cleanly, or false on invalid state or aliased `PML4`.
    constexpr bool completeStandbyRespawn(uint64_t newStandbyPml4) noexcept
    {
        if (!canRespawnStandby() || (newStandbyPml4 == 0ULL) || (newStandbyPml4 == m_primaryPml4)) {
            return false;
        }
        m_standbyPml4   = newStandbyPml4;
        m_phase         = FailoverPhase::Armed;
        m_uePending     = false;
        m_ueTriggered   = false;
        m_crashReported = false;
        ++m_respawnCount;
        return true;
    }

    /// @brief Advance shutdown reclamation for an unpromoted Standby replica.
    /// @param standbyOnCpu True when Standby still executes on a logical CPU.
    /// @return Required kernel shutdown action for this tick.
    constexpr FailoverStep pollShutdown(bool standbyOnCpu) noexcept
    {
        if (m_phase == FailoverPhase::Armed) {
            m_phase = FailoverPhase::ShuttingDown;
            return FailoverStep::StopStandby;
        }
        if (m_phase == FailoverPhase::ShuttingDown) {
            if (standbyOnCpu) {
                return FailoverStep::WaitStandbyOffCpu;
            }
            reset();
            return FailoverStep::ReclaimStandby;
        }
        return FailoverStep::None;
    }

    /// @brief Return true when a Standby replica is armed, transitioning, or promoted.
    /// @return Active supervision flag.
    constexpr bool isActive() const noexcept
    {
        return m_phase != FailoverPhase::Inactive;
    }

    /// @brief Return true once Standby has taken over the live endpoint.
    /// @return Promoted state flag.
    constexpr bool isPromoted() const noexcept
    {
        return m_phase == FailoverPhase::Promoted;
    }

    /// @brief Return the current failover state-machine phase.
    /// @return Active `FailoverPhase` value.
    constexpr FailoverPhase phase() const noexcept
    {
        return m_phase;
    }

    /// @brief Return the currently active replica slot (`0` or `1`).
    /// @return Active slot index.
    constexpr uint8_t activeSlot() const noexcept
    {
        return m_activeSlot;
    }

    /// @brief Return the peer standby replica slot (`1` or `0`).
    /// @return Standby slot index.
    constexpr uint8_t standbySlot() const noexcept
    {
        return static_cast<uint8_t>(1U - m_activeSlot);
    }

    /// @brief Return total completed standby respawns in this session.
    /// @return Respawn count in `[0, kMaxStandbyRespawns]`.
    constexpr uint32_t respawnCount() const noexcept
    {
        return m_respawnCount;
    }

    /// @brief Return the armed Primary `PML4` physical address.
    /// @return Primary `PML4` address, or zero when inactive.
    constexpr uint64_t primaryPml4() const noexcept
    {
        return m_primaryPml4;
    }

    /// @brief Return the armed Standby `PML4` physical address.
    /// @return Standby `PML4` address, or zero when inactive.
    constexpr uint64_t standbyPml4() const noexcept
    {
        return m_standbyPml4;
    }

private:
    /// @brief Current failover lifecycle phase.
    FailoverPhase m_phase { FailoverPhase::Inactive };
    /// @brief Physical `PML4` address of the armed Primary replica.
    uint64_t m_primaryPml4 { 0ULL };
    /// @brief Physical `PML4` address of the armed Standby replica.
    uint64_t m_standbyPml4 { 0ULL };
    /// @brief Currently active replica slot index (`0` or `1`).
    uint8_t m_activeSlot { 0U };
    /// @brief Completed standby respawns inside the current session.
    uint32_t m_respawnCount { 0U };
    /// @brief True while an `EDAC` `UE` cutover awaits completion.
    bool m_uePending { false };
    /// @brief True when the current cutover originated from `EDAC` `UE`.
    bool m_ueTriggered { false };
    /// @brief True once a non-`UE` crash fault was reported to `RedundancyGroupTable`.
    bool m_crashReported { false };
};

} // namespace victorios::sys
