#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace speculative {

/// @brief Minimum permitted n-gram / minimum suffix match length (`REQ-020`, `SPEC-001`).
inline constexpr std::size_t minKeyLength = 2;

/// @brief Maximum permitted n-gram / minimum suffix match length (`REQ-020`, `SPEC-001`).
inline constexpr std::size_t maxKeyLength = 64;

/// @brief Default exact key length for `ngram-simple` and `ngram-map-k` strategies (`REQ-020`).
inline constexpr std::size_t defaultNgramKeyLength = 12;

/// @brief Default minimum suffix match length for SAM/PLD decoding (`REQ-020`).
inline constexpr std::size_t defaultSamKeyLength = 3;

/// @brief Maximum continuation length proposed per lookup hit (`REQ-020`, `SPEC-001`).
inline constexpr std::size_t maxContinuationLength = 64;

/// @brief Default maximum continuation length proposed per lookup hit (`REQ-020`).
inline constexpr std::size_t defaultContinuationLength = 48;

/// @brief Maximum total verification window (`[t0, d_1, ..., d_{k-1}]`) (`REQ-020`).
inline constexpr std::size_t maxSpecWindow = 4;

/// @brief Default maximum number of hashed `MapK` entries (~16 MB bound) (`REQ-020`, `SPEC-001`).
inline constexpr std::size_t defaultMaxMapEntries = (16U * 1024U * 1024U) / 32U;

/// @brief Default maximum number of online Suffix Automaton states (~16 MB bound) (`REQ-020`, `SPEC-001`).
inline constexpr std::size_t defaultMaxSamStates = 262144U;

/// @brief Strategy used for draftless speculative token proposals (`REQ-020`, `SPEC-001`).
/// @satisfies SPEC-001-01
enum class NgramKind : std::uint8_t {
    Off, ///< Draftless speculation disabled.
    Simple, ///< Backward scan over history for the most recent exact `n`-gram match.
    MapK, ///< Bounded FNV-1a hash table mapping `n`-gram keys to their most recent position.
    Sam ///< Online Suffix Automaton (SAM/PLD) returning the longest matching suffix continuation.
};

/// @brief Parses a CLI/config strategy name into `NgramKind` (`REQ-020`).
/// @details Trims leading and trailing ASCII whitespace and matches case-insensitively.
///          Accepts `"off"`, `"none"`, `"ngram-simple"`, `"simple"`, `"ngram-map-k"`,
///          `"map-k"`, `"mapk"`, `"pld"`, `"prompt-lookup"`, `"sam"`, and `"suffix"`.
/// @param[in] text Strategy string view.
/// @return Matching `NgramKind`, or `std::nullopt` for unrecognized names.
/// @throws None (noexcept).
[[nodiscard]] std::optional<NgramKind> parseNgramKind(std::string_view text) noexcept;

/// @brief Returns the canonical name for an `NgramKind` (`REQ-020`).
/// @param[in] kind Proposer strategy enumerator.
/// @return Canonical string view (`"off"`, `"ngram-simple"`, `"ngram-map-k"`, or `"pld"`).
/// @throws None (noexcept).
[[nodiscard]] std::string_view ngramKindName(NgramKind kind) noexcept;

/// @brief Returns the default key/minimum-match length for `kind` (`REQ-020`).
/// @param[in] kind Proposer strategy enumerator.
/// @return `3` for `NgramKind::Sam`, or `12` for all other strategies.
/// @throws None (noexcept).
[[nodiscard]] std::size_t defaultKeyLength(NgramKind kind) noexcept;

/// @brief Configuration parameters for `NgramProposer` (`REQ-020`, `SPEC-001`).
/// @satisfies SPEC-001-01
struct NgramConfig {
    NgramKind kind { NgramKind::Off }; ///< Active proposer strategy.
    std::size_t n { defaultNgramKeyLength }; ///< Exact key length (`Simple`/`MapK`) or min suffix match (`Sam`).
    std::size_t m { defaultContinuationLength }; ///< Longest continuation proposed per match.
    std::uint32_t minHits { 1 }; ///< Minimum occurrences required before trusting a `MapK` key.
    std::size_t specK { maxSpecWindow }; ///< Total verification window size `[t0, d_1..d_{k-1}]` (`[2, 4]`).

    /// @brief Returns a copy with all fields clamped into safe operating bounds (`SPEC-001`).
    /// @return Clamped `NgramConfig`.
    /// @throws None (noexcept).
    [[nodiscard]] NgramConfig validated() const noexcept;

    /// @brief Reports whether draftless speculation is enabled.
    /// @return `true` when `kind != NgramKind::Off`.
    /// @throws None (noexcept).
    [[nodiscard]] bool enabled() const noexcept
    {
        return kind != NgramKind::Off;
    }
};

/// @brief Cumulative draft proposal and acceptance counters (`REQ-020`).
/// @satisfies SPEC-001-01
struct ProposerStats {
    std::uint64_t proposed { 0 }; ///< Total candidate draft tokens proposed.
    std::uint64_t accepted { 0 }; ///< Total candidate draft tokens accepted by greedy verification.
    std::uint64_t examined { 0 }; ///< Total candidate draft tokens actually compared before first mismatch.
};

/// @brief Checks whether a request is eligible for draftless speculative decoding (`REQ-020`, `SPEC-002`).
/// @details Draftless speculation requires greedy decoding (`temperature <= 0.0F`) and no active
///          token-level structured output constraint so target equivalence is exact.
/// @param[in] temperature Effective request sampling temperature.
/// @param[in] hasStructuredConstraint `true` when a JSON Schema constraint is active.
/// @return `true` when draftless speculation can run for the request.
/// @throws None (noexcept).
[[nodiscard]] bool supportsDraftless(float temperature, bool hasStructuredConstraint = false) noexcept;

/// @brief Computes an order-sensitive 64-bit FNV-1a hash over a token key (`REQ-020`, `SPEC-001`).
/// @param[in] tokens Token ID slice to hash.
/// @return 64-bit FNV-1a digest.
/// @throws None (noexcept).
[[nodiscard]] std::uint64_t hashNgramKey(std::span<const std::uint32_t> tokens) noexcept;

/// @brief Draftless position-indexed speculative token proposer (`REQ-007`, `REQ-010`, `REQ-011`, `REQ-020`).
/// @details Ports `mqServe`'s `ngram.rs` (`Simple`, `MapK`, and online Suffix Automaton `Sam`/`PLD`).
///          Indexes positions rather than copied continuations so incremental and bulk `observe()`
///          produce identical indexes and continuations remain live views of the committed history.
/// @satisfies SPEC-001-01
class NgramProposer {
public:
    /// @brief Constructs a proposer with validated configuration (`SPEC-001`).
    /// @param[in] cfg Desired proposer configuration (clamped via `NgramConfig::validated()`).
    /// @throws std::bad_alloc when initial SAM root allocation fails.
    explicit NgramProposer(NgramConfig cfg)
        : m_cfg(cfg.validated())
    {
        if (m_cfg.kind == NgramKind::Sam) {
            m_sam.maxStates = defaultMaxSamStates;
            m_sam.states.push_back(SamState { .len = 0, .link = -1, .endPos = 0, .next = {} });
        }
    }

    /// @brief Constructs a proposer and immediately seeds it with prompt token IDs (`REQ-020`).
    /// @param[in] cfg Desired proposer configuration.
    /// @param[in] prompt Initial prompt token sequence.
    /// @return Seeded `NgramProposer`.
    /// @throws std::bad_alloc when internal index storage fails to allocate.
    [[nodiscard]] static NgramProposer seeded(NgramConfig cfg, std::span<const std::uint32_t> prompt)
    {
        NgramProposer proposer(cfg);
        proposer.observe(prompt);
        return proposer;
    }

    /// @brief Returns the validated configuration governing this proposer.
    /// @return Active `NgramConfig`.
    /// @throws None (noexcept).
    [[nodiscard]] NgramConfig config() const noexcept
    {
        return m_cfg;
    }

    /// @brief Appends committed tokens to history and updates the active index (`REQ-020`, `SPEC-001`).
    /// @details Positions are indexed only once a follower token exists, keeping chunked and
    ///          single-token observation strictly equivalent.
    /// @param[in] tokens Committed token IDs in chronological order.
    /// @throws std::bad_alloc when history or index containers fail to grow.
    void observe(std::span<const std::uint32_t> tokens);

    /// @brief Proposes up to `min(k, config().m)` continuation tokens after the current tail (`REQ-020`).
    /// @param[in] k Caller-requested maximum number of draft tokens.
    /// @return Draft token sequence (empty when disabled, history is too short, or no match exists).
    /// @throws std::bad_alloc when allocating the returned vector fails.
    [[nodiscard]] std::vector<std::uint32_t> propose(std::size_t k) const;

    /// @brief Records acceptance metrics from the most recent verification round (`REQ-020`).
    /// @param[in] accepted Number of proposed tokens accepted sequentially before mismatch.
    /// @param[in] examined Number of proposed tokens actually compared (`<= proposed`).
    /// @throws None (noexcept).
    void recordAccept(std::size_t accepted, std::size_t examined) noexcept;

    /// @brief Returns cumulative proposal, acceptance, and examined counters (`REQ-020`).
    /// @return Current `ProposerStats`.
    /// @throws None (noexcept).
    [[nodiscard]] ProposerStats stats() const noexcept
    {
        return m_stats;
    }

    /// @brief Overrides the `MapK` hash table entry cap (intended for boundedness tests, `SPEC-001`).
    /// @param[in] maxEntries Maximum number of distinct keys retained in `m_map`.
    /// @throws None (noexcept).
    void setMaxEntries(std::size_t maxEntries) noexcept
    {
        m_maxEntries = maxEntries;
    }

    /// @brief Overrides the Suffix Automaton state cap (intended for boundedness tests, `SPEC-001`).
    /// @param[in] maxStates Maximum number of states retained in `m_sam` (clamped to `>= 4`).
    /// @throws None (noexcept).
    void setMaxStates(std::size_t maxStates) noexcept
    {
        m_sam.maxStates = (maxStates < 4) ? 4 : maxStates;
    }

    /// @brief Returns the current number of entries in the `MapK` hash table (`SPEC-001`).
    /// @return Entry count.
    /// @throws None (noexcept).
    [[nodiscard]] std::size_t mapEntryCount() const noexcept
    {
        return m_map.size();
    }

    /// @brief Returns the current number of states in the Suffix Automaton (`SPEC-001`).
    /// @return State count.
    /// @throws None (noexcept).
    [[nodiscard]] std::size_t samStateCount() const noexcept
    {
        return m_sam.states.size();
    }

private:
    /// @brief Position and hit count stored per `MapK` hash key.
    /// @satisfies SPEC-001-01
    struct MapEntry {
        std::uint32_t pos { 0 }; ///< Start index of the most recent occurrence with a follower.
        std::uint32_t hits { 0 }; ///< Total observed occurrences of this key.
    };

    /// @brief Compact transition map for a Suffix Automaton state (`REQ-020`, `SPEC-001`).
    /// @satisfies SPEC-001-01
    struct SamEdges {
        /// @brief Hash map storing promoted outgoing transitions.
        using EdgeMap = std::unordered_map<std::uint32_t, std::uint32_t>;

        std::vector<std::pair<std::uint32_t, std::uint32_t>> small; ///< Inline transitions when out-degree `< 8`.
        EdgeMap large; ///< Promoted hash transitions when out-degree `>= 8`.
        bool promoted { false }; ///< `true` after promoting `small` to `large`.

        /// @brief Looks up the transition target for `tok`.
        /// @param[in] tok Input token ID.
        /// @return Destination state index, or `std::nullopt` when absent.
        /// @throws None (noexcept).
        [[nodiscard]] std::optional<std::uint32_t> get(std::uint32_t tok) const noexcept;

        /// @brief Inserts or updates transition `tok -> dst`, promoting to `large` at degree 8.
        /// @param[in] tok Input token ID.
        /// @param[in] dst Destination state index.
        /// @throws std::bad_alloc when storage growth fails.
        void insert(std::uint32_t tok, std::uint32_t dst);
    };

    /// @brief Single node in the online Suffix Automaton (`REQ-020`).
    /// @satisfies SPEC-001-01
    struct SamState {
        std::uint32_t len { 0 }; ///< Length of the longest substring in this equivalence class.
        std::int32_t link { -1 }; ///< Suffix link target state index (`-1` for root).
        std::uint32_t endPos { 0 }; ///< Most recent end index in `m_tokens` with a guaranteed follower.
        SamEdges next; ///< Outgoing token transitions.
    };

    /// @brief Bounded online Suffix Automaton indexing `m_tokens[0..size()-1)` (`SPEC-001`).
    /// @satisfies SPEC-001-01
    struct Sam {
        std::vector<SamState> states; ///< Automaton state arena.
        std::size_t last { 0 }; ///< State representing the longest indexed prefix.
        std::size_t indexed { 0 }; ///< Count of tokens already inserted (`<= m_tokens.size() - 1`).
        std::size_t maxStates { 0 }; ///< Upper bound preventing unbounded memory growth.

        /// @brief Extends the automaton with one committed token at position `pos`.
        /// @param[in] tok Committed token ID.
        /// @param[in] pos Index of `tok` inside `m_tokens`.
        /// @throws std::bad_alloc when state storage fails to grow.
        void extend(std::uint32_t tok, std::uint32_t pos);
    };

    /// @brief Slices up to `min(k, m_cfg.m)` tokens starting at `from`.
    /// @param[in] from Starting index in `m_tokens`.
    /// @param[in] k Caller-requested cap.
    /// @return Continuation token slice.
    /// @throws std::bad_alloc when vector allocation fails.
    [[nodiscard]] std::vector<std::uint32_t> continuation(std::size_t from, std::size_t k) const;

    /// @brief Implements backward scan lookup for `NgramKind::Simple`.
    /// @param[in] k Maximum continuation length requested.
    /// @return Continuation tokens, or empty when no earlier match exists.
    /// @throws std::bad_alloc when vector allocation fails.
    [[nodiscard]] std::vector<std::uint32_t> proposeSimple(std::size_t k) const;

    /// @brief Implements hashed lookup for `NgramKind::MapK`.
    /// @param[in] k Maximum continuation length requested.
    /// @return Continuation tokens, or empty when absent or below `minHits`.
    /// @throws std::bad_alloc when vector allocation fails.
    [[nodiscard]] std::vector<std::uint32_t> proposeMap(std::size_t k) const;

    /// @brief Implements O(1) longest-suffix walk for `NgramKind::Sam`.
    /// @param[in] k Maximum continuation length requested.
    /// @return Continuation tokens, or empty when longest match `< m_cfg.n`.
    /// @throws std::bad_alloc when vector allocation fails.
    [[nodiscard]] std::vector<std::uint32_t> proposeSam(std::size_t k) const;

    /// @brief Hash table mapping 64-bit n-gram digests to position entries.
    using MapTable = std::unordered_map<std::uint64_t, MapEntry>;

    NgramConfig m_cfg; ///< Validated proposer configuration.
    std::vector<std::uint32_t> m_tokens; ///< Complete committed token history.
    MapTable m_map; ///< Bounded FNV-1a index for `MapK`.
    Sam m_sam; ///< Bounded online Suffix Automaton for `Sam`.
    std::size_t m_maxEntries { defaultMaxMapEntries }; ///< Entry cap for `m_map`.
    mutable ProposerStats m_stats {}; ///< Cumulative proposal/acceptance counters.
};

} // namespace speculative
