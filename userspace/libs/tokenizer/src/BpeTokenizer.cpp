// REQ-007, REQ-009, REQ-010, REQ-011 / TOK-001, TOK-002, TOK-003.
#include "tokenizer/BpeTokenizer.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>

namespace tokenizer {

namespace {

/// @brief Encodes a Unicode code point `[0, 0x10FFFF]` as UTF-8 (`RFC 3629`).
/// @param[in] cp Unicode scalar value.
/// @return UTF-8 encoded string.
/// @throws std::bad_alloc when string allocation fails. @satisfies TOK-001-02
[[nodiscard]] std::string encodeUtf8Codepoint(std::uint32_t cp)
{
    std::string out;
    if (cp <= 0x7FU) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFU) {
        out.push_back(static_cast<char>(0xC0U | (cp >> 6U)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp <= 0xFFFFU) {
        out.push_back(static_cast<char>(0xE0U | (cp >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0U | (cp >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    }
    return out;
}

/// @brief Packs UTF-8 sequence length and valid second-byte range `(len<<16)|(min<<8)|max` for `b0`.
/// @param[in] b0 Lead byte (`>= 0x80`).
/// @return Packed rule, or `0` for invalid lead bytes.
/// @throws None (noexcept). @satisfies TOK-001-02
[[nodiscard]] std::uint32_t utf8LeadBounds(unsigned char b0) noexcept
{
    if ((b0 >= 0xC2U) && (b0 <= 0xDFU))
        return 0x0280BFU;
    if (b0 == 0xE0U)
        return 0x03A0BFU;
    if (b0 == 0xEDU)
        return 0x03809FU;
    if ((b0 >= 0xE1U) && (b0 <= 0xEFU))
        return 0x0380BFU;
    if (b0 == 0xF0U)
        return 0x0490BFU;
    if (b0 == 0xF4U)
        return 0x04808FU;
    return ((b0 >= 0xF1U) && (b0 <= 0xF3U)) ? 0x0480BFU : 0U;
}

/// @brief Decodes one UTF-8 code point starting at `pos` with strict `RFC 3629` validation.
/// @param[in] text Input UTF-8 string view.
/// @param[in,out] pos Current byte offset; incremented by consumed bytes.
/// @param[out] outCp Decoded Unicode code point (or raw byte on invalid sequence).
/// @return `true` when a byte sequence was consumed, `false` at end of input.
/// @throws None (noexcept). @satisfies TOK-001-02
[[nodiscard]] bool decodeUtf8Codepoint(std::string_view text, std::size_t& pos, std::uint32_t& outCp) noexcept
{
    if (pos >= text.size())
        return false;
    const auto b0 = static_cast<unsigned char>(text[pos]);
    if (b0 < 0x80U) {
        outCp = b0;
        ++pos;
        return true;
    }
    const std::uint32_t rule = utf8LeadBounds(b0);
    const std::size_t len    = rule >> 16U;
    if ((len != 0U) && (len <= (text.size() - pos))) {
        const auto b1    = static_cast<unsigned char>(text[pos + 1U]);
        bool ok          = (b1 >= ((rule >> 8U) & 0xFFU)) && (b1 <= (rule & 0xFFU));
        std::uint32_t cp = (static_cast<std::uint32_t>(b0) & (0x7FU >> len)) << ((len - 1U) * 6U);
        for (std::size_t k = 1U; ok && (k < len); ++k) {
            const auto bk = static_cast<unsigned char>(text[pos + k]);
            ok            = (bk & 0xC0U) == 0x80U;
            cp |= static_cast<std::uint32_t>(bk & 0x3FU) << ((len - 1U - k) * 6U);
        }
        if (ok) {
            outCp = cp;
            pos += len;
            return true;
        }
    }
    outCp = b0;
    ++pos;
    return true;
}

/// @brief Builds the bijective GPT-2 byte-to-Unicode-codepoint lookup table.
/// @return Table mapping every byte value `[0, 255]` to its GPT-2 printable code point.
/// @throws None (noexcept). @satisfies TOK-001-02
[[nodiscard]] const std::array<std::uint32_t, 256>& gpt2ByteToCodepoint() noexcept
{
    static const std::array<std::uint32_t, 256> table = []() {
        std::array<std::uint32_t, 256> map {};
        std::array<bool, 256> present {};
        for (std::uint32_t b = 33; b <= 126; ++b)
            present[b] = true;
        for (std::uint32_t b = 161; b <= 172; ++b)
            present[b] = true;
        for (std::uint32_t b = 174; b <= 255; ++b)
            present[b] = true;

        std::uint32_t extra = 0;
        for (std::uint32_t b = 0; b < 256; ++b) {
            if (present[b]) {
                map[b] = b;
            } else {
                map[b] = 256U + extra;
                ++extra;
            }
        }
        return map;
    }();
    return table;
}

/// @brief Builds the inverse GPT-2 Unicode-codepoint-to-byte map.
/// @return Lookup map from GPT-2 printable code point back to raw byte value.
/// @throws std::bad_alloc when map initialisation fails. @satisfies TOK-001-02
[[nodiscard]] const std::unordered_map<std::uint32_t, unsigned char>& gpt2CodepointToByte()
{
    static const std::unordered_map<std::uint32_t, unsigned char> inverse = []() {
        std::unordered_map<std::uint32_t, unsigned char> inv;
        const std::array<std::uint32_t, 256>& fwd = gpt2ByteToCodepoint();
        for (std::size_t b = 0; b < 256; ++b)
            inv.emplace(fwd[b], static_cast<unsigned char>(b));
        return inv;
    }();
    return inverse;
}

/// @brief Inclusive Unicode code point interval. @satisfies TOK-001-02
struct CodePointRange {
    /// @brief Lower inclusive code point bound.
    std::uint32_t lo;
    /// @brief Upper inclusive code point bound.
    std::uint32_t hi;
};

/// @brief Reports whether `cp` lies inside any interval of `ranges`.
/// @param[in] cp Unicode code point.
/// @param[in] ranges Table of inclusive code point intervals.
/// @return `true` when matched.
/// @throws None (noexcept). @satisfies TOK-001-02
[[nodiscard]] bool inCodePointRanges(std::uint32_t cp, std::span<const CodePointRange> ranges) noexcept
{
    for (const CodePointRange& r : ranges) {
        if ((cp >= r.lo) && (cp <= r.hi))
            return true;
    }
    return false;
}

/// @brief Returns `true` when `cp` is a Unicode whitespace code point (`\s`).
/// @param[in] cp Unicode code point.
/// @return `true` for ASCII whitespace and standard Unicode space/line/paragraph separators.
/// @throws None (noexcept). @satisfies TOK-001-02
[[nodiscard]] bool isUnicodeWhitespace(std::uint32_t cp) noexcept
{
    if (cp < 0x80U) {
        static constexpr std::array<CodePointRange, 2> kAsciiWs { { { ' ', ' ' }, { '\t', '\r' } } };
        return inCodePointRanges(cp, kAsciiWs);
    }
    static constexpr std::array<CodePointRange, 7> kUnicodeWs { { { 0x0085U, 0x0085U }, { 0x00A0U, 0x00A0U },
        { 0x1680U, 0x1680U }, { 0x2000U, 0x200AU }, { 0x2028U, 0x2029U }, { 0x202FU, 0x202FU },
        { 0x205FU, 0x205FU } } };
    return (cp == 0x3000U) || inCodePointRanges(cp, kUnicodeWs);
}

/// @brief Returns `true` when `cp` is a Unicode number code point (`\p{N}`).
/// @param[in] cp Unicode code point.
/// @return `true` for ASCII digits and common Unicode digit/number blocks.
/// @throws None (noexcept). @satisfies TOK-001-02
[[nodiscard]] bool isUnicodeNumber(std::uint32_t cp) noexcept
{
    if (cp < 0x80U)
        return (cp >= static_cast<unsigned int>('0')) && (cp <= static_cast<unsigned int>('9'));
    static constexpr std::array<CodePointRange, 9> kRanges { { { 0x00B2U, 0x00B3U }, { 0x00B9U, 0x00B9U },
        { 0x00BCU, 0x00BEU }, { 0x0660U, 0x0669U }, { 0x06F0U, 0x06F9U }, { 0x0966U, 0x096FU }, { 0x2070U, 0x208EU },
        { 0x2150U, 0x2189U }, { 0xFF10U, 0xFF19U } } };
    return inCodePointRanges(cp, kRanges);
}

/// @brief Returns `true` when `cp` is a Unicode combining mark code point (`\p{M}`).
/// @param[in] cp Unicode code point.
/// @return `true` for common combining diacritical and variation-selector ranges.
/// @throws None (noexcept). @satisfies TOK-001-02
[[nodiscard]] bool isUnicodeMark(std::uint32_t cp) noexcept
{
    if (cp < 0x0300U)
        return false;
    static constexpr std::array<CodePointRange, 19> kRanges { { { 0x0300U, 0x036FU }, { 0x0483U, 0x0489U },
        { 0x0591U, 0x05BDU }, { 0x05BFU, 0x05BFU }, { 0x05C1U, 0x05C2U }, { 0x05C4U, 0x05C5U }, { 0x05C7U, 0x05C7U },
        { 0x0610U, 0x061AU }, { 0x064BU, 0x065FU }, { 0x0670U, 0x0670U }, { 0x0900U, 0x0903U }, { 0x093AU, 0x094FU },
        { 0x0951U, 0x0957U }, { 0x0962U, 0x0963U }, { 0x1AB0U, 0x1AFFU }, { 0x1DC0U, 0x1DFFU }, { 0x20D0U, 0x20FFU },
        { 0xFE00U, 0xFE0FU }, { 0xFE20U, 0xFE2FU } } };
    return inCodePointRanges(cp, kRanges);
}

/// @brief Returns `true` when `cp` is a Unicode letter code point (`\p{L}`).
/// @param[in] cp Unicode code point.
/// @return `true` for ASCII letters and non-ASCII code points outside space, number, mark, and punctuation/symbol
/// blocks.
/// @throws None (noexcept). @satisfies TOK-003-02
[[nodiscard]] bool isUnicodeLetter(std::uint32_t cp) noexcept
{
    if (cp < 0x80U)
        return ((cp >= static_cast<unsigned int>('a')) && (cp <= static_cast<unsigned int>('z')))
            || ((cp >= static_cast<unsigned int>('A')) && (cp <= static_cast<unsigned int>('Z')));
    if (isUnicodeWhitespace(cp) || isUnicodeNumber(cp) || isUnicodeMark(cp))
        return false;
    static constexpr std::array<CodePointRange, 18> kNonLetterRanges { { { 0x0080U, 0x009FU }, { 0x00A1U, 0x00A9U },
        { 0x00ABU, 0x00B4U }, { 0x00B6U, 0x00B9U }, { 0x00BBU, 0x00BFU }, { 0x00D7U, 0x00D7U }, { 0x00F7U, 0x00F7U },
        { 0x200BU, 0x206FU }, { 0x20A0U, 0x20CFU }, { 0x2190U, 0x2BFFU }, { 0x3001U, 0x303FU }, { 0xFE10U, 0xFE1FU },
        { 0xFE30U, 0xFE6FU }, { 0xFF01U, 0xFF0FU }, { 0xFF1AU, 0xFF20U }, { 0xFF3BU, 0xFF40U }, { 0xFF5BU, 0xFF65U },
        { 0x1F000U, 0x1FAFFU } } };
    return !inCodePointRanges(cp, kNonLetterRanges);
}

/// @brief Returns `true` when `cp` belongs to `[^\s\p{L}\p{M}\p{N}]`.
/// @param[in] cp Unicode code point.
/// @return `true` for punctuation and symbol code points.
/// @throws None (noexcept). @satisfies TOK-002-02
[[nodiscard]] bool isPunctuationOrSymbol(std::uint32_t cp) noexcept
{
    return !isUnicodeWhitespace(cp) && !isUnicodeLetter(cp) && !isUnicodeMark(cp) && !isUnicodeNumber(cp);
}

/// @brief Converts one ASCII byte to lowercase.
/// @param[in] ch Raw byte value.
/// @return Lowercase ASCII character.
/// @throws None (noexcept). @satisfies TOK-002-02
[[nodiscard]] char toAsciiLower(char ch) noexcept
{
    const unsigned char c = static_cast<unsigned char>(ch);
    return static_cast<char>(((c >= 'A') && (c <= 'Z')) ? (c + 32U) : c);
}

/// @brief Matches an English contraction (`'s|'t|'re|'ve|'m|'ll|'d`) at `next`.
/// @param[in] text Input UTF-8 segment.
/// @param[in] next Byte offset immediately following the apostrophe.
/// @return End offset of the contraction, or `0` when unmatched.
/// @throws None (noexcept). @satisfies TOK-002-02
[[nodiscard]] std::size_t matchContractionEnd(std::string_view text, std::size_t next) noexcept
{
    if (next >= text.size())
        return 0;
    const char l1 = toAsciiLower(text[next]);
    static constexpr std::string_view kSingle { "stmd" };
    if (kSingle.find(l1) != std::string_view::npos)
        return next + 1;
    if (next + 1 >= text.size())
        return 0;
    const char pair[2] { l1, toAsciiLower(text[next + 1]) };
    const std::string_view pairView(pair, 2);
    return ((pairView == "re") || (pairView == "ve") || (pairView == "ll")) ? (next + 2) : 0;
}

/// @brief Advances `offset` across consecutive Unicode letter or mark code points.
/// @param[in] text Input UTF-8 segment.
/// @param[in] offset Starting byte offset.
/// @return Offset immediately after the run.
/// @throws None (noexcept). @satisfies TOK-002-02
[[nodiscard]] std::size_t consumeLettersOrMarks(std::string_view text, std::size_t offset) noexcept
{
    std::uint32_t cp2 = 0;
    std::size_t next2 = offset;
    while (decodeUtf8Codepoint(text, next2, cp2) && (isUnicodeLetter(cp2) || isUnicodeMark(cp2)))
        offset = next2;
    return offset;
}

/// @brief Advances `offset` across punctuation/symbol code points followed by optional CR/LF bytes.
/// @param[in] text Input UTF-8 segment.
/// @param[in] offset Starting byte offset.
/// @return Offset immediately after the run.
/// @throws None (noexcept). @satisfies TOK-002-02
[[nodiscard]] std::size_t consumePunctAndNewlines(std::string_view text, std::size_t offset) noexcept
{
    std::uint32_t cp2 = 0;
    std::size_t next2 = offset;
    while (decodeUtf8Codepoint(text, next2, cp2) && isPunctuationOrSymbol(cp2))
        offset = next2;
    next2 = offset;
    while (decodeUtf8Codepoint(text, next2, cp2)
        && ((cp2 == static_cast<unsigned int>('\r')) || (cp2 == static_cast<unsigned int>('\n'))))
        offset = next2;
    return offset;
}

/// @brief Matches a whitespace slice obeying branches 5, 6, and 7 of the Qwen3.5 regex.
/// @param[in] text Input UTF-8 segment.
/// @param[in] pos Start offset of a whitespace code point.
/// @return Exclusive end offset of the matched whitespace token.
/// @throws None (noexcept). @satisfies TOK-002-02
[[nodiscard]] std::size_t consumeWhitespaceToken(std::string_view text, std::size_t pos) noexcept
{
    std::size_t wsEnd       = pos;
    std::size_t lastNlEnd   = pos;
    std::size_t lastWsStart = pos;
    std::uint32_t cp2       = 0;
    std::size_t next2       = pos;
    while (decodeUtf8Codepoint(text, next2, cp2) && isUnicodeWhitespace(cp2)) {
        lastWsStart = wsEnd;
        if ((cp2 == static_cast<unsigned int>('\r')) || (cp2 == static_cast<unsigned int>('\n')))
            lastNlEnd = next2;
        wsEnd = next2;
    }
    if (lastNlEnd > pos)
        return lastNlEnd;
    if ((wsEnd < text.size()) && (lastWsStart > pos))
        return lastWsStart;
    return wsEnd;
}

/// @brief Matches a word or leading-character word slice (`[^\r\n\p{L}\p{N}]?[\p{L}\p{M}]+`).
/// @param[in] text Input UTF-8 segment.
/// @param[in] cp Decoded leading code point.
/// @param[in] next Byte offset immediately following `cp`.
/// @return Exclusive end offset on match, or `0`.
/// @throws None (noexcept). @satisfies TOK-002-02
[[nodiscard]] std::size_t matchWordTokenEnd(std::string_view text, std::uint32_t cp, std::size_t next) noexcept
{
    if (isUnicodeLetter(cp) || isUnicodeMark(cp))
        return consumeLettersOrMarks(text, next);
    if ((cp == static_cast<unsigned int>('\r')) || (cp == static_cast<unsigned int>('\n')) || isUnicodeNumber(cp))
        return 0;
    std::uint32_t cp2 = 0;
    std::size_t next2 = next;
    if (decodeUtf8Codepoint(text, next2, cp2) && (isUnicodeLetter(cp2) || isUnicodeMark(cp2)))
        return consumeLettersOrMarks(text, next2);
    return 0;
}

/// @brief Matches a punctuation slice with optional leading space and trailing newlines.
/// @param[in] text Input UTF-8 segment.
/// @param[in] cp Decoded leading code point.
/// @param[in] next Byte offset immediately following `cp`.
/// @return Exclusive end offset on match, or `0`.
/// @throws None (noexcept). @satisfies TOK-002-02
[[nodiscard]] std::size_t matchPunctTokenEnd(std::string_view text, std::uint32_t cp, std::size_t next) noexcept
{
    std::uint32_t cp2 = 0;
    std::size_t next2 = next;
    if ((cp == static_cast<unsigned int>(' ')) && decodeUtf8Codepoint(text, next2, cp2) && isPunctuationOrSymbol(cp2))
        return consumePunctAndNewlines(text, next2);
    return isPunctuationOrSymbol(cp) ? consumePunctAndNewlines(text, next) : 0;
}

/// @brief Determines the exclusive end offset of the next pre-tokenised slice at `pos`.
/// @param[in] text Input UTF-8 segment.
/// @param[in] pos Starting byte offset.
/// @param[in] cp Decoded code point at `pos`.
/// @param[in] next Byte offset immediately following `cp`.
/// @return Exclusive end offset of the slice.
/// @throws None (noexcept). @satisfies TOK-002-02
[[nodiscard]] std::size_t nextPreTokenEnd(
    std::string_view text, std::size_t pos, std::uint32_t cp, std::size_t next) noexcept
{
    if (cp == static_cast<unsigned int>('\'')) {
        const std::size_t end = matchContractionEnd(text, next);
        if (end > 0)
            return end;
    }
    const std::size_t wordEnd = matchWordTokenEnd(text, cp, next);
    if (wordEnd > 0)
        return wordEnd;
    if (isUnicodeNumber(cp))
        return next;
    const std::size_t punctEnd = matchPunctTokenEnd(text, cp, next);
    if (punctEnd > 0)
        return punctEnd;
    return isUnicodeWhitespace(cp) ? consumeWhitespaceToken(text, pos) : next;
}

/// @brief Splits a normal text segment into Qwen3.5/Qwen4 pre-tokenised slices (`REQ-009`, `REQ-019`).
/// @param[in] text Input segment containing no special-token substrings.
/// @return Ordered vector of non-empty slices covering `text`.
/// @throws std::bad_alloc when vector growth fails. @satisfies TOK-002-02
[[nodiscard]] std::vector<std::string_view> preTokenize(std::string_view text)
{
    std::vector<std::string_view> pieces;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t start = pos;
        std::uint32_t cp        = 0;
        std::size_t next        = pos;
        if (!decodeUtf8Codepoint(text, next, cp))
            break;
        pos = nextPreTokenEnd(text, start, cp, next);
        pieces.push_back(text.substr(start, pos - start));
    }
    return pieces;
}

/// @brief Builds the BPE merge priority lookup map from space-separated merge rules.
/// @param[in] merges Ordered merge pairs formatted as `"left right"`.
/// @return Map from `"left\nright"` keys to priority ranks.
/// @throws std::bad_alloc when map allocation fails. @satisfies TOK-003-02
[[nodiscard]] std::unordered_map<std::string, std::uint32_t> buildMergeRanks(const std::vector<std::string>& merges)
{
    std::unordered_map<std::string, std::uint32_t> ranks;
    ranks.reserve(merges.size());
    for (std::size_t rank = 0; rank < merges.size(); ++rank) {
        const std::string& line = merges[rank];
        const std::size_t sep   = line.find(' ');
        if ((sep == std::string::npos) || (sep == 0) || (sep + 1 >= line.size()))
            continue;
        std::string key;
        key.reserve(line.size());
        key.append(line.data(), sep);
        key.push_back('\n');
        key.append(line.data() + sep + 1, line.size() - sep - 1);
        ranks.emplace(std::move(key), static_cast<std::uint32_t>(rank));
    }
    return ranks;
}

/// @brief Collects generation stop token IDs from EOS and canonical ChatML terminators.
/// @param[in] tokenToId Exact vocabulary string to token ID map.
/// @param[in] vocabSize Total vocabulary size.
/// @param[in] eosTokenId Optional configured EOS token ID.
/// @return Set of stop token IDs.
/// @throws std::bad_alloc when set allocation fails. @satisfies TOK-003-02
[[nodiscard]] std::unordered_set<std::uint32_t> collectStopTokenIds(
    const std::unordered_map<std::string, std::uint32_t>& tokenToId, std::size_t vocabSize,
    std::optional<std::uint32_t> eosTokenId)
{
    std::unordered_set<std::uint32_t> stops;
    if (eosTokenId.has_value() && (*eosTokenId < vocabSize))
        stops.insert(*eosTokenId);
    for (const std::string_view stopStr : { "<|endoftext|>", "<|im_end|>" }) {
        const std::unordered_map<std::string, std::uint32_t>::const_iterator it = tokenToId.find(std::string(stopStr));
        if (it != tokenToId.end())
            stops.insert(it->second);
    }
    return stops;
}

/// @brief Finds the adjacent symbol pair with the lowest BPE merge rank.
/// @param[in] symbols Current symbol sequence for one piece.
/// @param[in] mergeRanks Lookup table from `"left\nright"` pairs to ranks.
/// @return Index of the best pair, or `symbols.size()` when no pair merges.
/// @throws std::bad_alloc when temporary key allocation fails. @satisfies TOK-003-02
[[nodiscard]] std::size_t findBestMergeIndex(
    const std::vector<std::string>& symbols, const std::unordered_map<std::string, std::uint32_t>& mergeRanks)
{
    std::uint32_t bestRank = std::numeric_limits<std::uint32_t>::max();
    std::size_t bestIdx    = symbols.size();
    std::string key;

    for (std::size_t i = 0; i + 1 < symbols.size(); ++i) {
        key.clear();
        key.reserve(symbols[i].size() + 1 + symbols[i + 1].size());
        key.append(symbols[i]);
        key.push_back('\n');
        key.append(symbols[i + 1]);
        const std::unordered_map<std::string, std::uint32_t>::const_iterator it = mergeRanks.find(key);
        if (it != mergeRanks.end() && (it->second < bestRank)) {
            bestRank = it->second;
            bestIdx  = i;
        }
    }
    return bestIdx;
}

/// @brief Appends vocabulary IDs for merged BPE symbols, falling back to single code points.
/// @param[in] symbols Final merged symbol strings.
/// @param[in] tokenToId Exact vocabulary string to token ID map.
/// @param[out] out Destination token ID vector.
/// @throws std::bad_alloc when temporary string or vector growth fails. @satisfies TOK-003-02
void emitMergedSymbols(const std::vector<std::string>& symbols,
    const std::unordered_map<std::string, std::uint32_t>& tokenToId, std::vector<std::uint32_t>& out)
{
    for (const std::string& sym : symbols) {
        const std::unordered_map<std::string, std::uint32_t>::const_iterator it = tokenToId.find(sym);
        if (it != tokenToId.end()) {
            out.push_back(it->second);
            continue;
        }
        std::size_t p    = 0;
        std::uint32_t cp = 0;
        while (decodeUtf8Codepoint(sym, p, cp)) {
            const std::string single                                                      = encodeUtf8Codepoint(cp);
            const std::unordered_map<std::string, std::uint32_t>::const_iterator itSingle = tokenToId.find(single);
            if (itSingle != tokenToId.end())
                out.push_back(itSingle->second);
        }
    }
}

} // namespace

/// @satisfies TOK-003-02
std::string_view describeError(ErrorCode code) noexcept
{
    switch (code) {
    case ErrorCode::MissingVocabulary:
        return "GGUF metadata is missing tokenizer.ggml.tokens";
    case ErrorCode::InvalidMetadata:
        return "GGUF tokenizer metadata has invalid type or length";
    case ErrorCode::InvalidTokenId:
        return "Token ID is out of vocabulary bounds";
    case ErrorCode::EmptyVocabulary:
        return "Tokenizer vocabulary is empty";
    default:
        return "Unknown tokenizer error";
    }
}

// misra-cpp23-exempt: MISRA-M23-019 (static-call-operator) - static factory method cannot be const-qualified
std::expected<BpeTokenizer, ErrorCode> BpeTokenizer::fromGguf(const gguf::FileView& view)
{
    const gguf::MetadataValue* const tokensVal = view.findMetadata("tokenizer.ggml.tokens");
    if (!(tokensVal != nullptr))
        return std::unexpected(ErrorCode::MissingVocabulary);
    const std::vector<std::string>* const tokensVec = std::get_if<std::vector<std::string>>(&tokensVal->storage);
    if (!(tokensVec != nullptr))
        return std::unexpected(ErrorCode::InvalidMetadata);

    std::vector<std::int32_t> tokenTypes;
    const gguf::MetadataValue* const typesVal = view.findMetadata("tokenizer.ggml.token_type");
    if (typesVal != nullptr) {
        const std::vector<std::int32_t>* const typesVec = std::get_if<std::vector<std::int32_t>>(&typesVal->storage);
        if (!(typesVec != nullptr))
            return std::unexpected(ErrorCode::InvalidMetadata);
        tokenTypes = *typesVec;
    }

    std::vector<std::string> merges;
    const gguf::MetadataValue* const mergesVal = view.findMetadata("tokenizer.ggml.merges");
    if (mergesVal != nullptr) {
        const std::vector<std::string>* const mergesVec = std::get_if<std::vector<std::string>>(&mergesVal->storage);
        if (!(mergesVec != nullptr))
            return std::unexpected(ErrorCode::InvalidMetadata);
        merges = *mergesVec;
    }

    const std::optional<std::uint32_t> eos = view.getUInt32("tokenizer.ggml.eos_token_id");
    // Qwen4 uses tiktoken-style direct whole-piece lookup before BPE merges (matches llama.cpp).
    const std::optional<std::string_view> pre = view.getString("tokenizer.ggml.pre");
    const bool ignoreMerges                   = (pre.has_value() && (*pre == "qwen4"));
    return fromVocabulary(*tokensVec, std::move(tokenTypes), std::move(merges), eos, ignoreMerges);
}

// misra-cpp23-exempt: MISRA-M23-019 (static-call-operator) - static factory method cannot be const-qualified
std::expected<BpeTokenizer, ErrorCode> BpeTokenizer::fromVocabulary(std::vector<std::string> tokens,
    std::vector<std::int32_t> tokenTypes, std::vector<std::string> merges, std::optional<std::uint32_t> eosTokenId,
    bool ignoreMerges)
{
    if (tokens.empty())
        return std::unexpected(ErrorCode::EmptyVocabulary);
    if (!tokenTypes.empty() && (tokenTypes.size() != tokens.size()))
        return std::unexpected(ErrorCode::InvalidMetadata);

    BpeTokenizer tok;
    tok.m_tokens       = std::move(tokens);
    tok.m_tokenTypes   = std::move(tokenTypes);
    tok.m_eosTokenId   = eosTokenId;
    tok.m_ignoreMerges = ignoreMerges;

    tok.m_tokenToId.reserve(tok.m_tokens.size());
    for (std::size_t i = 0; i < tok.m_tokens.size(); ++i) {
        const std::uint32_t id = static_cast<std::uint32_t>(i);
        tok.m_tokenToId.emplace(tok.m_tokens[i], id);

        if (!tok.m_tokenTypes.empty()) {
            const std::int32_t kind = tok.m_tokenTypes[i];
            // GGUF v3 token types: 3 = CONTROL, 4 = USER_DEFINED.
            if (((kind == 3) || (kind == 4)) && !tok.m_tokens[i].empty())
                tok.m_specialTokens.push_back(SpecialToken { .text = tok.m_tokens[i], .id = id });
        }
    }

    // Longest-match-first prevents shorter prefixes from shadowing longer special tokens.
    std::sort(tok.m_specialTokens.begin(), tok.m_specialTokens.end(),
        [](const SpecialToken& a, const SpecialToken& b) { return a.text.size() > b.text.size(); });

    tok.m_mergeRanks   = buildMergeRanks(merges);
    tok.m_stopTokenIds = collectStopTokenIds(tok.m_tokenToId, tok.m_tokens.size(), tok.m_eosTokenId);

    return tok;
}

std::vector<std::uint32_t> BpeTokenizer::encode(std::string_view text, bool allowSpecialTokens) const
{
    std::vector<std::uint32_t> out;
    if (!allowSpecialTokens) {
        encodeSegment(text, out);
        return out;
    }
    std::size_t pos         = 0;
    std::size_t normalStart = 0;

    while (pos < text.size()) {
        bool matched                = false;
        const std::string_view rest = text.substr(pos);
        for (const SpecialToken& sp : m_specialTokens) {
            if (rest.starts_with(sp.text)) {
                if (pos > normalStart)
                    encodeSegment(text.substr(normalStart, pos - normalStart), out);
                out.push_back(sp.id);
                pos += sp.text.size();
                normalStart = pos;
                matched     = true;
                break;
            }
        }
        if (!matched)
            ++pos;
    }

    if (normalStart < text.size())
        encodeSegment(text.substr(normalStart), out);

    return out;
}

void BpeTokenizer::encodeSegment(std::string_view segment, std::vector<std::uint32_t>& out) const
{
    static constexpr std::size_t kMaxBpePieceBytes = 512U;
    const std::vector<std::string_view> pieces     = preTokenize(segment);
    for (const std::string_view piece : pieces) {
        for (std::size_t off = 0U; off < piece.size(); off += kMaxBpePieceBytes) {
            const std::size_t chunk = std::min(kMaxBpePieceBytes, piece.size() - off);
            encodePiece(piece.substr(off, chunk), out);
        }
    }
}

void BpeTokenizer::encodePiece(std::string_view piece, std::vector<std::uint32_t>& out) const
{
    const std::array<std::uint32_t, 256>& byteMap = gpt2ByteToCodepoint();
    if (m_ignoreMerges) {
        std::string mapped;
        mapped.reserve(piece.size() * 2);
        for (const char ch : piece)
            mapped.append(encodeUtf8Codepoint(byteMap[static_cast<unsigned char>(ch)]));
        const std::unordered_map<std::string, std::uint32_t>::const_iterator it = m_tokenToId.find(mapped);
        if (it != m_tokenToId.end()) {
            out.push_back(it->second);
            return;
        }
    }

    std::vector<std::string> symbols;
    symbols.reserve(piece.size());
    for (const char ch : piece) {
        const unsigned char byte = static_cast<unsigned char>(ch);
        symbols.push_back(encodeUtf8Codepoint(byteMap[byte]));
    }

    // Iteratively merge the lowest-rank adjacent pair until no valid merge remains.
    // Strictly decreases symbols.size() by 1 per iteration, guaranteeing termination (MergeTerminationProp).
    while (symbols.size() > 1) {
        const std::size_t bestIdx = findBestMergeIndex(symbols, m_mergeRanks);
        if (bestIdx >= symbols.size())
            break;

        symbols[bestIdx].append(symbols[bestIdx + 1]);
        symbols.erase(symbols.begin() + static_cast<std::ptrdiff_t>(bestIdx + 1));
    }

    emitMergedSymbols(symbols, m_tokenToId, out);
}

std::expected<std::string, ErrorCode> BpeTokenizer::decodeToken(std::uint32_t tokenId, bool skipSpecial) const
{
    if (tokenId >= m_tokens.size())
        return std::unexpected(ErrorCode::InvalidTokenId);

    const std::int32_t kind = m_tokenTypes.empty() ? 1 : m_tokenTypes[tokenId];
    if (kind == 3) {
        if (skipSpecial)
            return std::string {};
        return m_tokens[tokenId];
    }

    const std::unordered_map<std::uint32_t, unsigned char>& inv = gpt2CodepointToByte();
    const std::string& raw                                      = m_tokens[tokenId];
    std::string out;
    out.reserve(raw.size());

    std::size_t pos  = 0;
    std::uint32_t cp = 0;
    while (decodeUtf8Codepoint(raw, pos, cp)) {
        const std::unordered_map<std::uint32_t, unsigned char>::const_iterator it = inv.find(cp);
        if (it != inv.end())
            out.push_back(static_cast<char>(it->second));
        else
            out.append(encodeUtf8Codepoint(cp));
    }
    return out;
}

std::expected<std::string, ErrorCode> BpeTokenizer::decode(
    std::span<const std::uint32_t> tokenIds, bool skipSpecial) const
{
    std::string out;
    for (const std::uint32_t id : tokenIds) {
        std::expected<std::string, ErrorCode> piece = decodeToken(id, skipSpecial);
        if (!piece)
            return std::unexpected(piece.error());
        out.append(*piece);
    }
    return out;
}

std::optional<std::uint32_t> BpeTokenizer::findTokenId(std::string_view token) const noexcept
{
    const std::unordered_map<std::string, std::uint32_t>::const_iterator it = m_tokenToId.find(std::string(token));
    if (it != m_tokenToId.end())
        return it->second;
    return std::nullopt;
}

bool BpeTokenizer::isStopToken(std::uint32_t tokenId) const noexcept
{
    return m_stopTokenIds.contains(tokenId);
}

/// @brief Neutralises ChatML control delimiters embedded inside untrusted turn content.
/// @param[in] content Raw conversation turn body.
/// @return Copy with `<|im_start|>`, `<|im_end|>`, and `<|endoftext|>` broken safely.
/// @throws std::bad_alloc when string allocation fails. @satisfies TOK-003-02
[[nodiscard]] std::string sanitiseChatContent(std::string_view content)
{
    std::string out(content);
    for (const std::string_view marker : { "<|im_start|>", "<|im_end|>", "<|endoftext|>" }) {
        std::size_t pos = 0U;
        for (;;) {
            const std::size_t found = out.find(marker, pos);
            if (found == std::string::npos)
                break;
            out[found + 1U] = ' ';
            pos             = found + marker.size();
        }
    }
    return out;
}

// misra-cpp23-exempt: MISRA-M23-019 (static-call-operator) - static helper method cannot be const-qualified
std::string BpeTokenizer::formatQwen35Chat(std::span<const ChatTurn> turns, bool enableThinking)
{
    std::string out;
    for (const ChatTurn& turn : turns) {
        out.append("<|im_start|>");
        out.append(sanitiseChatContent(turn.role));
        out.push_back('\n');
        out.append(sanitiseChatContent(turn.content));
        out.append("<|im_end|>\n");
    }
    out.append("<|im_start|>assistant\n");
    if (enableThinking)
        out.append("<think>\n");
    else
        out.append("<think>\n\n</think>\n\n");
    return out;
}

// misra-cpp23-exempt: MISRA-M23-019 (static-call-operator) - static helper method cannot be const-qualified
std::string BpeTokenizer::formatQwen4Chat(std::span<const ChatTurn> turns, bool enableThinking)
{
    std::string out;
    for (const ChatTurn& turn : turns) {
        const std::string_view role = (turn.role == "developer") ? std::string_view { "system" } : turn.role;
        out.append("<|im_start|>");
        out.append(sanitiseChatContent(role));
        out.push_back('\n');
        out.append(sanitiseChatContent(turn.content));
        if (role == "tool")
            out.push_back('\n');
        out.append("<|im_end|>\n");
    }
    out.append("<|im_start|>assistant\n<think>");
    if (!enableThinking)
        out.append("</think>");
    return out;
}

} // namespace tokenizer
