// REQ-007, REQ-010, REQ-011, REQ-020, SPEC-001, SPEC-002, SPEC-003.
#include "speculative/NgramProposer.hpp"
#include <gtest/gtest.h>

#include <string_view>
#include <vector>

namespace {

/// @brief Records a GTest expectation for a boolean condition.
/// @param[in] condition Predicate to check.
/// @param[in] message Failure description.
/// @throws None (reports via GTest on failure).
void expect(bool condition, std::string_view message)
{
    EXPECT_TRUE(condition) << message;
}

/// @brief Helper constructing a validated `speculative::NgramConfig`.
/// @param[in] kind Strategy enumerator.
/// @param[in] n Key length or minimum suffix match length.
/// @param[in] m Maximum continuation length.
/// @return `speculative::NgramConfig` with `minHits = 1`.
/// @throws None (noexcept).
[[nodiscard]] speculative::NgramConfig makeCfg(speculative::NgramKind kind, std::size_t n, std::size_t m) noexcept
{
    return speculative::NgramConfig { .kind = kind, .n = n, .m = m, .minHits = 1, .specK = 4 };
}

} // namespace

TEST(SpeculativeTest, StrategyParsingAndNames)
{
    using speculative::defaultKeyLength;
    using speculative::NgramKind;
    using speculative::ngramKindName;
    using speculative::parseNgramKind;

    expect(parseNgramKind("off") == NgramKind::Off, "parse off");
    expect(parseNgramKind(" none ") == NgramKind::Off, "parse trimmed none");
    expect(parseNgramKind("ngram-simple") == NgramKind::Simple, "parse ngram-simple");
    expect(parseNgramKind("simple") == NgramKind::Simple, "parse simple");
    expect(parseNgramKind("ngram-map-k") == NgramKind::MapK, "parse ngram-map-k");
    expect(parseNgramKind("mapk") == NgramKind::MapK, "parse mapk");
    expect(parseNgramKind("pld") == NgramKind::Sam, "parse pld");
    expect(parseNgramKind("prompt-lookup") == NgramKind::Sam, "parse prompt-lookup");
    expect(parseNgramKind("SAM") == NgramKind::Sam, "parse uppercase SAM");
    expect(parseNgramKind("suffix") == NgramKind::Sam, "parse suffix");
    expect(!parseNgramKind("nonsense").has_value(), "reject unknown strategy");
    expect(ngramKindName(NgramKind::MapK) == "ngram-map-k", "canonical MapK name");
    expect(ngramKindName(NgramKind::Sam) == "pld", "canonical SAM name");
    expect(defaultKeyLength(NgramKind::Sam) == 3, "default SAM min_n is 3");
    expect(defaultKeyLength(NgramKind::MapK) == 12, "default MapK n is 12");
}

TEST(SpeculativeTest, ConfigValidationClampsBounds)
{
    const speculative::NgramConfig clamped
        = speculative::NgramConfig { .kind = speculative::NgramKind::Simple, .n = 0, .m = 0, .minHits = 0, .specK = 99 }
              .validated();
    expect(clamped.n == 2, "n clamped to >= 2");
    expect(clamped.m == 1, "m clamped to >= 1");
    expect(clamped.minHits == 1, "minHits clamped to >= 1");
    expect(clamped.specK == 4, "specK clamped to <= 4");
}

TEST(SpeculativeTest, RepeatedPhraseAndEdgeCases)
{
    using speculative::NgramKind;
    using speculative::NgramProposer;

    const std::vector<std::uint32_t> repeated { 1, 2, 3, 4, 5, 6, 1, 2, 3, 4, 5, 6 };
    const std::vector<std::uint32_t> expectedRepeat { 1, 2, 3, 4, 5, 6 };
    for (const NgramKind kind : { NgramKind::Simple, NgramKind::MapK, NgramKind::Sam }) {
        auto proposer = NgramProposer::seeded(makeCfg(kind, 4, 8), repeated);
        expect(proposer.propose(8) == expectedRepeat, "repeated phrase proposed back");
    }

    auto p = NgramProposer::seeded(makeCfg(NgramKind::Simple, 4, 8), std::vector<std::uint32_t> { 1, 2, 3, 4, 5, 6 });
    expect(p.propose(8).empty(), "no match proposes empty");
    expect(p.propose(0).empty(), "k=0 proposes empty");
    auto shortP = NgramProposer::seeded(makeCfg(NgramKind::Simple, 8, 8), std::vector<std::uint32_t> { 1, 2, 3 });
    expect(shortP.propose(4).empty(), "short history proposes empty");
}

TEST(SpeculativeTest, RecencyAndCaps)
{
    using speculative::NgramKind;
    using speculative::NgramProposer;

    auto pSimple = NgramProposer::seeded(
        makeCfg(NgramKind::Simple, 2, 4), std::vector<std::uint32_t> { 7, 8, 100, 7, 8, 200, 7, 8 });
    expect(pSimple.propose(4) == (std::vector<std::uint32_t> { 200, 7, 8 }), "most recent occurrence wins");

    auto pMap = NgramProposer::seeded(makeCfg(NgramKind::MapK, 2, 2), std::vector<std::uint32_t> { 4, 5, 9, 10, 4, 5 });
    expect(pMap.propose(2) == (std::vector<std::uint32_t> { 9, 10 }), "tail occurrence skipped for earlier");

    std::vector<std::uint32_t> loopSeq;
    for (int i = 0; i < 15; ++i) {
        loopSeq.push_back(1);
        loopSeq.push_back(2);
        loopSeq.push_back(3);
        loopSeq.push_back(4);
    }
    auto pCap = NgramProposer::seeded(makeCfg(NgramKind::Simple, 4, 3), loopSeq);
    expect(pCap.propose(16) == (std::vector<std::uint32_t> { 1, 2, 3 }), "capped by m");
    expect(pCap.propose(1).size() == 1, "capped by k");
}

TEST(SpeculativeTest, IncrementalObservationMatchesBulk)
{
    using speculative::NgramKind;
    using speculative::NgramProposer;

    std::vector<std::uint32_t> seq;
    for (std::uint32_t i = 0; i < 80; ++i)
        seq.push_back((i % 11U) + 1U);
    for (const NgramKind kind : { NgramKind::MapK, NgramKind::Sam }) {
        auto bulk = NgramProposer::seeded(makeCfg(kind, 3, 6), seq);
        NgramProposer inc(makeCfg(kind, 3, 6));
        for (const std::uint32_t tok : seq)
            inc.observe(std::span(&tok, 1));
        expect(bulk.propose(6) == inc.propose(6), "incremental matches bulk observation");
    }
}

TEST(SpeculativeTest, MinHitsAndStatsAndHash)
{
    using speculative::hashNgramKey;
    using speculative::NgramConfig;
    using speculative::NgramKind;
    using speculative::NgramProposer;
    using speculative::ProposerStats;
    using speculative::supportsDraftless;

    NgramProposer p(NgramConfig { .kind = NgramKind::MapK, .n = 3, .m = 1, .minHits = 2, .specK = 4 });
    p.observe(std::vector<std::uint32_t> { 1, 2, 3, 9, 1, 2, 3 });
    expect(p.propose(1).empty(), "single hit withheld at minHits=2");
    p.observe(std::vector<std::uint32_t> { 9, 1, 2, 3 });
    expect(p.propose(1) == (std::vector<std::uint32_t> { 9 }), "second hit enables proposal");

    auto offP
        = NgramProposer::seeded(makeCfg(NgramKind::Off, 3, 4), std::vector<std::uint32_t> { 1, 2, 3, 4, 1, 2, 3, 4 });
    expect(offP.propose(4).empty(), "off proposes nothing");
    offP.recordAccept(2, 3);
    const ProposerStats st = offP.stats();
    expect(st.accepted == 2 && st.examined == 3, "stats record accepted and examined");
    expect(supportsDraftless(0.0F, false), "greedy unconstrained supports draftless");
    expect(!supportsDraftless(0.7F, false), "non-greedy disables draftless");
    expect(!supportsDraftless(0.0F, true), "structured constraint disables draftless");
    expect(hashNgramKey(std::vector<std::uint32_t> { 1, 2, 3 }) != hashNgramKey(std::vector<std::uint32_t> { 3, 2, 1 }),
        "hash is order sensitive");
}

TEST(SpeculativeTest, BoundedIndexesAndSamLongestSuffix)
{
    using speculative::NgramKind;
    using speculative::NgramProposer;

    NgramProposer pMap(makeCfg(NgramKind::MapK, 2, 2));
    pMap.setMaxEntries(4);
    for (std::uint32_t i = 0; i < 100; ++i)
        pMap.observe(std::vector<std::uint32_t> { i, i + 1, i + 2 });
    expect(pMap.mapEntryCount() <= 4, "MapK index respects maxEntries cap");

    NgramProposer pSam(makeCfg(NgramKind::Sam, 3, 4));
    pSam.setMaxStates(8);
    for (std::uint32_t i = 10; i < 60; ++i)
        pSam.observe(std::span(&i, 1));
    expect(pSam.samStateCount() <= 8, "SAM respects maxStates cap");

    auto pLongest = NgramProposer::seeded(makeCfg(NgramKind::Sam, 2, 4),
        std::vector<std::uint32_t> { 10, 20, 30, 99, 98, 55, 20, 30, 77, 76, 10, 20, 30 });
    expect(pLongest.propose(2) == (std::vector<std::uint32_t> { 99, 98 }), "SAM prefers longest suffix match");

    auto pRecent = NgramProposer::seeded(
        makeCfg(NgramKind::Sam, 3, 2), std::vector<std::uint32_t> { 7, 8, 9, 100, 101, 7, 8, 9, 200, 201, 7, 8, 9 });
    expect(pRecent.propose(2) == (std::vector<std::uint32_t> { 200, 201 }), "SAM prefers most recent on equal length");

    auto pMinN = NgramProposer::seeded(makeCfg(NgramKind::Sam, 3, 4), std::vector<std::uint32_t> { 1, 2, 99, 1, 2 });
    expect(pMinN.propose(4).empty(), "SAM respects min_n");
    expect(pLongest.stats().proposed == 2ULL, "propose increments stats.proposed");
}
