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

/// @brief Return true when `text[idx]` starts a 2-byte UTF-8 `C1` control sequence (`U+0080..U+009F`).
/// @param text Input text slice.
/// @param idx Current byte offset.
/// @return True when `text[idx..idx+1]` encodes a `C1` control byte.
/// @satisfies VICTORIOS-BOSUN-002-01
constexpr bool isUtf8C1Lead(std::string_view text, std::size_t idx) noexcept
{
    if ((idx + 1U) >= text.size()) {
        return false;
    }
    const auto b0 = static_cast<unsigned char>(text[idx]);
    const auto b1 = static_cast<unsigned char>(text[idx + 1U]);
    return (b0 == 0xC2U) && (b1 >= 0x80U) && (b1 <= 0x9FU);
}

/// @brief Return true when `b` is a disallowed control byte (`< 0x20` except tab, `DEL`, or 8-bit `C1`).
/// @param b Candidate byte.
/// @return True when diff output replaces `b`.
/// @satisfies VICTORIOS-BOSUN-002-01
constexpr bool isControlByte(unsigned char b) noexcept
{
    return ((b < 0x20U) && (b != '\t')) || (b == 0x7FU) || ((b >= 0x80U) && (b <= 0x9FU));
}

/// @brief Append one line-prefixed sanitised diff block stripping terminal control escapes.
/// @param out Destination diff text buffer.
/// @param prefix Line prefix (`"- "` or `"+ "`).
/// @param text Raw configuration text.
/// @satisfies VICTORIOS-BOSUN-002-01
inline void appendSanitisedDiffLines(std::string& out, std::string_view prefix, std::string_view text)
{
    out.append(prefix);
    for (std::size_t i = 0U; i < text.size(); ++i) {
        const unsigned char b = static_cast<unsigned char>(text[i]);
        if (b == '\n') {
            out.push_back('\n');
            if ((i + 1U) < text.size()) {
                out.append(prefix);
            }
            continue;
        }
        if (isUtf8C1Lead(text, i)) {
            out.push_back('?');
            ++i;
            continue;
        }
        out.push_back(isControlByte(b) ? '?' : text[i]);
    }
    out.push_back('\n');
}

/// @brief Render an exact sanitised unified `/etc` configuration diff before asking for confirmation.
/// @param currentText Existing configuration file contents.
/// @param proposedText Candidate verified configuration contents.
/// @return Plain-text diff showing removed and added lines without terminal control bytes.
/// @satisfies VICTORIOS-BOSUN-002-01
inline std::string formatEtcDiff(std::string_view currentText, std::string_view proposedText)
{
    std::string out;
    out.reserve(currentText.size() + proposedText.size() + 8U);
    appendSanitisedDiffLines(out, "- ", currentText);
    appendSanitisedDiffLines(out, "+ ", proposedText);
    return out;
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
