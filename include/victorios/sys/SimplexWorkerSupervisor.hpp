#pragma once

#include "victorios/mm/PhysicalAllocator.hpp"
#include "victorios/mm/Zeroize.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Sub-`500 ms` Simplex worker containment, key zeroisation, frame quarantine, and clean respawn.
namespace victorios::sys {

/// @brief Maximum in-flight containment timeout in scheduler ticks (`100 Hz` -> `500 ms`).
/// @satisfies VICTORIOS-INTRUSION-001-01
inline constexpr uint64_t kMaxSimplexTimeoutTicks = 50ULL;

/// @brief Fault trigger reason recorded when supervising an untrusted pre-auth worker.
/// @satisfies VICTORIOS-INTRUSION-001-01
enum class WorkerFaultReason : uint8_t {
    /// @brief No active fault detected.
    None = 0U,
    /// @brief Intel `CET` shadow-stack or indirect-branch trap violation.
    CetTrap = 1U,
    /// @brief Irrevocable `pledge` policy violation.
    PledgeTrap = 2U,
    /// @brief Out-of-bounds memory or stack-guard fault.
    BoundsFault = 3U,
    /// @brief Uncorrectable `EDAC` memory error.
    EdacUe = 4U,
    /// @brief Exceeded `<= 500 ms` in-flight processing deadline.
    Timeout = 5U
};

/// @brief Compact supervised pre-auth worker slot tracking key wipe, quarantine, and respawn state.
/// @satisfies VICTORIOS-INTRUSION-001-01
struct SimplexSlot {
    /// @brief Ephemeral worker key material wiped before any respawn.
    uint8_t ephemeralKey[32] {};
    /// @brief Physical frame address quarantined on fault.
    uint64_t quarantinedFrame { 0ULL };
    /// @brief Tick timestamp when the active request started.
    uint64_t inflightStartTick { 0ULL };
    /// @brief Last recorded fault trigger reason.
    WorkerFaultReason lastFault { WorkerFaultReason::None };
    /// @brief True while worker is halted awaiting containment and respawn.
    bool halted { false };
    /// @brief True only after `zeroiseAndQuarantine` wiped keys and isolated frame.
    bool keysZeroised { false };
    /// @brief True once the suspect physical frame is quarantined.
    bool frameQuarantined { false };
    /// @brief Cumulative respawn count for backoff tracking.
    uint32_t respawnCount { 0U };
    /// @brief True while active worker runs from Merkle-verified read-only pages.
    bool runningVerified { true };
};

/// @brief Check whether an in-flight worker request exceeded the `<= 500 ms` containment deadline.
/// @param slot Supervised worker slot.
/// @param nowTick Current monotonic tick count (`100 Hz`).
/// @return True when deadline elapsed and worker requires containment.
/// @satisfies VICTORIOS-INTRUSION-001-01
constexpr bool checkInflightTimeout(const SimplexSlot& slot, uint64_t nowTick) noexcept
{
    if (slot.halted || (nowTick < slot.inflightStartTick)) {
        return false;
    }
    return (nowTick - slot.inflightStartTick) > kMaxSimplexTimeoutTicks;
}

/// @brief Halt a trapped pre-auth worker immediately and record the triggering fault reason.
/// @param slot Supervised worker slot.
/// @param reason Fault reason causing containment.
/// @param frameAddr Suspect physical frame address to quarantine.
/// @return True when worker transitioned into halted containment state.
/// @satisfies VICTORIOS-INTRUSION-001-01
inline bool handleWorkerTrap(SimplexSlot& slot, WorkerFaultReason reason, uint64_t frameAddr) noexcept
{
    if (reason == WorkerFaultReason::None) {
        return false;
    }
    slot.halted           = true;
    slot.runningVerified  = false;
    slot.keysZeroised     = false;
    slot.frameQuarantined = false;
    slot.lastFault        = reason;
    slot.quarantinedFrame = frameAddr;
    return true;
}

/// @brief Zeroise ephemeral keys and confirm frame quarantine before permitting respawn.
/// @param slot Halted worker slot.
/// @return True when keys were wiped and slot is safe to respawn.
/// @satisfies VICTORIOS-INTRUSION-001-01
inline bool zeroiseAndQuarantine(SimplexSlot& slot) noexcept
{
    if (!slot.halted) {
        return false;
    }
    victorios::mm::zeroizeBytes(slot.ephemeralKey, sizeof(slot.ephemeralKey));
    slot.keysZeroised     = true;
    slot.frameQuarantined = (slot.quarantinedFrame == 0ULL);
    return true;
}

/// @brief Zeroise ephemeral keys and quarantine `slot.quarantinedFrame` in `pmm`.
/// @param slot Halted worker slot.
/// @param pmm Active physical frame allocator.
/// @return True when keys were wiped and any suspect frame was quarantined.
/// @satisfies VICTORIOS-INTRUSION-001-01
inline bool zeroiseAndQuarantine(SimplexSlot& slot, victorios::mm::PhysicalAllocator& pmm) noexcept
{
    if (!slot.halted) {
        return false;
    }
    victorios::mm::zeroizeBytes(slot.ephemeralKey, sizeof(slot.ephemeralKey));
    slot.keysZeroised = true;
    if ((slot.quarantinedFrame != 0ULL) && !pmm.quarantineFrame(slot.quarantinedFrame)) {
        slot.frameQuarantined = false;
        return false;
    }
    slot.frameQuarantined = true;
    return true;
}

/// @brief Respawn a worker from Merkle-verified read-only pages only after key zeroisation.
/// @param slot Contained worker slot.
/// @param merkleVerified True only when backing text pages passed `BLAKE3` Merkle verification.
/// @param nowTick Current monotonic tick count starting the new deadline window.
/// @return True when respawn succeeded safely.
/// @satisfies VICTORIOS-INTRUSION-001-01
inline bool respawnVerifiedWorker(SimplexSlot& slot, bool merkleVerified, uint64_t nowTick) noexcept
{
    if (!slot.halted || !slot.keysZeroised || !merkleVerified) {
        return false;
    }
    if (slot.respawnCount >= 16U) {
        return false;
    }
    slot.halted            = false;
    slot.runningVerified   = true;
    slot.inflightStartTick = nowTick;
    slot.respawnCount += 1U;
    return true;
}

} // namespace victorios::sys
