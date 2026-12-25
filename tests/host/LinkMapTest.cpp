#include "victorios/elf/LinkMap.hpp"

#include <gtest/gtest.h>
#include <string>

namespace {

using victorios::elf::DynamicInfo;
using victorios::elf::GlobalScope;
using victorios::elf::kLinkMapCapacity;
using victorios::elf::kLinkMapNeededMax;
using victorios::elf::kLinkMapSonameMax;
using victorios::elf::LinkMapError;
using victorios::elf::LinkMapTable;
using victorios::types::StringView;

LinkMapError addObject(LinkMapTable& table, const char* soname, uint32_t& outIndex)
{
    const DynamicInfo dyn { };
    return table.add(StringView(soname), 0x400000ULL, dyn, 1ULL, outIndex);
}

TEST(LinkMapTableTest, AddStoresObjectFields)
{
    LinkMapTable table;
    DynamicInfo dyn { };
    dyn.strTab     = 0x1234ULL;
    uint32_t index = 99U;
    EXPECT_EQ(table.add(StringView("libc.so"), 0x500000ULL, dyn, 3ULL, index), LinkMapError::Ok);
    EXPECT_EQ(index, 0U);
    EXPECT_TRUE(table.entries[index].used);
    EXPECT_EQ(table.entries[index].loadBias, 0x500000ULL);
    EXPECT_EQ(table.entries[index].dyn.strTab, 0x1234ULL);
    EXPECT_EQ(table.entries[index].tlsModuleId, 3ULL);
    EXPECT_EQ(table.entries[index].refCount, 1U);
    EXPECT_STREQ(table.entries[index].soname, "libc.so");
}

TEST(LinkMapTableTest, FindMatchesLoadedObjects)
{
    LinkMapTable table;
    uint32_t first  = 0U;
    uint32_t second = 0U;
    ASSERT_EQ(addObject(table, "libc.so", first), LinkMapError::Ok);
    ASSERT_EQ(addObject(table, "libfoo.so", second), LinkMapError::Ok);
    EXPECT_EQ(table.find(StringView("libc.so")), 0);
    EXPECT_EQ(table.find(StringView("libfoo.so")), 1);
    EXPECT_EQ(table.find(StringView("libmissing.so")), -1);
    EXPECT_NE(first, second);
}

TEST(LinkMapTableTest, AddRejectsDuplicateSoname)
{
    LinkMapTable table;
    uint32_t index = 0U;
    ASSERT_EQ(addObject(table, "libc.so", index), LinkMapError::Ok);
    uint32_t other = 0U;
    EXPECT_EQ(addObject(table, "libc.so", other), LinkMapError::DuplicateSoname);
}

TEST(LinkMapTableTest, AddRejectsLongSoname)
{
    LinkMapTable table;
    uint32_t index = 0U;
    const std::string tooLong(kLinkMapSonameMax + 1U, 'x');
    EXPECT_EQ(table.add(StringView(tooLong.c_str()), 0ULL, DynamicInfo { }, 0ULL, index), LinkMapError::SonameTooLong);
    const std::string exactMax(kLinkMapSonameMax, 'y');
    EXPECT_EQ(table.add(StringView(exactMax.c_str()), 0ULL, DynamicInfo { }, 0ULL, index), LinkMapError::Ok);
}

TEST(LinkMapTableTest, AddRejectsFullTable)
{
    LinkMapTable table;
    for (uint32_t i = 0U; i < kLinkMapCapacity; ++i) {
        const std::string name = "obj" + std::to_string(i);
        uint32_t index         = 0U;
        ASSERT_EQ(table.add(StringView(name.c_str()), 0ULL, DynamicInfo { }, 0ULL, index), LinkMapError::Ok);
    }
    uint32_t index = 0U;
    EXPECT_EQ(addObject(table, "overflow.so", index), LinkMapError::TableFull);
}

TEST(LinkMapTableTest, RetainAndReleaseAdjustRefCount)
{
    LinkMapTable table;
    uint32_t index = 0U;
    ASSERT_EQ(addObject(table, "libc.so", index), LinkMapError::Ok);
    EXPECT_EQ(table.retain(index), LinkMapError::Ok);
    EXPECT_EQ(table.entries[index].refCount, 2U);

    bool unload = true;
    EXPECT_EQ(table.release(index, unload), LinkMapError::Ok);
    EXPECT_FALSE(unload);
    EXPECT_EQ(table.entries[index].refCount, 1U);
    EXPECT_EQ(table.release(index, unload), LinkMapError::Ok);
    EXPECT_TRUE(unload);
    EXPECT_EQ(table.entries[index].refCount, 0U);
    EXPECT_EQ(table.release(index, unload), LinkMapError::RefCountUnderflow);
}

TEST(LinkMapTableTest, InvalidIndicesReturnNotFound)
{
    LinkMapTable table;
    bool unload = false;
    EXPECT_EQ(table.retain(99U), LinkMapError::NotFound);
    EXPECT_EQ(table.release(99U, unload), LinkMapError::NotFound);
    EXPECT_EQ(table.remove(99U), LinkMapError::NotFound);
    EXPECT_EQ(table.linkDependencies(99U, { }), LinkMapError::NotFound);
    EXPECT_EQ(table.release(0U, unload), LinkMapError::NotFound);
}

TEST(LinkMapTableTest, RemoveClearsUnreferencedEntry)
{
    LinkMapTable table;
    uint32_t index = 0U;
    ASSERT_EQ(addObject(table, "libc.so", index), LinkMapError::Ok);
    EXPECT_EQ(table.remove(index), LinkMapError::StillReferenced);

    bool unload = false;
    ASSERT_EQ(table.release(index, unload), LinkMapError::Ok);
    EXPECT_TRUE(unload);
    EXPECT_EQ(table.remove(index), LinkMapError::Ok);
    EXPECT_EQ(table.find(StringView("libc.so")), -1);

    uint32_t again = 99U;
    EXPECT_EQ(addObject(table, "libc.so", again), LinkMapError::Ok);
    EXPECT_EQ(again, index);
}

TEST(LinkMapTableTest, RemoveBlockedByDependentObject)
{
    LinkMapTable table;
    uint32_t libc = 0U;
    uint32_t foo  = 0U;
    ASSERT_EQ(addObject(table, "libc.so", libc), LinkMapError::Ok);
    ASSERT_EQ(addObject(table, "libfoo.so", foo), LinkMapError::Ok);
    const StringView needed[1] = { StringView("libc.so") };
    ASSERT_EQ(table.linkDependencies(foo, needed), LinkMapError::Ok);

    bool unload = false;
    ASSERT_EQ(table.release(foo, unload), LinkMapError::Ok);
    ASSERT_EQ(table.release(libc, unload), LinkMapError::Ok);
    EXPECT_EQ(table.remove(libc), LinkMapError::StillReferenced);
    EXPECT_EQ(table.remove(foo), LinkMapError::Ok);
    EXPECT_EQ(table.remove(libc), LinkMapError::Ok);
}

TEST(LinkMapTableTest, LinkDependenciesResolvesIndices)
{
    LinkMapTable table;
    uint32_t libc = 0U;
    uint32_t libm = 0U;
    uint32_t foo  = 0U;
    ASSERT_EQ(addObject(table, "libc.so", libc), LinkMapError::Ok);
    ASSERT_EQ(addObject(table, "libm.so", libm), LinkMapError::Ok);
    ASSERT_EQ(addObject(table, "libfoo.so", foo), LinkMapError::Ok);
    const StringView needed[2] = { StringView("libc.so"), StringView("libm.so") };
    EXPECT_EQ(table.linkDependencies(foo, needed), LinkMapError::Ok);
    EXPECT_EQ(table.entries[foo].neededCount, 2U);
    EXPECT_EQ(table.entries[foo].neededIndices[0], libc);
    EXPECT_EQ(table.entries[foo].neededIndices[1], libm);
}

TEST(LinkMapTableTest, LinkDependenciesRejectsMissingName)
{
    LinkMapTable table;
    uint32_t foo = 0U;
    ASSERT_EQ(addObject(table, "libfoo.so", foo), LinkMapError::Ok);
    const StringView needed[1] = { StringView("libmissing.so") };
    EXPECT_EQ(table.linkDependencies(foo, needed), LinkMapError::DependencyMissing);
    EXPECT_EQ(table.entries[foo].neededCount, 0U);
}

TEST(LinkMapTableTest, LinkDependenciesRejectsSelfReference)
{
    LinkMapTable table;
    uint32_t foo = 0U;
    ASSERT_EQ(addObject(table, "libfoo.so", foo), LinkMapError::Ok);
    const StringView needed[1] = { StringView("libfoo.so") };
    EXPECT_EQ(table.linkDependencies(foo, needed), LinkMapError::SelfDependency);
}

TEST(LinkMapTableTest, LinkDependenciesRejectsTooManyNames)
{
    LinkMapTable table;
    uint32_t foo = 0U;
    ASSERT_EQ(addObject(table, "libfoo.so", foo), LinkMapError::Ok);
    const StringView many[kLinkMapNeededMax + 1U] = { };
    EXPECT_EQ(table.linkDependencies(foo, many), LinkMapError::TooManyDependencies);
}

TEST(LinkMapTableTest, ClearResetsAllEntries)
{
    LinkMapTable table;
    uint32_t index = 0U;
    ASSERT_EQ(addObject(table, "libc.so", index), LinkMapError::Ok);
    table.clear();
    EXPECT_EQ(table.find(StringView("libc.so")), -1);
    uint32_t again = 99U;
    EXPECT_EQ(addObject(table, "libc.so", again), LinkMapError::Ok);
    EXPECT_EQ(again, 0U);
}

TEST(GlobalScopeTest, AddDeduplicatesAndChecksMembership)
{
    GlobalScope scope;
    EXPECT_EQ(scope.add(0U), LinkMapError::Ok);
    EXPECT_EQ(scope.add(0U), LinkMapError::Ok);
    EXPECT_EQ(scope.count, 1U);
    EXPECT_EQ(scope.add(1U), LinkMapError::Ok);
    EXPECT_EQ(scope.count, 2U);
    EXPECT_TRUE(scope.contains(0U));
    EXPECT_TRUE(scope.contains(1U));
    EXPECT_FALSE(scope.contains(2U));
}

TEST(GlobalScopeTest, AddRejectsFullScope)
{
    GlobalScope scope;
    for (uint32_t i = 0U; i < kLinkMapCapacity; ++i)
        ASSERT_EQ(scope.add(i), LinkMapError::Ok);
    EXPECT_EQ(scope.add(kLinkMapCapacity), LinkMapError::ScopeFull);
    scope.clear();
    EXPECT_EQ(scope.count, 0U);
    EXPECT_EQ(scope.add(0U), LinkMapError::Ok);
}

TEST(GlobalScopeTest, RemovePreservesOrderAndMembership)
{
    GlobalScope scope;
    ASSERT_EQ(scope.add(0U), LinkMapError::Ok);
    ASSERT_EQ(scope.add(1U), LinkMapError::Ok);
    ASSERT_EQ(scope.add(2U), LinkMapError::Ok);
    EXPECT_TRUE(scope.remove(1U));
    EXPECT_EQ(scope.count, 2U);
    EXPECT_TRUE(scope.contains(0U));
    EXPECT_FALSE(scope.contains(1U));
    EXPECT_TRUE(scope.contains(2U));
    EXPECT_EQ(scope.indices[0], 0U);
    EXPECT_EQ(scope.indices[1], 2U);
}

TEST(GlobalScopeTest, RemoveReportsMissingIndex)
{
    GlobalScope scope;
    ASSERT_EQ(scope.add(3U), LinkMapError::Ok);
    EXPECT_FALSE(scope.remove(7U));
    EXPECT_EQ(scope.count, 1U);
    EXPECT_TRUE(scope.contains(3U));
    EXPECT_TRUE(scope.remove(3U));
    EXPECT_EQ(scope.count, 0U);
    EXPECT_FALSE(scope.remove(3U));
}

} // namespace
