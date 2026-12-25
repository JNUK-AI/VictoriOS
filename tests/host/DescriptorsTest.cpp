#include "victorios/arch/x86_64/Descriptors.hpp"

#include <gtest/gtest.h>

using namespace victorios::arch::x86_64;

TEST(DescriptorsTest, BuildsGdtWithKernelUserSegmentsAnd64BitTss)
{
    alignas(16) Tss64 tss { };
    tss.rsp0      = 0xFFFFFFFF80010000ULL;
    tss.ist1      = 0xFFFFFFFF80020000ULL;
    tss.iomapBase = sizeof(Tss64);
    EXPECT_EQ(tss.rsp0, 0xFFFFFFFF80010000ULL);
    EXPECT_EQ(tss.ist1, 0xFFFFFFFF80020000ULL);
    EXPECT_EQ(tss.iomapBase, sizeof(Tss64));

    GdtTable gdt;
    constexpr uint64_t kFakeTssAddr = 0xFFFF800012345678ULL;
    gdt.initialize(kFakeTssAddr);

    EXPECT_EQ(gdt.entries[0], 0ULL);
    EXPECT_EQ(gdt.entries[1], 0x00AF9A000000FFFFULL);
    EXPECT_EQ(gdt.entries[2], 0x00CF92000000FFFFULL);
    EXPECT_EQ(gdt.entries[3], 0x00CFF2000000FFFFULL);
    EXPECT_EQ(gdt.entries[4], 0x00AFFA000000FFFFULL);

    const uint64_t low               = gdt.entries[5];
    const uint64_t high              = gdt.entries[6];
    const uint64_t reconstructedBase = ((low >> 16U) & 0xFFFFULL) | (((low >> 32U) & 0xFFULL) << 16U)
        | (((low >> 56U) & 0xFFULL) << 24U) | (high << 32U);
    EXPECT_EQ(reconstructedBase, kFakeTssAddr);
    EXPECT_EQ(low & 0xFFFFULL, sizeof(Tss64) - 1U);
    EXPECT_EQ((low >> 40U) & 0xFFULL, 0x89ULL);

    const GdtDescriptor gdtr = gdt.descriptor();
    EXPECT_EQ(gdtr.limit, sizeof(gdt.entries) - 1U);
    EXPECT_EQ(gdtr.base, reinterpret_cast<uint64_t>(gdt.entries));
}

TEST(DescriptorsTest, ConfiguresIdtGatesWithSplitHandlerAndIst)
{
    IdtTable idt;
    constexpr uint64_t kHandler = 0xFFFFFFFF80001234ULL;
    idt.setGate(kVectorDoubleFault, kHandler, kSelectorKernelCode, kIdtAttrInterruptGate, 1U);

    const IdtEntry& entry        = idt.entries[kVectorDoubleFault];
    const uint64_t reconstructed = static_cast<uint64_t>(entry.offsetLow)
        | (static_cast<uint64_t>(entry.offsetMid) << 16U) | (static_cast<uint64_t>(entry.offsetHigh) << 32U);

    EXPECT_EQ(reconstructed, kHandler);
    EXPECT_EQ(entry.selector, kSelectorKernelCode);
    EXPECT_EQ(entry.attributes, kIdtAttrInterruptGate);
    EXPECT_EQ(entry.ist, 1U);
    EXPECT_EQ(entry.reserved, 0U);

    const IdtDescriptor idtr = idt.descriptor();
    EXPECT_EQ(idtr.limit, sizeof(idt.entries) - 1U);
    EXPECT_EQ(idtr.base, reinterpret_cast<uint64_t>(idt.entries));

    EXPECT_EQ(kVectorDebug, 1U);
    idt.setGate(kVectorDebug, kHandler, kSelectorKernelCode, kIdtAttrInterruptGate, 4U);
    EXPECT_EQ(idt.entries[kVectorDebug].ist, 4U);
}
