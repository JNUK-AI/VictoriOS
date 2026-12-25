#include "victorios/boot/BootInfo.hpp"

#include <gtest/gtest.h>

using victorios::boot::BootInfo;
using victorios::boot::BootModule;
using victorios::boot::kBootInfoMagic;
using victorios::boot::kBootInfoVersion;
using victorios::boot::kMaxBootModules;
using victorios::boot::kMaxMemoryRegions;
using victorios::boot::MemoryKind;
using victorios::boot::MemoryRegion;

TEST(BootInfoTest, ValidBootInfoComputesUsableBytes)
{
    const MemoryRegion regions[] = {
        { 0x100000ULL, 0x200000ULL, MemoryKind::Usable, 0U },
        { 0x300000ULL, 0x100000ULL, MemoryKind::Reserved, 0U },
        { 0x400000ULL, 0x400000ULL, MemoryKind::Usable, 0U },
        { 0x1000000ULL, 0x050000ULL, MemoryKind::KernelAndModules, 0U },
    };

    const BootModule modules[] = {
        { 0x2000000ULL, 0xFFFF800002000000ULL, 0x2000ULL, "init.elf" },
        { 0x2002000ULL, 0xFFFF800002002000ULL, 0x2000ULL, "client.elf" },
    };

    const BootInfo info {
        .magic              = kBootInfoMagic,
        .version            = kBootInfoVersion,
        .regionCount        = 4U,
        .kernelPhysicalBase = 0x1000000ULL,
        .kernelVirtualBase  = 0xFFFFFFFF80000000ULL,
        .kernelSizeBytes    = 0x50000ULL,
        .hhdmOffset         = 0xFFFF800000000000ULL,
        .pml4PhysicalBase   = 0x200000ULL,
        .acpiRsdpPhysical   = 0x7FF000ULL,
        .totalUsableBytes   = 0x600000ULL,
        .regions            = regions,
        .moduleCount        = 2U,
        .reserved0          = 0U,
        .modules            = modules,
        .bootEntropy        = { 0x11U, 0x22U, 0x33U, 0x44U },
    };

    EXPECT_EQ(sizeof(BootInfo), 128U);
    EXPECT_EQ(kBootInfoVersion, 4U);
    EXPECT_EQ(info.bootEntropy[0], 0x11U);
    EXPECT_EQ(info.bootEntropy[3], 0x44U);
    EXPECT_TRUE(info.isValid());
    EXPECT_EQ(info.computeUsableBytes(), 0x600000ULL);
    ASSERT_NE(info.findModule("init.elf"), nullptr);
    EXPECT_EQ(info.findModule("init.elf")->physicalBase, 0x2000000ULL);
    ASSERT_NE(info.findModule("client.elf"), nullptr);
    EXPECT_EQ(info.findModule("missing.elf"), nullptr);
    EXPECT_EQ(info.findModule(""), nullptr);
}

TEST(BootInfoTest, RejectsInvalidHeaderFields)
{
    const MemoryRegion region { 0x100000ULL, 0x100000ULL, MemoryKind::Usable, 0U };

    BootInfo badMagic { };
    badMagic.magic       = 0xDEADBEEFULL;
    badMagic.version     = kBootInfoVersion;
    badMagic.hhdmOffset  = 0xFFFF800000000000ULL;
    badMagic.regionCount = 1U;
    badMagic.regions     = &region;
    EXPECT_FALSE(badMagic.isValid());
    EXPECT_EQ(badMagic.computeUsableBytes(), 0ULL);

    BootInfo badVersion { };
    badVersion.magic       = kBootInfoMagic;
    badVersion.version     = kBootInfoVersion + 1U;
    badVersion.hhdmOffset  = 0xFFFF800000000000ULL;
    badVersion.regionCount = 1U;
    badVersion.regions     = &region;
    EXPECT_FALSE(badVersion.isValid());

    BootInfo missingHhdm { };
    missingHhdm.magic       = kBootInfoMagic;
    missingHhdm.version     = kBootInfoVersion;
    missingHhdm.hhdmOffset  = 0ULL;
    missingHhdm.regionCount = 1U;
    missingHhdm.regions     = &region;
    EXPECT_FALSE(missingHhdm.isValid());

    BootInfo zeroRegions { };
    zeroRegions.magic       = kBootInfoMagic;
    zeroRegions.version     = kBootInfoVersion;
    zeroRegions.hhdmOffset  = 0xFFFF800000000000ULL;
    zeroRegions.regionCount = 0U;
    zeroRegions.regions     = &region;
    EXPECT_FALSE(zeroRegions.isValid());

    BootInfo tooManyRegions { };
    tooManyRegions.magic       = kBootInfoMagic;
    tooManyRegions.version     = kBootInfoVersion;
    tooManyRegions.hhdmOffset  = 0xFFFF800000000000ULL;
    tooManyRegions.regionCount = kMaxMemoryRegions + 1U;
    tooManyRegions.regions     = &region;
    EXPECT_FALSE(tooManyRegions.isValid());

    BootInfo nullRegions { };
    nullRegions.magic       = kBootInfoMagic;
    nullRegions.version     = kBootInfoVersion;
    nullRegions.hhdmOffset  = 0xFFFF800000000000ULL;
    nullRegions.regionCount = 1U;
    nullRegions.regions     = nullptr;
    EXPECT_FALSE(nullRegions.isValid());
    EXPECT_EQ(nullRegions.findModule("init.elf"), nullptr);

    BootInfo tooManyModules { };
    tooManyModules.magic       = kBootInfoMagic;
    tooManyModules.version     = kBootInfoVersion;
    tooManyModules.hhdmOffset  = 0xFFFF800000000000ULL;
    tooManyModules.regionCount = 1U;
    tooManyModules.regions     = &region;
    tooManyModules.moduleCount = kMaxBootModules + 1U;
    EXPECT_FALSE(tooManyModules.isValid());

    BootInfo nullModules { };
    nullModules.magic       = kBootInfoMagic;
    nullModules.version     = kBootInfoVersion;
    nullModules.hhdmOffset  = 0xFFFF800000000000ULL;
    nullModules.regionCount = 1U;
    nullModules.regions     = &region;
    nullModules.moduleCount = 1U;
    nullModules.modules     = nullptr;
    EXPECT_FALSE(nullModules.isValid());
}
