#include "victorios/elf/LoaderOps.hpp"

#include <gtest/gtest.h>
#include <vector>

namespace {

using victorios::elf::kLinkMapCapacity;
using victorios::elf::LinkMapTable;
using victorios::elf::LoaderError;
using victorios::elf::LoaderOps;
using victorios::elf::ObjectSymbolView;
using victorios::types::StringView;

void appendU32(std::vector<uint8_t>& bytes, uint32_t value)
{
    for (size_t i = 0U; i < 4U; ++i)
        bytes.push_back(static_cast<uint8_t>(value >> (i * 8U)));
}

void appendU64(std::vector<uint8_t>& bytes, uint64_t value)
{
    for (size_t i = 0U; i < 8U; ++i)
        bytes.push_back(static_cast<uint8_t>(value >> (i * 8U)));
}

std::vector<uint8_t> makeStringTab()
{
    return { 0U, 'f', 'o', 'o', 0U, 'b', 'a', 'r', 0U, 'b', 'a', 'z', 0U };
}

std::vector<uint8_t> makeSymbolTab(const uint64_t values[4])
{
    std::vector<uint8_t> tab;
    const uint32_t nameOffsets[4] = { 0U, 1U, 5U, 9U };
    for (size_t i = 0U; i < 4U; ++i) {
        appendU32(tab, nameOffsets[i]);
        tab.push_back(0U);
        tab.push_back(0U);
        tab.push_back(i == 0U ? 0U : 1U);
        tab.push_back(0U);
        appendU64(tab, values[i]);
        appendU64(tab, 0ULL);
    }
    return tab;
}

std::vector<uint8_t> makeSysVHashSection()
{
    std::vector<uint8_t> hash;
    appendU32(hash, 3U);
    appendU32(hash, 4U);
    for (const uint32_t bucket : { 2U, 0U, 3U })
        appendU32(hash, bucket);
    for (const uint32_t chain : { 0U, 0U, 1U, 0U })
        appendU32(hash, chain);
    return hash;
}

std::vector<uint8_t> makeGnuHashSection()
{
    std::vector<uint8_t> hash;
    appendU32(hash, 3U);
    appendU32(hash, 1U);
    appendU32(hash, 2U);
    appendU32(hash, 7U);
    appendU64(hash, 0x0400008000000202ULL);
    appendU64(hash, 0x6ULL);
    for (const uint32_t bucket : { 1U, 0U, 3U })
        appendU32(hash, bucket);
    for (const uint32_t chain : { 0x0B887388U, 0x0B8860BBU, 0x0B8860C3U })
        appendU32(hash, chain);
    return hash;
}

uint32_t addObject(LinkMapTable& table, const char* soname)
{
    uint32_t index = 99U;
    EXPECT_EQ(table.add(StringView(soname), 0x400000ULL, victorios::elf::DynamicInfo {}, 1ULL, index),
        victorios::elf::LinkMapError::Ok);
    return index;
}

size_t findPosition(const uint32_t* order, size_t count, uint32_t index)
{
    for (size_t i = 0U; i < count; ++i) {
        if (order[i] == index)
            return i;
    }
    return count;
}

TEST(LoaderOpsTest, InitOrderChainPlacesDependenciesFirst)
{
    LinkMapTable table;
    const uint32_t libc          = addObject(table, "libc.so");
    const uint32_t libm          = addObject(table, "libm.so");
    const uint32_t foo           = addObject(table, "libfoo.so");
    const StringView needLibc[1] = { StringView("libc.so") };
    const StringView needLibm[1] = { StringView("libm.so") };
    ASSERT_EQ(table.linkDependencies(libm, needLibc), victorios::elf::LinkMapError::Ok);
    ASSERT_EQ(table.linkDependencies(foo, needLibm), victorios::elf::LinkMapError::Ok);

    uint32_t order[kLinkMapCapacity] = {};
    size_t count                     = 0U;
    ASSERT_EQ(LoaderOps::computeInitOrder(table, order, kLinkMapCapacity, count), LoaderError::Ok);
    ASSERT_EQ(count, 3U);
    EXPECT_EQ(order[0], libc);
    EXPECT_EQ(order[1], libm);
    EXPECT_EQ(order[2], foo);
}

TEST(LoaderOpsTest, InitOrderDiamondRespectsAllDependencies)
{
    LinkMapTable table;
    const uint32_t a           = addObject(table, "a.so");
    const uint32_t b           = addObject(table, "b.so");
    const uint32_t c           = addObject(table, "c.so");
    const uint32_t d           = addObject(table, "d.so");
    const StringView needA[1]  = { StringView("a.so") };
    const StringView needBC[2] = { StringView("b.so"), StringView("c.so") };
    ASSERT_EQ(table.linkDependencies(b, needA), victorios::elf::LinkMapError::Ok);
    ASSERT_EQ(table.linkDependencies(c, needA), victorios::elf::LinkMapError::Ok);
    ASSERT_EQ(table.linkDependencies(d, needBC), victorios::elf::LinkMapError::Ok);

    uint32_t order[kLinkMapCapacity] = {};
    size_t count                     = 0U;
    ASSERT_EQ(LoaderOps::computeInitOrder(table, order, kLinkMapCapacity, count), LoaderError::Ok);
    ASSERT_EQ(count, 4U);
    EXPECT_LT(findPosition(order, count, a), findPosition(order, count, b));
    EXPECT_LT(findPosition(order, count, a), findPosition(order, count, c));
    EXPECT_LT(findPosition(order, count, b), findPosition(order, count, d));
    EXPECT_LT(findPosition(order, count, c), findPosition(order, count, d));
}

TEST(LoaderOpsTest, InitOrderDetectsCycle)
{
    LinkMapTable table;
    const uint32_t a          = addObject(table, "a.so");
    const uint32_t b          = addObject(table, "b.so");
    const StringView needB[1] = { StringView("b.so") };
    const StringView needA[1] = { StringView("a.so") };
    ASSERT_EQ(table.linkDependencies(a, needB), victorios::elf::LinkMapError::Ok);
    ASSERT_EQ(table.linkDependencies(b, needA), victorios::elf::LinkMapError::Ok);

    uint32_t order[kLinkMapCapacity] = {};
    size_t count                     = 0U;
    EXPECT_EQ(LoaderOps::computeInitOrder(table, order, kLinkMapCapacity, count), LoaderError::DependencyCycle);
}

TEST(LoaderOpsTest, InitOrderRejectsInvalidDependency)
{
    LinkMapTable table;
    addObject(table, "a.so");
    table.entries[0].neededCount      = 1U;
    table.entries[0].neededIndices[0] = 99U;
    uint32_t order[kLinkMapCapacity]  = {};
    size_t count                      = 0U;
    EXPECT_EQ(LoaderOps::computeInitOrder(table, order, kLinkMapCapacity, count), LoaderError::InvalidDependency);
}

TEST(LoaderOpsTest, InitOrderHandlesEmptyAndSingleTables)
{
    LinkMapTable table;
    uint32_t order[kLinkMapCapacity] = {};
    size_t count                     = 99U;
    EXPECT_EQ(LoaderOps::computeInitOrder(table, order, kLinkMapCapacity, count), LoaderError::Ok);
    EXPECT_EQ(count, 0U);

    addObject(table, "a.so");
    EXPECT_EQ(LoaderOps::computeInitOrder(table, order, kLinkMapCapacity, count), LoaderError::Ok);
    ASSERT_EQ(count, 1U);
    EXPECT_EQ(order[0], 0U);
}

TEST(LoaderOpsTest, InitOrderRejectsSmallOutput)
{
    LinkMapTable table;
    addObject(table, "a.so");
    addObject(table, "b.so");
    uint32_t order[1] = {};
    size_t count      = 0U;
    EXPECT_EQ(LoaderOps::computeInitOrder(table, order, 1U, count), LoaderError::OutputTooSmall);
}

TEST(LoaderOpsTest, ReverseOrderMath)
{
    uint32_t order[5] = { 0U, 1U, 2U, 3U, 4U };
    LoaderOps::reverseOrder(order, 5U);
    EXPECT_EQ(order[0], 4U);
    EXPECT_EQ(order[1], 3U);
    EXPECT_EQ(order[2], 2U);
    EXPECT_EQ(order[3], 1U);
    EXPECT_EQ(order[4], 0U);

    uint32_t even[4] = { 0U, 1U, 2U, 3U };
    LoaderOps::reverseOrder(even, 4U);
    EXPECT_EQ(even[0], 3U);
    EXPECT_EQ(even[3], 0U);

    LoaderOps::reverseOrder(even, 0U);
    EXPECT_EQ(even[0], 3U);
}

TEST(LoaderOpsTest, ResolveGnuSymbolAddsLoadBias)
{
    const uint64_t values[4]          = { 0ULL, 0x1000ULL, 0x2000ULL, 0x3000ULL };
    const std::vector<uint8_t> hash   = makeGnuHashSection();
    const std::vector<uint8_t> strTab = makeStringTab();
    const std::vector<uint8_t> symTab = makeSymbolTab(values);
    const ObjectSymbolView views[1]   = { { hash, strTab, symTab, 0x500000ULL, true } };
    uint64_t address                  = 0ULL;
    EXPECT_EQ(LoaderOps::resolveSymbol(views, 1U, StringView("foo"), address), LoaderError::Ok);
    EXPECT_EQ(address, 0x501000ULL);
    EXPECT_EQ(LoaderOps::resolveSymbol(views, 1U, StringView("baz"), address), LoaderError::Ok);
    EXPECT_EQ(address, 0x503000ULL);
}

TEST(LoaderOpsTest, ResolveSysVSymbolAddsLoadBias)
{
    const uint64_t values[4]          = { 0ULL, 0x1000ULL, 0x2000ULL, 0x3000ULL };
    const std::vector<uint8_t> hash   = makeSysVHashSection();
    const std::vector<uint8_t> strTab = makeStringTab();
    const std::vector<uint8_t> symTab = makeSymbolTab(values);
    const ObjectSymbolView views[1]   = { { hash, strTab, symTab, 0x600000ULL, false } };
    uint64_t address                  = 0ULL;
    EXPECT_EQ(LoaderOps::resolveSymbol(views, 1U, StringView("bar"), address), LoaderError::Ok);
    EXPECT_EQ(address, 0x602000ULL);
}

TEST(LoaderOpsTest, ResolvePrefersFirstMatchingObject)
{
    const uint64_t valuesFirst[4]           = { 0ULL, 0x1000ULL, 0x2000ULL, 0x3000ULL };
    const uint64_t valuesSecond[4]          = { 0ULL, 0x9000ULL, 0xA000ULL, 0xB000ULL };
    const std::vector<uint8_t> hash         = makeGnuHashSection();
    const std::vector<uint8_t> strTab       = makeStringTab();
    const std::vector<uint8_t> symTabFirst  = makeSymbolTab(valuesFirst);
    const std::vector<uint8_t> symTabSecond = makeSymbolTab(valuesSecond);
    const ObjectSymbolView views[2]         = {
        { hash, strTab, symTabFirst, 0x500000ULL, true },
        { hash, strTab, symTabSecond, 0x700000ULL, true },
    };
    uint64_t address = 0ULL;
    EXPECT_EQ(LoaderOps::resolveSymbol(views, 2U, StringView("foo"), address), LoaderError::Ok);
    EXPECT_EQ(address, 0x501000ULL);
}

TEST(LoaderOpsTest, ResolveSkipsInvalidViews)
{
    const uint64_t values[4]            = { 0ULL, 0x1000ULL, 0x2000ULL, 0x3000ULL };
    std::vector<uint8_t> badHash        = makeGnuHashSection();
    badHash[0]                          = 0U;
    const std::vector<uint8_t> goodHash = makeGnuHashSection();
    const std::vector<uint8_t> strTab   = makeStringTab();
    const std::vector<uint8_t> symTab   = makeSymbolTab(values);
    const ObjectSymbolView views[3]     = {
        { badHash, strTab, symTab, 0x100000ULL, true },
        { goodHash, strTab, symTab, 0x500000ULL, true },
        { {}, {}, {}, 0x900000ULL, true },
    };
    uint64_t address = 0ULL;
    EXPECT_EQ(LoaderOps::resolveSymbol(views, 3U, StringView("foo"), address), LoaderError::Ok);
    EXPECT_EQ(address, 0x501000ULL);
}

TEST(LoaderOpsTest, ResolveSkipsUndefinedSymbols)
{
    const uint64_t values[4]             = { 0ULL, 0x1000ULL, 0x2000ULL, 0x3000ULL };
    const std::vector<uint8_t> hash      = makeGnuHashSection();
    const std::vector<uint8_t> strTab    = makeStringTab();
    std::vector<uint8_t> symTabUndef     = makeSymbolTab(values);
    symTabUndef[30]                      = 0U;
    symTabUndef[31]                      = 0U;
    const std::vector<uint8_t> symTabDef = makeSymbolTab(values);
    const ObjectSymbolView views[2]      = {
        { hash, strTab, symTabUndef, 0x100000ULL, true },
        { hash, strTab, symTabDef, 0x500000ULL, true },
    };
    uint64_t address = 0ULL;
    EXPECT_EQ(LoaderOps::resolveSymbol(views, 2U, StringView("foo"), address), LoaderError::Ok);
    EXPECT_EQ(address, 0x501000ULL);
}

TEST(LoaderOpsTest, ResolveReportsNotFound)
{
    const uint64_t values[4]          = { 0ULL, 0x1000ULL, 0x2000ULL, 0x3000ULL };
    const std::vector<uint8_t> hash   = makeGnuHashSection();
    const std::vector<uint8_t> strTab = makeStringTab();
    const std::vector<uint8_t> symTab = makeSymbolTab(values);
    const ObjectSymbolView views[1]   = { { hash, strTab, symTab, 0x500000ULL, true } };
    uint64_t address                  = 0ULL;
    EXPECT_EQ(LoaderOps::resolveSymbol(views, 1U, StringView("missing"), address), LoaderError::SymbolNotFound);
    EXPECT_EQ(LoaderOps::resolveSymbol(views, 0U, StringView("foo"), address), LoaderError::SymbolNotFound);
}

TEST(LoaderOpsTest, ScopedResolvePrefersRootObject)
{
    LinkMapTable table;
    const uint32_t root          = addObject(table, "app.so");
    const uint32_t libc          = addObject(table, "libc.so");
    const StringView needLibc[1] = { StringView("libc.so") };
    ASSERT_EQ(table.linkDependencies(root, needLibc), victorios::elf::LinkMapError::Ok);

    const uint64_t values[4]                 = { 0ULL, 0x1000ULL, 0x2000ULL, 0x3000ULL };
    const std::vector<uint8_t> hash          = makeGnuHashSection();
    const std::vector<uint8_t> strTab        = makeStringTab();
    const std::vector<uint8_t> symTab        = makeSymbolTab(values);
    ObjectSymbolView views[kLinkMapCapacity] = {};
    views[root]                              = { hash, strTab, symTab, 0x500000ULL, true };
    views[libc]                              = { hash, strTab, symTab, 0x700000ULL, true };
    uint64_t address                         = 0ULL;
    EXPECT_EQ(LoaderOps::resolveSymbolScoped(views, table, root, StringView("foo"), address), LoaderError::Ok);
    EXPECT_EQ(address, 0x501000ULL);
}

TEST(LoaderOpsTest, ScopedResolveWalksDependenciesTransitively)
{
    LinkMapTable table;
    const uint32_t root          = addObject(table, "app.so");
    const uint32_t libc          = addObject(table, "libc.so");
    const uint32_t libm          = addObject(table, "libm.so");
    const StringView needLibc[1] = { StringView("libc.so") };
    const StringView needLibm[1] = { StringView("libm.so") };
    ASSERT_EQ(table.linkDependencies(root, needLibc), victorios::elf::LinkMapError::Ok);
    ASSERT_EQ(table.linkDependencies(libc, needLibm), victorios::elf::LinkMapError::Ok);

    const uint64_t values[4]                 = { 0ULL, 0x1000ULL, 0x2000ULL, 0x3000ULL };
    const std::vector<uint8_t> hash          = makeGnuHashSection();
    const std::vector<uint8_t> strTab        = makeStringTab();
    std::vector<uint8_t> symTabUndef         = makeSymbolTab(values);
    symTabUndef[30]                          = 0U;
    symTabUndef[31]                          = 0U;
    const std::vector<uint8_t> symTabDef     = makeSymbolTab(values);
    ObjectSymbolView views[kLinkMapCapacity] = {};
    views[root]                              = { hash, strTab, symTabUndef, 0x500000ULL, true };
    views[libc]                              = { hash, strTab, symTabUndef, 0x700000ULL, true };
    views[libm]                              = { hash, strTab, symTabDef, 0x900000ULL, true };
    uint64_t address                         = 0ULL;
    EXPECT_EQ(LoaderOps::resolveSymbolScoped(views, table, root, StringView("foo"), address), LoaderError::Ok);
    EXPECT_EQ(address, 0x901000ULL);
}

TEST(LoaderOpsTest, ScopedResolveReportsNotFoundAndInvalidRoot)
{
    LinkMapTable table;
    const uint32_t root                      = addObject(table, "app.so");
    const uint64_t values[4]                 = { 0ULL, 0x1000ULL, 0x2000ULL, 0x3000ULL };
    const std::vector<uint8_t> hash          = makeGnuHashSection();
    const std::vector<uint8_t> strTab        = makeStringTab();
    const std::vector<uint8_t> symTab        = makeSymbolTab(values);
    ObjectSymbolView views[kLinkMapCapacity] = {};
    views[root]                              = { hash, strTab, symTab, 0x500000ULL, true };
    uint64_t address                         = 0ULL;
    EXPECT_EQ(LoaderOps::resolveSymbolScoped(views, table, root, StringView("missing"), address),
        LoaderError::SymbolNotFound);
    EXPECT_EQ(
        LoaderOps::resolveSymbolScoped(views, table, 99U, StringView("foo"), address), LoaderError::InvalidDependency);
    EXPECT_EQ(
        LoaderOps::resolveSymbolScoped(views, table, 5U, StringView("foo"), address), LoaderError::InvalidDependency);
}

TEST(LoaderOpsTest, ScopedResolveRejectsInvalidDependency)
{
    LinkMapTable table;
    const uint32_t root                      = addObject(table, "app.so");
    table.entries[root].neededCount          = 1U;
    table.entries[root].neededIndices[0]     = 99U;
    const uint64_t values[4]                 = { 0ULL, 0x1000ULL, 0x2000ULL, 0x3000ULL };
    const std::vector<uint8_t> hash          = makeGnuHashSection();
    const std::vector<uint8_t> strTab        = makeStringTab();
    const std::vector<uint8_t> symTab        = makeSymbolTab(values);
    ObjectSymbolView views[kLinkMapCapacity] = {};
    views[root]                              = { hash, strTab, symTab, 0x500000ULL, true };
    uint64_t address                         = 0ULL;
    EXPECT_EQ(LoaderOps::resolveSymbolScoped(views, table, root, StringView("missing"), address),
        LoaderError::InvalidDependency);
}

TEST(LoaderOpsTest, GnuHashRejectsInvalidBloomShiftAndMeasuresBounds)
{
    std::vector<uint8_t> hash = makeGnuHashSection();
    size_t measuredBytes      = 0U;
    uint32_t symCount         = 0U;
    EXPECT_TRUE(victorios::elf::SymbolHash::measureGnuHashBounds(hash.data(), hash.size(), measuredBytes, symCount));
    EXPECT_EQ(measuredBytes, hash.size());
    EXPECT_GE(symCount, 4U);

    // bloomShift >= 32 must be rejected cleanly to avoid 32-bit shift UB.
    hash[12] = 32U;
    hash[13] = 0U;
    hash[14] = 0U;
    hash[15] = 0U;
    EXPECT_FALSE(victorios::elf::SymbolHash::measureGnuHashBounds(hash.data(), hash.size(), measuredBytes, symCount));
    const uint64_t values[4]          = { 0ULL, 0x1000ULL, 0x2000ULL, 0x3000ULL };
    const std::vector<uint8_t> strTab = makeStringTab();
    const std::vector<uint8_t> symTab = makeSymbolTab(values);
    uint32_t outIdx                   = 0U;
    EXPECT_EQ(victorios::elf::SymbolHash::gnuLookup(hash, strTab, symTab, StringView("foo"), outIdx),
        victorios::elf::HashError::InvalidHeader);
}

} // namespace
