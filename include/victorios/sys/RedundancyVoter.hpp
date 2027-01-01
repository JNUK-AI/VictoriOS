#pragma once

#include "victorios/sys/RedundancyConfig.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Compact digest of one replica IPC reply submitted to the quorum voter.
/// @satisfies VICTORIOS-REDUND-001-02
struct VoteDigest {
    /// @brief Reply operation label.
    uint64_t label { 0ULL };
    /// @brief First four reply register words compared across voters.
    uint64_t regs[4] {};
    /// @brief Checksum of any attached shared-buffer reply payload.
    uint32_t payloadCrc32c { 0U };
    /// @brief Submitting replica index within the group.
    uint32_t replicaId { 0U };
    /// @brief True when this slot holds a completed reply for the active round.
    bool valid { false };

    /// @brief Compare reply label, register words, and payload checksum against `other`.
    /// @param other Peer reply digest.
    /// @return True when both digests are valid and carry identical output payloads.
    constexpr bool matchesPayload(const VoteDigest& other) const noexcept
    {
        if (!valid || !other.valid)
            return false;
        if ((label != other.label) || (payloadCrc32c != other.payloadCrc32c))
            return false;
        for (size_t i = 0U; i < 4U; ++i) {
            if (regs[i] != other.regs[i])
                return false;
        }
        return true;
    }
};

/// @brief Outcome produced by one deterministic redundancy voting round.
/// @satisfies VICTORIOS-REDUND-001-02
enum class VoteOutcome : uint8_t {
    /// @brief Insufficient valid replies arrived and quorum remains reachable.
    Pending = 0U,
    /// @brief A unique payload achieved at least `quorum` matching votes.
    Committed = 1U,
    /// @brief Replies diverged or fell short without achieving quorum.
    DivergedNoQuorum = 2U,
    /// @brief Quorum did not form; Simplex fallback selects one valid safety reply.
    SimplexFallback = 3U
};

/// @brief Result of evaluating a voting round across up to four replica replies.
/// @satisfies VICTORIOS-REDUND-001-02
struct VoteDecision {
    /// @brief Voting round verdict.
    VoteOutcome outcome { VoteOutcome::Pending };
    /// @brief Index of the selected winning reply when committed or in Simplex fallback.
    uint8_t winningIndex { 0U };
    /// @brief Number of valid replies matching `winningDigest`.
    uint8_t agreeCount { 0U };
    /// @brief Bitmask of valid replica indices agreeing with `winningDigest`.
    uint8_t agreeingMask { 0U };
    /// @brief Bitmask of valid replica indices dissenting from `winningDigest`.
    uint8_t dissentingMask { 0U };
    /// @brief Selected winning reply digest.
    VoteDigest winningDigest {};
};

/// @brief Deterministic strict-majority and lockstep voter for `(V, K, S)` redundancy groups.
/// @satisfies VICTORIOS-REDUND-001-02
class RedundancyVoter {
public:
    /// @brief Evaluate up to `voters` submitted replies against quorum threshold `quorum`.
    /// @param replies Fixed array of replica replies for the current voting round.
    /// @param voters Active voter count `V` (`1..4`).
    /// @param quorum Strict-majority quorum threshold `K` (`2 * K > V`).
    /// @param allowSimplex True to fall back to Simplex when quorum cannot form.
    /// @param finalRound True when all absent/invalid slots are terminal failures (`remaining = 0`).
    /// @return Deterministic `VoteDecision` naming winner and dissenting replicas.
    static constexpr VoteDecision evaluate(const VoteDigest (&replies)[kMaxRedundancyReplicas], uint8_t voters,
        uint8_t quorum, bool allowSimplex, bool finalRound = false) noexcept
    {
        VoteDecision decision {};
        if (!RedundancyConfigParser::isValidTuple(voters, quorum, 0U)) {
            decision.outcome = VoteOutcome::DivergedNoQuorum;
            return decision;
        }
        const uint8_t validCount = countValid(replies, voters);
        if (findQuorumWinner(replies, voters, quorum, decision)) {
            if (finalRound) {
                markInvalidDissenting(replies, voters, decision);
            }
            return decision;
        }
        if (validCount < quorum) {
            return resolveInsufficientReplies(replies, voters, allowSimplex, finalRound, validCount);
        }
        // Check whether remaining absent voters could still achieve quorum.
        const uint8_t remaining = finalRound ? static_cast<uint8_t>(0U) : static_cast<uint8_t>(voters - validCount);
        const uint8_t maxAgree  = maxClusterCount(replies, voters);
        if ((static_cast<uint32_t>(maxAgree) + static_cast<uint32_t>(remaining)) >= static_cast<uint32_t>(quorum)) {
            decision.outcome = VoteOutcome::Pending;
            return decision;
        }
        markAllValidDissenting(replies, voters, decision);
        if (finalRound) {
            markInvalidDissenting(replies, voters, decision);
        }
        if (allowSimplex && (validCount >= 1U)) {
            decision.outcome = VoteOutcome::SimplexFallback;
            selectFirstValid(replies, voters, decision);
        } else {
            decision.outcome = VoteOutcome::DivergedNoQuorum;
        }
        return decision;
    }

private:
    /// @brief Resolve rounds where fewer than `quorum` valid replies arrived.
    /// @param replies Fixed array of replica replies.
    /// @param voters Active voter count `V`.
    /// @param allowSimplex True to fall back to Simplex when at least one valid reply exists.
    /// @param finalRound True when invalid slots are terminal failures.
    /// @param validCount Count of valid replies among `[0, voters)`.
    /// @return Final or pending `VoteDecision`.
    static constexpr VoteDecision resolveInsufficientReplies(const VoteDigest (&replies)[kMaxRedundancyReplicas],
        uint8_t voters, bool allowSimplex, bool finalRound, uint8_t validCount) noexcept
    {
        VoteDecision decision {};
        if (allowSimplex && (validCount >= 1U)) {
            decision.outcome = VoteOutcome::SimplexFallback;
            selectFirstValid(replies, voters, decision);
            if (finalRound) {
                markInvalidDissenting(replies, voters, decision);
            }
            return decision;
        }
        if (finalRound) {
            decision.outcome = VoteOutcome::DivergedNoQuorum;
            markAllValidDissenting(replies, voters, decision);
            markInvalidDissenting(replies, voters, decision);
            return decision;
        }
        decision.outcome = VoteOutcome::Pending;
        return decision;
    }

    /// @brief Mark every invalid slot in `[0, voters)` as dissenting on terminal rounds.
    /// @param replies Fixed array of replica replies.
    /// @param voters Active voter count `V`.
    /// @param decision Decision record receiving invalid slot bits in `dissentingMask`.
    static constexpr void markInvalidDissenting(
        const VoteDigest (&replies)[kMaxRedundancyReplicas], uint8_t voters, VoteDecision& decision) noexcept
    {
        unsigned int mask = static_cast<unsigned int>(decision.dissentingMask);
        for (uint8_t i = 0U; i < voters; ++i) {
            if (!replies[i].valid) {
                mask |= (1U << static_cast<unsigned int>(i));
            }
        }
        decision.dissentingMask = static_cast<uint8_t>(mask);
    }
    /// @brief Count valid replies among indices `[0, voters)`.
    /// @param replies Reply digest array.
    /// @param voters Active voter count.
    /// @return Count of valid replies.
    static constexpr uint8_t countValid(const VoteDigest (&replies)[kMaxRedundancyReplicas], uint8_t voters) noexcept
    {
        uint8_t count = 0U;
        for (uint8_t i = 0U; i < voters; ++i) {
            if (replies[i].valid)
                ++count;
        }
        return count;
    }

    /// @brief Compute the largest matching cluster size among valid replies.
    /// @param replies Reply digest array.
    /// @param voters Active voter count.
    /// @return Maximum number of identical valid replies.
    static constexpr uint8_t maxClusterCount(
        const VoteDigest (&replies)[kMaxRedundancyReplicas], uint8_t voters) noexcept
    {
        uint8_t best = 0U;
        for (uint8_t i = 0U; i < voters; ++i) {
            if (!replies[i].valid)
                continue;
            uint8_t matches = 0U;
            for (uint8_t j = 0U; j < voters; ++j) {
                if (replies[i].matchesPayload(replies[j]))
                    ++matches;
            }
            if (matches > best)
                best = matches;
        }
        return best;
    }

    /// @brief Find a unique cluster meeting `quorum` and fill `decision` masks.
    /// @param replies Reply digest array.
    /// @param voters Active voter count.
    /// @param quorum Quorum threshold `K`.
    /// @param decision Output decision updated on commit.
    /// @return True when a quorum winner exists.
    static constexpr bool findQuorumWinner(const VoteDigest (&replies)[kMaxRedundancyReplicas], uint8_t voters,
        uint8_t quorum, VoteDecision& decision) noexcept
    {
        for (uint8_t i = 0U; i < voters; ++i) {
            if (!replies[i].valid)
                continue;
            unsigned int agreeMask   = 0U;
            unsigned int dissentMask = 0U;
            uint8_t matches          = 0U;
            for (uint8_t j = 0U; j < voters; ++j) {
                if (!replies[j].valid)
                    continue;
                const unsigned int bit = 1U << static_cast<unsigned int>(j);
                if (replies[i].matchesPayload(replies[j])) {
                    agreeMask |= bit;
                    ++matches;
                } else {
                    dissentMask |= bit;
                }
            }
            if (matches >= quorum) {
                decision.outcome        = VoteOutcome::Committed;
                decision.winningIndex   = i;
                decision.agreeCount     = matches;
                decision.agreeingMask   = static_cast<uint8_t>(agreeMask);
                decision.dissentingMask = static_cast<uint8_t>(dissentMask);
                decision.winningDigest  = replies[i];
                return true;
            }
        }
        return false;
    }

    /// @brief Mark every valid reply index as dissenting when divergence prevents quorum.
    /// @param replies Reply digest array.
    /// @param voters Active voter count.
    /// @param decision Output decision updated with `dissentingMask`.
    static constexpr void markAllValidDissenting(
        const VoteDigest (&replies)[kMaxRedundancyReplicas], uint8_t voters, VoteDecision& decision) noexcept
    {
        unsigned int mask = 0U;
        for (uint8_t i = 0U; i < voters; ++i) {
            if (replies[i].valid)
                mask |= (1U << static_cast<unsigned int>(i));
        }
        decision.dissentingMask = static_cast<uint8_t>(mask);
    }

    /// @brief Select the first valid reply as the Simplex fallback candidate.
    /// @param replies Reply digest array.
    /// @param voters Active voter count.
    /// @param decision Output decision populated with the selected reply.
    static constexpr void selectFirstValid(
        const VoteDigest (&replies)[kMaxRedundancyReplicas], uint8_t voters, VoteDecision& decision) noexcept
    {
        for (uint8_t i = 0U; i < voters; ++i) {
            if (replies[i].valid) {
                decision.winningIndex  = i;
                decision.agreeCount    = 1U;
                decision.agreeingMask  = static_cast<uint8_t>(1U << static_cast<unsigned int>(i));
                decision.winningDigest = replies[i];
                return;
            }
        }
    }
};

} // namespace victorios::sys
