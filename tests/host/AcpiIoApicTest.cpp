#include "victorios/hal/AcpiMadt.hpp"
#include "victorios/hal/IoApic.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <unordered_map>

namespace {

using namespace victorios::hal;

struct MockPhysMem {
    static inline std::unordered_map<uint64_t, const uint8_t*> regions {};

    static void reset()
    {
        regions.clear();
    }

    static void mapRegion(uint64_t phys, const void* ptr)
    {
        regions[phys] = static_cast<const uint8_t*>(ptr);
    }

    static const void* readPtr(uint64_t phys) noexcept
    {
        const auto it = regions.find(phys);
        return it != regions.end() ? it->second : nullptr;
    }
};

static_assert(PhysReadBackend<MockPhysMem>);

void finalizeSdtChecksum(uint8_t* table, size_t len)
{
    uint8_t sum = 0U;
    for (size_t i = 0U; i < len; ++i)
        sum = static_cast<uint8_t>(sum + table[i]);
    table[9] = static_cast<uint8_t>(table[9] - sum);
}

void finalizeRsdpChecksums(AcpiRsdp& rsdp)
{
    const auto* bytes = reinterpret_cast<const uint8_t*>(&rsdp);
    uint8_t sum       = 0U;
    for (size_t i = 0U; i < kAcpiRsdpV1Len; ++i)
        sum = static_cast<uint8_t>(sum + bytes[i]);
    rsdp.checksum = static_cast<uint8_t>(rsdp.checksum - sum);

    if (rsdp.revision >= 2U) {
        uint8_t extSum = 0U;
        for (size_t i = 0U; i < sizeof(AcpiRsdp); ++i)
            extSum = static_cast<uint8_t>(extSum + bytes[i]);
        rsdp.extChecksum = static_cast<uint8_t>(rsdp.extChecksum - extSum);
    }
}

struct MockIoApicMmio {
    static inline uint32_t sel { 0U };
    static inline std::unordered_map<uint32_t, uint32_t> regs {};

    static void reset(uint8_t id, uint8_t ver, uint8_t maxRedir)
    {
        sel = 0U;
        regs.clear();
        regs[kIoApicRegId]  = static_cast<uint32_t>(id) << 24U;
        regs[kIoApicRegVer] = (static_cast<uint32_t>(maxRedir) << 16U) | static_cast<uint32_t>(ver);
    }

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        if (offset == kIoApicRegSel)
            return sel;
        if (offset == kIoApicRegWin) {
            const auto it = regs.find(sel);
            return it != regs.end() ? it->second : 0U;
        }
        return 0U;
    }

    static void write32(uintptr_t, uint32_t offset, uint32_t value) noexcept
    {
        if (offset == kIoApicRegSel)
            sel = value;
        else if (offset == kIoApicRegWin)
            regs[sel] = value;
    }
};

static_assert(MmioDevice<MockIoApicMmio>);

} // namespace

TEST(AcpiIoApicTest, ParsesXsdtAndMadtTopologyAndResolvesIsaOverrides)
{
    MockPhysMem::reset();

    // Build MADT containing Local APIC (2 CPUs, 1 disabled), IOAPIC, ISO, and 64-bit LAPIC override.
    uint8_t madtBuf[sizeof(AcpiMadtHeader) + 8U + 8U + 12U + 10U + 12U] {};
    auto* madt = reinterpret_cast<AcpiMadtHeader*>(madtBuf);
    std::memcpy(madt->sdt.signature, "APIC", 4U);
    madt->sdt.length   = static_cast<uint32_t>(sizeof(madtBuf));
    madt->lapicAddress = 0xFEE00000U;
    madt->flags        = 1U;

    size_t off = sizeof(AcpiMadtHeader);
    // Entry 0: enabled CPU APIC ID 2
    madtBuf[off + 0] = kMadtEntryLocalApic;
    madtBuf[off + 1] = 8U;
    madtBuf[off + 2] = 0U;
    madtBuf[off + 3] = 2U;
    madtBuf[off + 4] = 1U;
    off += 8U;
    // Entry 0: disabled CPU APIC ID 5 (must be skipped)
    madtBuf[off + 0] = kMadtEntryLocalApic;
    madtBuf[off + 1] = 8U;
    madtBuf[off + 2] = 1U;
    madtBuf[off + 3] = 5U;
    madtBuf[off + 4] = 0U;
    off += 8U;
    // Entry 1: IOAPIC ID 1 @ 0xFEC01000, GSI base 0
    madtBuf[off + 0]       = kMadtEntryIoApic;
    madtBuf[off + 1]       = 12U;
    madtBuf[off + 2]       = 1U;
    const uint32_t ioAddr  = 0xFEC01000U;
    const uint32_t gsiBase = 0U;
    std::memcpy(madtBuf + off + 4U, &ioAddr, 4U);
    std::memcpy(madtBuf + off + 8U, &gsiBase, 4U);
    off += 12U;
    // Entry 2: ISO IRQ 9 -> GSI 21 active-low + level-triggered (flags 0x000F)
    madtBuf[off + 0]      = kMadtEntryIso;
    madtBuf[off + 1]      = 10U;
    madtBuf[off + 2]      = 0U;
    madtBuf[off + 3]      = 9U;
    const uint32_t isoGsi = 21U;
    std::memcpy(madtBuf + off + 4U, &isoGsi, 4U);
    madtBuf[off + 8U] = 0x0FU;
    madtBuf[off + 9U] = 0x00U;
    off += 10U;
    // Entry 5: 64-bit LAPIC address override
    madtBuf[off + 0]       = kMadtEntryLocalApicOverride;
    madtBuf[off + 1]       = 12U;
    const uint64_t lapic64 = 0x00000001FEE00000ULL;
    std::memcpy(madtBuf + off + 4U, &lapic64, 8U);
    finalizeSdtChecksum(madtBuf, sizeof(madtBuf));

    // Build unrelated DSDT + MADT pointers inside XSDT.
    uint8_t dummySdt[sizeof(AcpiSdtHeader)] {};
    std::memcpy(dummySdt, "FACP", 4U);
    reinterpret_cast<AcpiSdtHeader*>(dummySdt)->length = sizeof(AcpiSdtHeader);

    uint8_t xsdtBuf[sizeof(AcpiSdtHeader) + 16U] {};
    auto* xsdt = reinterpret_cast<AcpiSdtHeader*>(xsdtBuf);
    std::memcpy(xsdt->signature, "XSDT", 4U);
    xsdt->length              = static_cast<uint32_t>(sizeof(xsdtBuf));
    const uint64_t entries[2] = { 0x100000ULL, 0x200000ULL };
    std::memcpy(xsdtBuf + sizeof(AcpiSdtHeader), entries, sizeof(entries));
    finalizeSdtChecksum(xsdtBuf, sizeof(xsdtBuf));

    AcpiRsdp rsdp {};
    std::memcpy(rsdp.signature, "RSD PTR ", 8U);
    rsdp.revision    = 2U;
    rsdp.length      = sizeof(AcpiRsdp);
    rsdp.xsdtAddress = 0x300000ULL;
    finalizeRsdpChecksums(rsdp);

    MockPhysMem::mapRegion(0x100000ULL, dummySdt);
    MockPhysMem::mapRegion(0x200000ULL, madtBuf);
    MockPhysMem::mapRegion(0x300000ULL, xsdtBuf);
    MockPhysMem::mapRegion(0x400000ULL, &rsdp);

    MadtInfo info {};
    ASSERT_TRUE(AcpiMadtParser<MockPhysMem>::parse(0x400000ULL, info));
    EXPECT_EQ(info.lapicAddress, 0x00000001FEE00000ULL);
    ASSERT_EQ(info.cpuCount, 1U);
    EXPECT_EQ(info.cpuApicIds[0], 2U);
    ASSERT_EQ(info.ioApicCount, 1U);
    EXPECT_EQ(info.ioApics[0].id, 1U);
    EXPECT_EQ(info.ioApics[0].mmioAddress, 0xFEC01000ULL);
    EXPECT_EQ(info.ioApics[0].gsiBase, 0U);
    ASSERT_EQ(info.isoCount, 1U);
    EXPECT_EQ(info.isos[0].irqSource, 9U);
    EXPECT_EQ(info.isos[0].gsi, 21U);

    bool activeLow      = false;
    bool levelTriggered = false;
    EXPECT_EQ(info.resolveIsaIrq(9U, activeLow, levelTriggered), 21U);
    EXPECT_TRUE(activeLow);
    EXPECT_TRUE(levelTriggered);
    EXPECT_EQ(info.resolveIsaIrq(4U, activeLow, levelTriggered), 4U);
    EXPECT_FALSE(activeLow);
    EXPECT_FALSE(levelTriggered);
}

TEST(AcpiIoApicTest, SupportsRsdtFallbackAndRejectsInvalidTables)
{
    MockPhysMem::reset();

    uint8_t madtBuf[sizeof(AcpiMadtHeader)] {};
    auto* madt = reinterpret_cast<AcpiMadtHeader*>(madtBuf);
    std::memcpy(madt->sdt.signature, "APIC", 4U);
    madt->sdt.length   = sizeof(AcpiMadtHeader);
    madt->lapicAddress = 0xFEE00000U;
    finalizeSdtChecksum(madtBuf, sizeof(madtBuf));

    uint8_t rsdtBuf[sizeof(AcpiSdtHeader) + 8U] {};
    auto* rsdt = reinterpret_cast<AcpiSdtHeader*>(rsdtBuf);
    std::memcpy(rsdt->signature, "RSDT", 4U);
    rsdt->length              = sizeof(rsdtBuf);
    const uint32_t entries[2] = { 0U, 0x200000U };
    std::memcpy(rsdtBuf + sizeof(AcpiSdtHeader), entries, sizeof(entries));
    finalizeSdtChecksum(rsdtBuf, sizeof(rsdtBuf));

    AcpiRsdp rsdp {};
    std::memcpy(rsdp.signature, "RSD PTR ", 8U);
    rsdp.revision    = 0U;
    rsdp.rsdtAddress = 0x300000U;
    finalizeRsdpChecksums(rsdp);

    MockPhysMem::mapRegion(0x200000ULL, madtBuf);
    MockPhysMem::mapRegion(0x300000ULL, rsdtBuf);
    MockPhysMem::mapRegion(0x400000ULL, &rsdp);

    MadtInfo info {};
    EXPECT_TRUE(AcpiMadtParser<MockPhysMem>::parse(0x400000ULL, info));
    EXPECT_EQ(info.lapicAddress, 0xFEE00000ULL);

    EXPECT_FALSE(AcpiMadtParser<MockPhysMem>::parse(0ULL, info));
    EXPECT_FALSE(AcpiMadtParser<MockPhysMem>::parse(0x500000ULL, info));

    // Corrupt MADT checksum and verify rejection.
    madtBuf[10] ^= 0x55U;
    EXPECT_FALSE(AcpiMadtParser<MockPhysMem>::parse(0x400000ULL, info));
    madtBuf[10] ^= 0x55U;

    // Corrupt MADT record length and verify bounded parser rejects overrun.
    uint8_t badRecMadt[sizeof(AcpiMadtHeader) + 4U] {};
    std::memcpy(badRecMadt, madtBuf, sizeof(AcpiMadtHeader));
    reinterpret_cast<AcpiMadtHeader*>(badRecMadt)->sdt.length = sizeof(badRecMadt);
    badRecMadt[sizeof(AcpiMadtHeader) + 0]                    = 1U;
    badRecMadt[sizeof(AcpiMadtHeader) + 1]                    = 1U; // invalid < 2
    badRecMadt[9]                                             = 0U;
    finalizeSdtChecksum(badRecMadt, sizeof(badRecMadt));
    MockPhysMem::mapRegion(0x200000ULL, badRecMadt);
    EXPECT_FALSE(AcpiMadtParser<MockPhysMem>::parse(0x400000ULL, info));

    // Corrupt RSDP checksum & signature.
    rsdp.checksum ^= 0x01U;
    EXPECT_FALSE(AcpiMadtParser<MockPhysMem>::parse(0x400000ULL, info));
    rsdp.signature[0] = 'X';
    EXPECT_FALSE(AcpiMadtParser<MockPhysMem>::parse(0x400000ULL, info));
}

TEST(AcpiIoApicTest, InitializesIoApicRoutesRedirEntriesAndMasksPins)
{
    MockIoApicMmio::reset(2U, 0x20U, 23U);
    IoApic<MockIoApicMmio> ioApic;
    EXPECT_FALSE(ioApic.isInitialized());
    EXPECT_FALSE(ioApic.routeIrq(0U, IoApicRouteConfig { 48U, 0U, false, false, false }));
    EXPECT_FALSE(ioApic.maskPin(0U));
    EXPECT_FALSE(ioApic.unmaskPin(0U));
    EXPECT_EQ(ioApic.readRedirEntry(0U), UINT64_MAX);
    EXPECT_FALSE(ioApic.initialize(0U, 0U));

    MockIoApicMmio::reset(2U, 0x20U, 99U); // > 64 entries rejected
    EXPECT_FALSE(ioApic.initialize(0xFFFFA00000001000ULL, 0U));

    MockIoApicMmio::reset(2U, 0x20U, 23U);
    ASSERT_TRUE(ioApic.initialize(0xFFFFA00000001000ULL, 0U));
    EXPECT_TRUE(ioApic.isInitialized());
    EXPECT_EQ(ioApic.id(), 2U);
    EXPECT_EQ(ioApic.version(), 0x20U);
    EXPECT_EQ(ioApic.entryCount(), 24U);
    EXPECT_EQ(ioApic.gsiBase(), 0U);

    // Every initialized pin starts masked.
    EXPECT_NE(ioApic.readRedirEntry(11U) & kIoApicFlagMasked, 0ULL);

    // Route pin 11 to vector 59, LAPIC ID 3, active-low, level-triggered, masked.
    ASSERT_TRUE(ioApic.routeIrq(11U, IoApicRouteConfig { 59U, 3U, true, true, true }));
    uint64_t redir = ioApic.readRedirEntry(11U);
    EXPECT_EQ(redir & 0xFFULL, 59ULL);
    EXPECT_EQ((redir >> 56U) & 0xFFULL, 3ULL);
    EXPECT_NE(redir & kIoApicFlagActiveLow, 0ULL);
    EXPECT_NE(redir & kIoApicFlagLevelTriggered, 0ULL);
    EXPECT_NE(redir & kIoApicFlagMasked, 0ULL);

    ASSERT_TRUE(ioApic.unmaskPin(11U));
    redir = ioApic.readRedirEntry(11U);
    EXPECT_EQ(redir & kIoApicFlagMasked, 0ULL);

    ASSERT_TRUE(ioApic.maskPin(11U));
    EXPECT_NE(ioApic.readRedirEntry(11U) & kIoApicFlagMasked, 0ULL);

    EXPECT_FALSE(ioApic.routeIrq(24U, IoApicRouteConfig { 59U, 0U, false, false, false }));
    EXPECT_FALSE(ioApic.maskPin(24U));
    EXPECT_FALSE(ioApic.unmaskPin(24U));
    EXPECT_EQ(ioApic.readRedirEntry(24U), UINT64_MAX);
}

namespace {

struct MultiMockIoApicMmio {
    struct Chip {
        uint32_t sel { 0U };
        std::unordered_map<uint32_t, uint32_t> regs {};
    };
    static inline std::unordered_map<uintptr_t, Chip> chips {};

    static void add(uintptr_t base, uint8_t id, uint8_t maxRedir)
    {
        Chip chip;
        chip.regs[kIoApicRegId]  = static_cast<uint32_t>(id) << 24U;
        chip.regs[kIoApicRegVer] = (static_cast<uint32_t>(maxRedir) << 16U) | 0x20U;
        chips[base]              = chip;
    }

    static uint32_t read32(uintptr_t base, uint32_t offset) noexcept
    {
        Chip& chip = chips[base];
        if (offset == kIoApicRegSel)
            return chip.sel;
        if (offset == kIoApicRegWin) {
            const auto it = chip.regs.find(chip.sel);
            return (it != chip.regs.end()) ? it->second : 0U;
        }
        return 0U;
    }

    static void write32(uintptr_t base, uint32_t offset, uint32_t value) noexcept
    {
        Chip& chip = chips[base];
        if (offset == kIoApicRegSel)
            chip.sel = value;
        else if (offset == kIoApicRegWin)
            chip.regs[chip.sel] = value;
    }
};

} // namespace

TEST(AcpiIoApicTest, RoutesAcrossDualIoApicsAndRejectsOverlap)
{
    MultiMockIoApicMmio::chips.clear();
    MultiMockIoApicMmio::add(0x1000U, 0U, 23U); // GSI 0..23
    MultiMockIoApicMmio::add(0x2000U, 1U, 23U); // GSI 24..47
    MultiMockIoApicMmio::add(0x3000U, 2U, 23U); // Overlapping GSI 20..43

    IoApicRouter<MultiMockIoApicMmio> router;
    EXPECT_FALSE(router.isInitialized());
    ASSERT_TRUE(router.addController(0x1000U, 0U));
    ASSERT_TRUE(router.addController(0x2000U, 24U));
    EXPECT_FALSE(router.addController(0x3000U, 20U));
    EXPECT_EQ(router.controllerCount(), 2U);
    EXPECT_EQ(router.totalPins(), 48U);
    EXPECT_TRUE(router.ownsGsi(18U));
    EXPECT_TRUE(router.ownsGsi(43U));
    EXPECT_FALSE(router.ownsGsi(48U));

    ASSERT_TRUE(router.routeGsi(43U, IoApicRouteConfig { 91U, 2U, true, true, true }));
    const uint64_t entry = router.readGsiRedirEntry(43U);
    EXPECT_EQ(entry & 0xFFULL, 91ULL);
    EXPECT_EQ((entry >> 56U) & 0xFFULL, 2ULL);
    EXPECT_NE(entry & kIoApicFlagMasked, 0ULL);
    ASSERT_TRUE(router.unmaskGsi(43U));
    EXPECT_EQ(router.readGsiRedirEntry(43U) & kIoApicFlagMasked, 0ULL);
    ASSERT_TRUE(router.maskGsi(43U));
    EXPECT_NE(router.readGsiRedirEntry(43U) & kIoApicFlagMasked, 0ULL);
    EXPECT_FALSE(router.maskGsi(60U));
}
