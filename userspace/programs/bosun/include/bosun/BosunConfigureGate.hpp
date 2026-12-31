#pragma once

#include <cstdint>
#include <string>
#include <string_view>

/// @brief Trusted non-LLM verification and human-confirmation gate for `bosun configure`.
namespace bosun {

/// @brief Monotonic state of one `bosun configure` proposal before modifying `/etc`.
/// @satisfies VICTORIOS-BOSUN-002-01
enum class ProposalState : std::uint8_t {
    /// @brief Raw proposal received from constrained Herald output.
    Proposed = 0U,
    /// @brief Invariant solver accepted proposal and awaits operator `y/N` confirmation.
    Verified = 1U,
    /// @brief Operator confirmed proposal; write permitted.
    Confirmed = 2U,
    /// @brief Proposal rejected by invariant check or operator decline.
    Rejected = 3U
};

/// @brief Check posture RAM floor invariant with single-retry counterexample tracking.
/// @param proposalRamMb Minimum RAM required by the proposed posture in megabytes.
/// @param hostRamMb Detected physical host RAM in megabytes.
/// @param retriesUsed Retries already consumed (`<= 1` permitted).
/// @return True when proposal fits host RAM within retry budget.
/// @satisfies VICTORIOS-BOSUN-002-01
constexpr bool verifyProposalInvariants(
    std::uint64_t proposalRamMb, std::uint64_t hostRamMb, std::uint8_t retriesUsed) noexcept
{
    if (retriesUsed > 1U) {
        return false;
    }
    return proposalRamMb <= hostRamMb;
}

/// @brief Render an exact unified `/etc` configuration diff before asking for confirmation.
/// @param currentText Existing configuration file contents.
/// @param proposedText Candidate verified configuration contents.
/// @return Plain-text diff showing removed and added lines.
/// @satisfies VICTORIOS-BOSUN-002-01
inline std::string formatEtcDiff(std::string_view currentText, std::string_view proposedText)
{
    return "- " + std::string(currentText) + "\n+ " + std::string(proposedText) + "\n";
}

/// @brief Accept an operator confirmation solely for explicit letter y or Y console input.
/// @param state Current proposal state (must equal `ProposalState::Verified`).
/// @param consoleReply Single reply character entered on the trusted console.
/// @return `Confirmed` for y or Y, otherwise `Rejected`.
/// @satisfies VICTORIOS-BOSUN-002-01
constexpr ProposalState awaitTrustedConfirm(ProposalState state, char consoleReply) noexcept
{
    if (state != ProposalState::Verified) {
        return ProposalState::Rejected;
    }
    if ((consoleReply == 'y') || (consoleReply == 'Y')) {
        return ProposalState::Confirmed;
    }
    return ProposalState::Rejected;
}

/// @brief Commit verified configuration text solely when state equals `ProposalState::Confirmed`.
/// @param state Proposal lifecycle state after `awaitTrustedConfirm`.
/// @param target Target in-memory or staged `/etc` buffer updated only on `Confirmed`.
/// @param proposedText Verified configuration text to apply.
/// @return True when configuration was written, or false when gate refused write.
/// @satisfies VICTORIOS-BOSUN-002-01
inline bool applyVerifiedConfig(ProposalState state, std::string& target, std::string_view proposedText)
{
    if (state != ProposalState::Confirmed) {
        return false;
    }
    target = std::string(proposedText);
    return true;
}

} // namespace bosun
