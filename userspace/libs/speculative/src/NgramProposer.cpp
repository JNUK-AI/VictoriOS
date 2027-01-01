// REQ-007, REQ-010, REQ-011, REQ-020, SPEC-001, SPEC-002, SPEC-003.
#include "speculative/NgramProposer.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace speculative {

namespace {

/// @brief Associates an accepted strategy alias string with its `NgramKind` enumerator.
/// @satisfies SPEC-001-02
struct KindAlias {
    std::string_view name; ///< Lowercase strategy alias.
    NgramKind kind; ///< Mapped proposer strategy.
};

/// @brief Lookup table mapping accepted lowercase aliases to `NgramKind` values.
inline constexpr std::array<KindAlias, 11> kindAliases { {
    { "off", NgramKind::Off },
    { "none", NgramKind::Off },
    { "ngram-simple", NgramKind::Simple },
    { "simple", NgramKind::Simple },
    { "ngram-map-k", NgramKind::MapK },
    { "map-k", NgramKind::MapK },
    { "mapk", NgramKind::MapK },
    { "pld", NgramKind::Sam },
    { "prompt-lookup", NgramKind::Sam },
    { "sam", NgramKind::Sam },
    { "suffix", NgramKind::Sam },
} };

/// @brief Removes leading and trailing ASCII whitespace from `text`.
/// @param[in] text Input string view.
/// @return Trimmed view referencing the original storage.
/// @throws None (noexcept).
/// @satisfies SPEC-001-02
[[nodiscard]] std::string_view trimAsciiWhitespace(std::string_view text) noexcept
{
    std::size_t begin = 0;
    std::size_t end   = text.size();
    while ((begin < end) && (std::isspace(static_cast<unsigned char>(text[begin])) != 0))
        ++begin;
    while ((end > begin) && (std::isspace(static_cast<unsigned char>(text[end - 1])) != 0))
        --end;
    return text.substr(begin, end - begin);
}

/// @brief Compares `text` against a lowercase ASCII literal without case sensitivity.
/// @param[in] text Input string view.
/// @param[in] lowerTarget Lowercase ASCII target string view.
/// @return `true` when both strings match case-insensitively.
/// @throws None (noexcept).
/// @satisfies SPEC-001-02
[[nodiscard]] bool equalsLowerAscii(std::string_view text, std::string_view lowerTarget) noexcept
{
    if (text.size() != lowerTarget.size())
        return false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (static_cast<char>(std::tolower(static_cast<unsigned char>(text[i]))) != lowerTarget[i])
            return false;
    }
    return true;
}

} // namespace

/// @satisfies SPEC-001-02
std::optional<NgramKind> parseNgramKind(std::string_view text) noexcept
{
    const std::string_view trimmed = trimAsciiWhitespace(text);
    for (const KindAlias& entry : kindAliases) {
        if (equalsLowerAscii(trimmed, entry.name))
            return entry.kind;
    }
    return std::nullopt;
}

/// @satisfies SPEC-001-02
std::string_view ngramKindName(NgramKind kind) noexcept
{
    switch (kind) {
    case NgramKind::Off:
        return "off";
    case NgramKind::Simple:
        return "ngram-simple";
    case NgramKind::MapK:
        return "ngram-map-k";
    case NgramKind::Sam:
        return "pld";
    default:
        return "off";
    }
}

/// @satisfies SPEC-001-02
std::size_t defaultKeyLength(NgramKind kind) noexcept
{
    switch (kind) {
    case NgramKind::Sam:
        return defaultSamKeyLength;
    case NgramKind::Off:
    case NgramKind::Simple:
    case NgramKind::MapK:
        return defaultNgramKeyLength;
    default:
        return defaultNgramKeyLength;
    }
}

NgramConfig NgramConfig::validated() const noexcept
{
    NgramConfig out = *this;
    out.n           = std::clamp(out.n, minKeyLength, maxKeyLength);
    out.m           = std::clamp<std::size_t>(out.m, 1, maxContinuationLength);
    out.minHits     = std::max<std::uint32_t>(out.minHits, 1U);
    out.specK       = std::clamp<std::size_t>(out.specK, 2, maxSpecWindow);
    return out;
}

/// @satisfies SPEC-001-02
bool supportsDraftless(float temperature, bool hasStructuredConstraint) noexcept
{
    // REQ-020 / SPEC-002: exact greedy verification avoids RNG drift and preserves target output verbatim.
    return (temperature <= 0.0F) && !hasStructuredConstraint;
}

/// @satisfies SPEC-001-02
std::uint64_t hashNgramKey(std::span<const std::uint32_t> tokens) noexcept
{
    // Non-cryptographic FNV-1a 64-bit hash; collisions only cost one rejected verify candidate.
    std::uint64_t h = 0xcbf29ce484222325ULL;
    for (const std::uint32_t t : tokens) {
        h ^= static_cast<std::uint64_t>(t);
        h *= 0x00000100000001b3ULL;
    }
    return h;
}

std::optional<std::uint32_t> NgramProposer::SamEdges::get(std::uint32_t tok) const noexcept
{
    if (!promoted) {
        for (const auto& [k, dst] : small) {
            if (k == tok)
                return dst;
        }
        return std::nullopt;
    }
    const EdgeMap::const_iterator it = large.find(tok);
    if (it == large.end())
        return std::nullopt;
    return it->second;
}

void NgramProposer::SamEdges::insert(std::uint32_t tok, std::uint32_t dst)
{
    if (promoted) {
        large[tok] = dst;
        return;
    }
    for (auto& [k, cur] : small) {
        if (k == tok) {
            cur = dst;
            return;
        }
    }
    if (small.size() < 8) {
        small.emplace_back(tok, dst);
        return;
    }
    large.reserve(small.size() + 4);
    for (const auto& [k, cur] : small)
        large.emplace(k, cur);
    large[tok] = dst;
    small.clear();
    small.shrink_to_fit();
    promoted = true;
}

void NgramProposer::Sam::extend(std::uint32_t tok, std::uint32_t pos)
{
    // SPEC-001: enforce strict state cap so long contexts cannot grow SAM memory without bound.
    if (states.size() + 2 > maxStates)
        return;
    const auto cur             = static_cast<std::uint32_t>(states.size());
    const std::uint32_t curLen = states[last].len + 1U;
    states.push_back(SamState { .len = curLen, .link = 0, .endPos = pos, .next = {} });

    std::int32_t p = static_cast<std::int32_t>(last);
    while ((p != -1) && !states[static_cast<std::size_t>(p)].next.get(tok).has_value()) {
        states[static_cast<std::size_t>(p)].next.insert(tok, cur);
        p = states[static_cast<std::size_t>(p)].link;
    }

    if (p == -1) {
        states[cur].link = 0;
    } else {
        const std::uint32_t q = *states[static_cast<std::size_t>(p)].next.get(tok);
        if (states[static_cast<std::size_t>(p)].len + 1U == states[q].len) {
            states[cur].link = static_cast<std::int32_t>(q);
        } else {
            const auto clone = static_cast<std::uint32_t>(states.size());
            SamState qClone;
            qClone.len    = states[static_cast<std::size_t>(p)].len + 1U;
            qClone.link   = states[q].link;
            qClone.endPos = states[q].endPos;
            qClone.next   = states[q].next;
            states.push_back(std::move(qClone));
            while ((p != -1) && (states[static_cast<std::size_t>(p)].next.get(tok) == q)) {
                states[static_cast<std::size_t>(p)].next.insert(tok, clone);
                p = states[static_cast<std::size_t>(p)].link;
            }
            states[q].link   = static_cast<std::int32_t>(clone);
            states[cur].link = static_cast<std::int32_t>(clone);
        }
    }

    last = cur;
    // Propagate most-recent end position up a bounded suffix-link chain for O(1) worst-case updates.
    std::int32_t u = states[cur].link;
    for (int depth = 0; (depth < 32) && (u > 0); ++depth) {
        states[static_cast<std::size_t>(u)].endPos = pos;
        u                                          = states[static_cast<std::size_t>(u)].link;
    }
}

void NgramProposer::observe(std::span<const std::uint32_t> tokens)
{
    if (!m_cfg.enabled() || tokens.empty())
        return;
    const std::size_t n     = m_cfg.n;
    const std::size_t start = (m_tokens.size() > n) ? (m_tokens.size() - n) : 0;
    m_tokens.insert(m_tokens.end(), tokens.begin(), tokens.end());

    if (m_cfg.kind == NgramKind::Sam) {
        // SPEC-001: keep SAM one token behind m_tokens so every endPos has a guaranteed follower.
        const std::size_t target = (m_tokens.size() > 0) ? (m_tokens.size() - 1) : 0;
        while (m_sam.indexed < target) {
            const std::size_t pos = m_sam.indexed;
            m_sam.extend(m_tokens[pos], static_cast<std::uint32_t>(pos));
            ++m_sam.indexed;
        }
        return;
    }

    if (m_cfg.kind != NgramKind::MapK)
        return;

    const std::size_t len = m_tokens.size();
    for (std::size_t i = start; i + n < len; ++i) {
        const std::uint64_t key     = hashNgramKey(std::span<const std::uint32_t>(m_tokens.data() + i, n));
        const MapTable::iterator it = m_map.find(key);
        if (it != m_map.end()) {
            it->second.pos = static_cast<std::uint32_t>(i);
            ++it->second.hits;
        } else if (m_map.size() < m_maxEntries) {
            m_map.emplace(key, MapEntry { .pos = static_cast<std::uint32_t>(i), .hits = 1U });
        }
        // else: intentionally unhandled
    }
}

std::vector<std::uint32_t> NgramProposer::propose(std::size_t k) const
{
    if (!m_cfg.enabled() || (k == 0) || (m_tokens.size() < m_cfg.n))
        return {};
    std::vector<std::uint32_t> draft;
    switch (m_cfg.kind) {
    case NgramKind::Off:
        return {};
    case NgramKind::Simple:
        draft = proposeSimple(k);
        break;
    case NgramKind::MapK:
        draft = proposeMap(k);
        break;
    case NgramKind::Sam:
        draft = proposeSam(k);
        break;
    default:
        return {};
    }
    m_stats.proposed = m_stats.proposed + static_cast<std::uint64_t>(draft.size());
    return draft;
}

void NgramProposer::recordAccept(std::size_t accepted, std::size_t examined) noexcept
{
    m_stats.accepted = m_stats.accepted + static_cast<std::uint64_t>(accepted);
    m_stats.examined = m_stats.examined + static_cast<std::uint64_t>(examined);
}

std::vector<std::uint32_t> NgramProposer::continuation(std::size_t from, std::size_t k) const
{
    const std::size_t cap = std::min(m_cfg.m, k);
    const std::size_t end = std::min(from + cap, m_tokens.size());
    if (from >= end)
        return {};
    return std::vector<std::uint32_t>(
        m_tokens.begin() + static_cast<std::ptrdiff_t>(from), m_tokens.begin() + static_cast<std::ptrdiff_t>(end));
}

std::vector<std::uint32_t> NgramProposer::proposeSimple(std::size_t k) const
{
    const std::size_t n   = m_cfg.n;
    const std::size_t len = m_tokens.size();
    if (len <= n)
        return {};
    const std::uint32_t* keyPtr = m_tokens.data() + (len - n);
    std::size_t start           = len - n - 1;
    for (;;) {
        if (std::equal(keyPtr, keyPtr + n, m_tokens.data() + start))
            return continuation(start + n, k);
        if (start == 0)
            break;
        --start;
    }
    return {};
}

std::vector<std::uint32_t> NgramProposer::proposeMap(std::size_t k) const
{
    const std::size_t n               = m_cfg.n;
    const std::size_t len             = m_tokens.size();
    const std::uint64_t key           = hashNgramKey(std::span<const std::uint32_t>(m_tokens.data() + (len - n), n));
    const MapTable::const_iterator it = m_map.find(key);
    if ((it == m_map.end()) || (it->second.hits < m_cfg.minHits))
        return {};
    return continuation(static_cast<std::size_t>(it->second.pos) + n, k);
}

std::vector<std::uint32_t> NgramProposer::proposeSam(std::size_t k) const
{
    const std::size_t minN = m_cfg.n;
    const std::size_t len  = m_tokens.size();
    if ((len <= minN) || m_sam.states.empty())
        return {};

    std::size_t st          = 0;
    std::size_t matchLen    = 0;
    const std::size_t start = (len > 64) ? (len - 64) : 0;
    for (std::size_t i = start; i < len; ++i) {
        const std::uint32_t tok = m_tokens[i];
        while ((st != 0) && !m_sam.states[st].next.get(tok).has_value()) {
            st       = static_cast<std::size_t>(m_sam.states[st].link);
            matchLen = static_cast<std::size_t>(m_sam.states[st].len);
        }
        const std::optional<std::uint32_t> nxt = m_sam.states[st].next.get(tok);
        if (nxt) {
            st = static_cast<std::size_t>(*nxt);
            ++matchLen;
        }
    }
    if (matchLen < minN)
        return {};
    return continuation(static_cast<std::size_t>(m_sam.states[st].endPos) + 1, k);
}

} // namespace speculative
