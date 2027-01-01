#pragma once

#include "gguf/Reader.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

/// @brief Reusable, project-agnostic GPT-2 byte-level BPE tokeniser and ChatML formatter.
/// @details Isolated under `lib/tokenizer/` per `REQ-010` with zero dependencies on Herald headers
///          and zero third-party C/C++ libraries (`REQ-007`, `ISO/IEC 14882:2024`; links only sibling
///          `lib/gguf` for vocabulary metadata). Formal model and requirements reside in
///          `lib/tokenizer/model/` (`REQ-011`, `TOK-001`..`TOK-004`), scoped strictly to Herald's
///          `REQ-009` (`Qwen3.5-4B-Q4_K_M.gguf`).
namespace tokenizer {

/// @brief Recoverable errors returned by `BpeTokenizer` loading and decoding (`TOK-001`, `TOK-003`).
/// @satisfies TOK-001-01
enum class ErrorCode : std::uint8_t {
    MissingVocabulary, ///< `tokenizer.ggml.tokens` metadata key is absent or wrong type.
    InvalidMetadata, ///< `tokenizer.ggml.merges` or `token_type` has unexpected type/length.
    InvalidTokenId, ///< Requested token ID is outside `[0, vocabSize())`.
    EmptyVocabulary ///< Vocabulary array contains zero tokens.
};

/// @brief Converts an `ErrorCode` enumerator to a human-readable diagnostic string.
/// @details Maps every `ErrorCode` enumerator to a static diagnostic string (`ISO/IEC 14882:2024`).
/// @param[in] code Error code to describe.
/// @return Static string view describing the failure.
/// @throws None (noexcept).
[[nodiscard]] std::string_view describeError(ErrorCode code) noexcept;

/// @brief One conversation turn passed to `BpeTokenizer::formatQwen35Chat`.
/// @satisfies TOK-001-01
struct ChatTurn {
    std::string_view role; ///< Message role (`"system"`, `"developer"`, `"user"`, `"assistant"`, `"tool"`).
    std::string_view content; ///< Message body text.
};

/// @brief GPT-2 byte-level Byte-Pair Encoding tokeniser backed by GGUF v3 metadata (`REQ-009`, `TOK-001`..`TOK-003`).
/// @satisfies TOK-001-01
class BpeTokenizer {
public:
    /// @brief Loads a `BpeTokenizer` from parsed GGUF v3 metadata (`TOK-001`, `TOK-002`).
    /// @param[in] view Parsed GGUF v3 file view containing `tokenizer.ggml.tokens` and `tokenizer.ggml.merges`.
    /// @return Initialised `BpeTokenizer`, or `ErrorCode` when metadata is missing or invalid.
    /// @throws std::bad_alloc when building vocabulary or merge tables fails.
    [[nodiscard]] static std::expected<BpeTokenizer, ErrorCode> fromGguf(const gguf::FileView& view);

    /// @brief Constructs a `BpeTokenizer` directly from in-memory vocabulary tables (for standalone tests).
    /// @param[in] tokens Ordered token strings indexed by token ID.
    /// @param[in] tokenTypes Optional GGUF `token_type` tags (`3` = control, `4` = user_defined).
    /// @param[in] merges Ordered BPE merge pairs formatted as `"left right"`.
    /// @param[in] eosTokenId Optional end-of-sequence token ID.
    /// @param[in] ignoreMerges When `true`, emit direct whole-piece vocabulary hits before running BPE merges
    /// (`qwen4`).
    /// @return Initialised `BpeTokenizer`, or `ErrorCode` on empty/mismatched vocabulary.
    /// @throws std::bad_alloc when building hash maps fails.
    [[nodiscard]] static std::expected<BpeTokenizer, ErrorCode> fromVocabulary(std::vector<std::string> tokens,
        std::vector<std::int32_t> tokenTypes, std::vector<std::string> merges,
        std::optional<std::uint32_t> eosTokenId = std::nullopt, bool ignoreMerges = false);

    /// @brief Encodes UTF-8 text into token IDs, optionally recognising special control tokens (`TOK-002`, `TOK-003`).
    /// @param[in] text Input UTF-8 string view.
    /// @param[in] allowSpecialTokens When `false`, special markers are tokenised as ordinary text bytes.
    /// @return Ordered sequence of valid token IDs in `[0, vocabSize())`.
    /// @throws std::bad_alloc when temporary buffers or output vector fail to allocate.
    [[nodiscard]] std::vector<std::uint32_t> encode(std::string_view text, bool allowSpecialTokens = true) const;

    /// @brief Decodes a single token ID into its raw UTF-8 byte sequence (`TOK-003`).
    /// @param[in] tokenId Token ID in `[0, vocabSize())`.
    /// @param[in] skipSpecial When `true`, returns empty string for control tokens (`token_type == 3`).
    /// @return Decoded bytes, or `ErrorCode::InvalidTokenId` when out of range.
    /// @throws std::bad_alloc when allocating the output string fails.
    [[nodiscard]] std::expected<std::string, ErrorCode> decodeToken(
        std::uint32_t tokenId, bool skipSpecial = false) const;

    /// @brief Decodes a sequence of token IDs into raw UTF-8 text (`TOK-003`).
    /// @param[in] tokenIds Ordered token IDs to decode.
    /// @param[in] skipSpecial When `true`, omits control tokens (`token_type == 3`).
    /// @return Concatenated UTF-8 output, or `ErrorCode::InvalidTokenId` when any ID is out of range.
    /// @throws std::bad_alloc when allocating the output string fails.
    [[nodiscard]] std::expected<std::string, ErrorCode> decode(
        std::span<const std::uint32_t> tokenIds, bool skipSpecial = true) const;

    /// @brief Looks up a token ID by exact vocabulary string (for example, `"<|im_end|>"`).
    /// @param[in] token Exact vocabulary string.
    /// @return Token ID when present, otherwise `std::nullopt`.
    /// @throws None (noexcept).
    [[nodiscard]] std::optional<std::uint32_t> findTokenId(std::string_view token) const noexcept;

    /// @brief Returns the number of tokens in the loaded vocabulary.
    /// @return Vocabulary size (`>= 1`).
    /// @throws None (noexcept).
    [[nodiscard]] std::size_t vocabSize() const noexcept
    {
        return m_tokens.size();
    }

    /// @brief Returns the configured EOS token ID, when known.
    /// @return EOS token ID or `std::nullopt`.
    /// @throws None (noexcept).
    [[nodiscard]] std::optional<std::uint32_t> eosTokenId() const noexcept
    {
        return m_eosTokenId;
    }

    /// @brief Returns whether `tokenId` stops autoregressive generation (`REQ-006`, `TOK-003`).
    /// @param[in] tokenId Token ID to check.
    /// @return `true` for EOS, `<|endoftext|>`, or `<|im_end|>`.
    /// @throws None (noexcept).
    [[nodiscard]] bool isStopToken(std::uint32_t tokenId) const noexcept;

    /// @brief Formats conversation turns into the canonical Qwen3.5 ChatML prompt (`REQ-009`).
    /// @details Mirrors the `tokenizer.chat_template` stored in `Qwen3.5-4B-Q4_K_M.gguf`,
    ///          emitting `<|im_start|>role\ncontent<|im_end|>\n` blocks followed by the assistant
    ///          generation prompt. When `enableThinking` is `false`, closes an empty `<think>`
    ///          block (`<think>\n\n</think>\n\n`) so the model answers directly.
    /// @param[in] turns Ordered conversation messages.
    /// @param[in] enableThinking When `true`, leaves `<think>\n` open for reasoning output.
    /// @return Formatted prompt string ready for `encode()`.
    /// @throws std::bad_alloc when string growth fails.
    [[nodiscard]] static std::string formatQwen35Chat(std::span<const ChatTurn> turns, bool enableThinking = false);

    /// @brief Formats conversation turns into the canonical Qwen4 ChatML prompt (`REQ-019`).
    /// @details Mirrors `Qwen4-35B-A3B`'s `tokenizer.chat_template`: maps `"developer"` to
    ///          `"system"`, emits `<|im_start|>role\ncontent<|im_end|>\n` (with an extra `\n`
    ///          before `<|im_end|>` for `"tool"` turns), and appends
    ///          `<|im_start|>assistant\n<think></think>` when `enableThinking` is `false` or
    ///          `<|im_start|>assistant\n<think>` when `enableThinking` is `true`.
    /// @param[in] turns Ordered conversation messages.
    /// @param[in] enableThinking When `true`, leaves `<think>` open for reasoning output.
    /// @return Formatted prompt string ready for `encode()`.
    /// @throws std::bad_alloc when string growth fails.
    [[nodiscard]] static std::string formatQwen4Chat(std::span<const ChatTurn> turns, bool enableThinking = false);

private:
    /// @brief Entry describing a special token matched verbatim before BPE pre-tokenization.
    /// @satisfies TOK-001-01
    struct SpecialToken {
        std::string text; ///< Exact token text (e.g., `"<|im_start|>"`).
        std::uint32_t id { 0 }; ///< Vocabulary token ID.
    };

    /// @brief Encodes one non-special text segment using pre-tokenization and GPT-2 byte-level BPE.
    /// @param[in] segment Text containing no special-token substrings.
    /// @param[out] out Destination token ID vector.
    /// @throws std::bad_alloc when temporary buffers fail to allocate.
    void encodeSegment(std::string_view segment, std::vector<std::uint32_t>& out) const;

    /// @brief Runs byte-level BPE merges over a single pre-tokenised piece.
    /// @param[in] piece Pre-tokenised UTF-8 slice.
    /// @param[out] out Destination token ID vector.
    /// @throws std::bad_alloc when temporary buffers fail to allocate.
    void encodePiece(std::string_view piece, std::vector<std::uint32_t>& out) const;

    std::vector<std::string> m_tokens; ///< Vocabulary strings indexed by token ID.
    std::vector<std::int32_t> m_tokenTypes; ///< Optional GGUF token type tags (`3` = control, `4` = user_defined).
    std::unordered_map<std::string, std::uint32_t> m_tokenToId; ///< Exact vocab string to token ID lookup.
    std::unordered_map<std::string, std::uint32_t> m_mergeRanks; ///< `"left\nright"` pair to BPE merge priority rank.
    std::vector<SpecialToken> m_specialTokens; ///< Control/user-defined tokens sorted longest-first.
    std::unordered_set<std::uint32_t> m_stopTokenIds; ///< Token IDs terminating generation.
    std::optional<std::uint32_t> m_eosTokenId { std::nullopt }; ///< Configured EOS token ID.
    bool m_ignoreMerges { false }; ///< Emit exact pre-tokenized vocabulary hits directly without iterative BPE merges.
};

} // namespace tokenizer
