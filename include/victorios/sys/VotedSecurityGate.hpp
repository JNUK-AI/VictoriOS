#pragma once

#include "victorios/sys/RedundancyConfig.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Majority-voted security policy mutation gate enforcing `K`-of-`V` agreement.
namespace victorios::sys {

/// @brief Security policy domain targeted by a live configuration mutation.
/// @satisfies VICTORIOS-INTRUSION-001-02
enum class PolicyMutation : uint8_t {
    /// @brief No pending mutation.
    None = 0U,
    /// @brief Stateful firewall rule-set change.
    Firewall = 1U,
    /// @brief Active deployment posture change.
    Posture = 2U,
    /// @brief Root trust-store anchor update.
    TrustStore = 3U
};

/// @brief Compact voting state for one pending security policy mutation round.
/// @satisfies VICTORIOS-INTRUSION-001-02
struct VoteBallot {
    /// @brief Configured active voter count `V` (`1..4`).
    uint8_t voters { 3U };
    /// @brief Required strict majority quorum `K` (`1 <= K <= V`, `2*K > V`).
    uint8_t quorum { 2U };
    /// @brief Pending mutation category being voted on.
    PolicyMutation kind { PolicyMutation::None };
    /// @brief Candidate policy digest identifying the exact proposed change.
    uint64_t proposalDigest { 0ULL };
    /// @brief Per-voter bitmask tracking which replicas already voted.
    uint8_t voterMask { 0U };
    /// @brief Per-voter bitmask tracking replicas that submitted a dissenting digest.
    uint8_t dissentMask { 0U };
    /// @brief Accumulated agreeing ballots matching `proposalDigest`.
    uint8_t agreeCount { 0U };
    /// @brief True once `commitQuorumMutation` committed this round.
    bool committed { false };

    /// @brief Return true when `(voters, quorum)` forms a valid strict majority quorum.
    /// @return True when `1 <= quorum <= voters <= 4` and `2 * quorum > voters`.
    constexpr bool hasValidQuorum() const noexcept
    {
        const unsigned int v = static_cast<unsigned int>(voters);
        const unsigned int k = static_cast<unsigned int>(quorum);
        return (k >= 1U) && (k <= v) && (v <= kMaxRedundancyReplicas) && ((2U * k) > v);
    }
};

/// @brief Reset a policy voting round for a fresh mutation proposal.
/// @param ballot Ballot state to clear and arm.
/// @param kind Security policy mutation category.
/// @param digest Candidate policy digest bound to this round.
/// @satisfies VICTORIOS-INTRUSION-001-02
inline void resetVoteRound(VoteBallot& ballot, PolicyMutation kind, uint64_t digest) noexcept
{
    ballot.kind           = kind;
    ballot.proposalDigest = digest;
    ballot.voterMask      = 0U;
    ballot.dissentMask    = 0U;
    ballot.agreeCount     = 0U;
    ballot.committed      = false;
}

/// @brief Record one replica ballot for `ballot.proposalDigest`, rejecting duplicate or forged votes.
/// @param ballot Active vote round state.
/// @param voterId Zero-based replica voter index (`0..voters-1`).
/// @param digest Policy digest endorsed by this replica.
/// @return True when ballot was counted; false rejects duplicates, out-of-range IDs, or mismatched digests.
/// @satisfies VICTORIOS-INTRUSION-001-02
inline bool submitPolicyVote(VoteBallot& ballot, uint8_t voterId, uint64_t digest) noexcept
{
    if (!ballot.hasValidQuorum() || (ballot.kind == PolicyMutation::None) || ballot.committed) {
        return false;
    }
    if (voterId >= ballot.voters) {
        return false;
    }
    const uint8_t bit = static_cast<uint8_t>(1U << static_cast<unsigned int>(voterId));
    if ((static_cast<unsigned int>(ballot.voterMask) & static_cast<unsigned int>(bit)) != 0U) {
        return false;
    }
    if (digest != ballot.proposalDigest) {
        ballot.voterMask
            = static_cast<uint8_t>(static_cast<unsigned int>(ballot.voterMask) | static_cast<unsigned int>(bit));
        ballot.dissentMask
            = static_cast<uint8_t>(static_cast<unsigned int>(ballot.dissentMask) | static_cast<unsigned int>(bit));
        return false;
    }
    ballot.voterMask
        = static_cast<uint8_t>(static_cast<unsigned int>(ballot.voterMask) | static_cast<unsigned int>(bit));
    ballot.agreeCount += 1U;
    return true;
}

/// @brief Commit a pending security policy mutation only once strict `K`-of-`V` majority agrees.
/// @param ballot Active vote round state.
/// @return True when committed; false leaves live policy unchanged.
/// @satisfies VICTORIOS-INTRUSION-001-02
inline bool commitQuorumMutation(VoteBallot& ballot) noexcept
{
    if (!ballot.hasValidQuorum() || (ballot.kind == PolicyMutation::None) || ballot.committed) {
        return false;
    }
    if (ballot.agreeCount < ballot.quorum) {
        return false;
    }
    ballot.committed = true;
    return true;
}

} // namespace victorios::sys
