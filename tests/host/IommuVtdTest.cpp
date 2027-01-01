#include "victorios/hal/IommuVtd.hpp"

#include <array>
#include <cstring>
#include <gtest/gtest.h>
#include <vector>

namespace {

using namespace victorios::hal;

uint8_t acpiChecksum(const void* data, size_t len)
{
    const auto* bytes = static_cast<const uint8_t*>(data);
    uint8_t sum       = 0U;
    for (size_t i = 0U; i < len; ++i)
        sum = static_cast<uint8_t>(sum + bytes[i]);
    return static_cast<uint8_t>(256U - sum);
}

struct MockAcpiBus {
    static inline std::vector<std::pair<uint64_t, const void*>> map;

    static void clear()
    {
        map.clear();
    }

    static void add(uint64_t phys, const void* ptr)
    {
        for (auto& entry : map) {
            if (entry.first == phys) {
                entry.second = ptr;
                return;
            }
        }
        map.emplace_back(phys, ptr);
    }

    static const void* readPtr(uint64_t phys) noexcept
    {
        for (const auto& entry : map) {
            if (entry.first == phys)
                return entry.second;
        }
        return nullptr;
    }
};

struct MockVtdPageBackend {
    static constexpr size_t kMaxFrames = 64U;
    std::vector<std::array<uint8_t, victorios::mm::kPageSize4K>> frames { kMaxFrames };
    size_t nextFrame { 1U };
    size_t allocLimit { kMaxFrames };

    uint64_t allocateZeroedFrame() noexcept
    {
        if (nextFrame >= allocLimit)
            return 0ULL;
        const size_t idx = nextFrame++;
        frames[idx].fill(0U);
        return static_cast<uint64_t>(idx) * victorios::mm::kPageSize4K;
    }

    bool freeFrame(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / victorios::mm::kPageSize4K);
        return idx > 0U && idx < frames.size();
    }

    void* physToVirt(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / victorios::mm::kPageSize4K);
        if (idx == 0U || idx >= frames.size())
            return nullptr;
        return frames[idx].data();
    }
};

struct MockVtdRegIo {
    static inline uint64_t cap { kVtdCapSagaw39 | kVtdCapSagaw48 };
    static inline uint64_t ecap { 0x10ULL << 8U }; // IRO offset 0x100
    static inline uint32_t gsts { 0U };
    [[maybe_unused]] static inline uint32_t gcmdWrites { 0U };
    static inline uint32_t lastGcmd { 0U };
    static inline uint64_t rtaddr { 0ULL };
    static inline uint64_t irta { 0ULL };
    static inline uint64_t ccmd { 0ULL };
    static inline uint64_t iotlb { 0ULL };
    static inline uint32_t fsts { 0U };
    static inline bool ackSrtp { true };
    static inline bool ackSirtp { true };
    static inline bool ackIre { true };
    static inline bool ackTe { true };
    static inline bool clearIcc { true };
    static inline bool clearIvt { true };

    static void reset()
    {
        cap        = kVtdCapSagaw39 | kVtdCapSagaw48;
        ecap       = 0x10ULL << 8U;
        gsts       = 0U;
        gcmdWrites = 0U;
        lastGcmd   = 0U;
        rtaddr     = 0ULL;
        irta       = 0ULL;
        ccmd       = 0ULL;
        iotlb      = 0ULL;
        fsts       = 0U;
        ackSrtp    = true;
        ackSirtp   = true;
        ackIre     = true;
        ackTe      = true;
        clearIcc   = true;
        clearIvt   = true;
    }

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        if (offset == kVtdRegGsts)
            return gsts;
        if (offset == kVtdRegFsts)
            return fsts;
        return 0U;
    }

    static void write32(uintptr_t, uint32_t offset, uint32_t value) noexcept
    {
        if (offset == kVtdRegGcmd) {
            ++gcmdWrites;
            lastGcmd = value;
            if ((value & kVtdGcmdSrtp) != 0U && ackSrtp)
                gsts |= kVtdGcmdSrtp;
            if ((value & kVtdGcmdSirtp) != 0U && ackSirtp)
                gsts |= kVtdGcmdSirtp;
            if ((value & kVtdGcmdIre) != 0U && ackIre)
                gsts |= kVtdGcmdIre;
            if ((value & kVtdGcmdTe) != 0U && ackTe)
                gsts |= kVtdGcmdTe;
        }
    }

    static uint64_t read64(uintptr_t, uint32_t offset) noexcept
    {
        if (offset == kVtdRegCap)
            return cap;
        if (offset == kVtdRegEcap)
            return ecap;
        if (offset == kVtdRegRtaddr)
            return rtaddr;
        if (offset == kVtdRegIrta)
            return irta;
        if (offset == kVtdRegCcmd)
            return ccmd;
        if (offset == 0x108U)
            return iotlb;
        return 0ULL;
    }

    static void write64(uintptr_t, uint32_t offset, uint64_t value) noexcept
    {
        if (offset == kVtdRegRtaddr)
            rtaddr = value;
        else if (offset == kVtdRegIrta)
            irta = value;
        else if (offset == kVtdRegCcmd)
            ccmd = clearIcc ? (value & ~kVtdCcmdIcc) : value;
        else if (offset == 0x108U)
            iotlb = clearIvt ? (value & ~kVtdIotlbIvt) : value;
    }
};

std::vector<uint8_t> makeDmarTable(uint64_t regBase, uint8_t flags, uint16_t segment, bool includeExtraRecord = false)
{
    const size_t extraLen = includeExtraRecord ? 24U : 0U;
    std::vector<uint8_t> buf(sizeof(AcpiDmarHeader) + 16U + extraLen, 0U);
    auto* hdr = reinterpret_cast<AcpiDmarHeader*>(buf.data());
    std::memcpy(hdr->sdt.signature, "DMAR", 4U);
    hdr->sdt.length       = static_cast<uint32_t>(buf.size());
    hdr->hostAddressWidth = 38U;

    uint8_t* drhd = buf.data() + sizeof(AcpiDmarHeader);
    drhd[0]       = 0U;
    drhd[1]       = 0U;
    drhd[2]       = 16U;
    drhd[3]       = 0U;
    drhd[4]       = flags;
    std::memcpy(drhd + 6U, &segment, sizeof(segment));
    std::memcpy(drhd + 8U, &regBase, sizeof(regBase));

    if (includeExtraRecord) {
        uint8_t* extra       = drhd + 16U;
        extra[0]             = 1U;
        extra[2]             = 24U;
        const uint64_t base  = 0x1000ULL;
        const uint64_t limit = 0x2FFFULL;
        std::memcpy(extra + 8U, &base, sizeof(base));
        std::memcpy(extra + 16U, &limit, sizeof(limit));
    }

    hdr->sdt.checksum = acpiChecksum(buf.data(), buf.size());
    return buf;
}

} // namespace

TEST(IommuVtdTest, ParsesXsdtAndRsdtDmarTablesAndRejectsInvalidTables)
{
    MockAcpiBus::clear();

    auto dmar = makeDmarTable(0xFED90000ULL, kDmarDrhdIncludePciAll, 0U, true);
    std::vector<uint8_t> xsdt(sizeof(AcpiSdtHeader) + 8U, 0U);
    auto* xsdtHdr = reinterpret_cast<AcpiSdtHeader*>(xsdt.data());
    std::memcpy(xsdtHdr->signature, "XSDT", 4U);
    xsdtHdr->length         = static_cast<uint32_t>(xsdt.size());
    const uint64_t dmarPhys = 0x3000ULL;
    std::memcpy(xsdt.data() + sizeof(AcpiSdtHeader), &dmarPhys, sizeof(dmarPhys));
    xsdtHdr->checksum = acpiChecksum(xsdt.data(), xsdt.size());

    std::vector<uint8_t> rsdt(sizeof(AcpiSdtHeader) + 4U, 0U);
    auto* rsdtHdr = reinterpret_cast<AcpiSdtHeader*>(rsdt.data());
    std::memcpy(rsdtHdr->signature, "RSDT", 4U);
    rsdtHdr->length           = static_cast<uint32_t>(rsdt.size());
    const uint32_t dmarPhys32 = 0x3000U;
    std::memcpy(rsdt.data() + sizeof(AcpiSdtHeader), &dmarPhys32, sizeof(dmarPhys32));
    rsdtHdr->checksum = acpiChecksum(rsdt.data(), rsdt.size());

    AcpiRsdp rsdp {};
    std::memcpy(rsdp.signature, "RSD PTR ", 8U);
    rsdp.revision    = 2U;
    rsdp.length      = sizeof(AcpiRsdp);
    rsdp.rsdtAddress = 0x2000U;
    rsdp.xsdtAddress = 0x2100ULL;
    rsdp.checksum    = acpiChecksum(&rsdp, kAcpiRsdpV1Len);
    rsdp.extChecksum = acpiChecksum(&rsdp, sizeof(AcpiRsdp));

    MockAcpiBus::add(0x1000ULL, &rsdp);
    MockAcpiBus::add(0x2000ULL, rsdt.data());
    MockAcpiBus::add(0x2100ULL, xsdt.data());
    MockAcpiBus::add(dmarPhys, dmar.data());

    DmarInfo info {};
    ASSERT_TRUE(AcpiDmarParser<MockAcpiBus>::parse(0x1000ULL, info));
    EXPECT_EQ(info.hostAddressWidth, 38U);
    ASSERT_EQ(info.unitCount, 1U);
    EXPECT_EQ(info.units[0].registerBase, 0xFED90000ULL);
    EXPECT_TRUE(info.units[0].includePciAll);
    EXPECT_EQ(info.units[0].segment, 0U);

    // RSDT fallback with RSDP v1.
    AcpiRsdp rsdpV1 {};
    std::memcpy(rsdpV1.signature, "RSD PTR ", 8U);
    rsdpV1.revision    = 0U;
    rsdpV1.rsdtAddress = 0x2000U;
    rsdpV1.checksum    = acpiChecksum(&rsdpV1, kAcpiRsdpV1Len);
    MockAcpiBus::add(0x1100ULL, &rsdpV1);
    ASSERT_TRUE(AcpiDmarParser<MockAcpiBus>::parse(0x1100ULL, info));
    EXPECT_EQ(info.unitCount, 1U);

    // Invalid RSDP address, checksum, and signature fail closed.
    EXPECT_FALSE(AcpiDmarParser<MockAcpiBus>::parse(0ULL, info));
    EXPECT_FALSE(AcpiDmarParser<MockAcpiBus>::parse(0x9999ULL, info));

    auto badDmar = dmar;
    badDmar[sizeof(AcpiDmarHeader) + 8U] ^= 0x10U;
    MockAcpiBus::add(dmarPhys, badDmar.data());
    EXPECT_FALSE(AcpiDmarParser<MockAcpiBus>::parse(0x1000ULL, info));

    // Misaligned DRHD registerBase is skipped safely.
    auto unalignedDmar = makeDmarTable(0xFED90001ULL, 0U, 0U);
    MockAcpiBus::add(dmarPhys, unalignedDmar.data());
    ASSERT_TRUE(AcpiDmarParser<MockAcpiBus>::parse(0x1000ULL, info));
    EXPECT_EQ(info.unitCount, 0U);

    // Truncated DRHD length is rejected.
    std::vector<uint8_t> shortDrhd(sizeof(AcpiDmarHeader) + 8U, 0U);
    auto* shortHdr = reinterpret_cast<AcpiDmarHeader*>(shortDrhd.data());
    std::memcpy(shortHdr->sdt.signature, "DMAR", 4U);
    shortHdr->sdt.length                   = static_cast<uint32_t>(shortDrhd.size());
    shortDrhd[sizeof(AcpiDmarHeader) + 2U] = 8U;
    shortHdr->sdt.checksum                 = acpiChecksum(shortDrhd.data(), shortDrhd.size());
    MockAcpiBus::add(dmarPhys, shortDrhd.data());
    EXPECT_FALSE(AcpiDmarParser<MockAcpiBus>::parse(0x1000ULL, info));
}

TEST(IommuVtdTest, BuildsIsolated39And48BitDomainsAndEnforcesDeviceBounds)
{
    for (const uint8_t aw : { kVtdAw39Bit, kVtdAw48Bit }) {
        MockVtdPageBackend backend;
        VtdDomainTable<MockVtdPageBackend> table(backend);

        EXPECT_FALSE(table.initialize(0U));
        EXPECT_FALSE(table.initialize(3U));
        ASSERT_TRUE(table.initialize(aw));
        EXPECT_EQ(table.addressWidthCode(), aw);
        EXPECT_NE(table.rootTablePhys(), 0ULL);

        uint64_t nicSlpt = 0ULL;
        uint64_t blkSlpt = 0ULL;
        EXPECT_FALSE(table.createDomain(0U, nicSlpt));
        ASSERT_TRUE(table.createDomain(1U, nicSlpt));
        ASSERT_TRUE(table.createDomain(2U, blkSlpt));

        const uint64_t nicBase = 0x200000ULL;
        const uint64_t blkBase = 0x210000ULL;
        const uint64_t roBase  = 0x220000ULL;
        ASSERT_TRUE(table.mapDmaRange(nicSlpt, nicBase, nicBase, 2U, true));
        ASSERT_TRUE(table.mapDmaRange(blkSlpt, blkBase, blkBase, 2U, true));
        ASSERT_TRUE(table.mapDmaRange(nicSlpt, roBase, roBase, 1U, false));

        // Reject invalid arguments and out-of-range IOVAs.
        EXPECT_FALSE(table.mapDmaRange(0ULL, nicBase, nicBase, 1U, true));
        EXPECT_FALSE(table.mapDmaRange(nicSlpt, nicBase + 1ULL, nicBase, 1U, true));
        EXPECT_FALSE(table.mapDmaRange(nicSlpt, nicBase, nicBase, 0U, true));
        EXPECT_FALSE(table.mapDmaRange(nicSlpt, 1ULL << 48U, nicBase, 1U, true));

        uint64_t phys  = 0ULL;
        uint64_t flags = 0ULL;
        ASSERT_TRUE(table.translateDma(nicSlpt, nicBase, phys, flags));
        EXPECT_EQ(phys, nicBase);
        EXPECT_EQ(flags, kVtdSlRead | kVtdSlWrite);
        ASSERT_TRUE(table.translateDma(nicSlpt, nicBase + 0x1000ULL, phys, flags));
        EXPECT_EQ(phys, nicBase + 0x1000ULL);
        ASSERT_TRUE(table.translateDma(nicSlpt, roBase, phys, flags));
        EXPECT_EQ(flags, kVtdSlRead);

        // Cross-domain access and kernel addresses remain unmapped.
        EXPECT_FALSE(table.translateDma(nicSlpt, blkBase, phys, flags));
        EXPECT_FALSE(table.translateDma(blkSlpt, nicBase, phys, flags));
        EXPECT_FALSE(table.translateDma(nicSlpt, 0x100000ULL, phys, flags));

        // Attach e1000 (0:3.0) and AHCI (0:31.2) and verify lookup.
        EXPECT_FALSE(table.attachDevice(0U, 32U, 0U, 1U, nicSlpt));
        EXPECT_FALSE(table.attachDevice(0U, 3U, 8U, 1U, nicSlpt));
        EXPECT_FALSE(table.attachDevice(0U, 3U, 0U, 0U, nicSlpt));
        ASSERT_TRUE(table.attachDevice(0U, 3U, 0U, 1U, nicSlpt));
        ASSERT_TRUE(table.attachDevice(0U, 31U, 2U, 2U, blkSlpt));

        uint16_t dom  = 0U;
        uint64_t root = 0ULL;
        ASSERT_TRUE(table.isDeviceAttached(0U, 3U, 0U, dom, root));
        EXPECT_EQ(dom, 1U);
        EXPECT_EQ(root, nicSlpt);
        ASSERT_TRUE(table.isDeviceAttached(0U, 31U, 2U, dom, root));
        EXPECT_EQ(dom, 2U);
        EXPECT_EQ(root, blkSlpt);
        EXPECT_FALSE(table.isDeviceAttached(0U, 4U, 0U, dom, root));
        EXPECT_FALSE(table.isDeviceAttached(1U, 0U, 0U, dom, root));
    }

    // Allocation exhaustion fails closed.
    MockVtdPageBackend tiny;
    tiny.allocLimit = 2U;
    VtdDomainTable<MockVtdPageBackend> table(tiny);
    ASSERT_TRUE(table.initialize(kVtdAw39Bit));
    uint64_t slpt = 0ULL;
    EXPECT_FALSE(table.createDomain(1U, slpt));
}

TEST(IommuVtdTest, ProbesRegistersCommandsTranslationAndHandlesFaults)
{
    MockVtdRegIo::reset();
    IommuVtd<MockVtdRegIo> iommu;

    EXPECT_FALSE(iommu.probe(0U));
    EXPECT_FALSE(iommu.setRootTable(0x1000ULL));
    EXPECT_FALSE(iommu.invalidateGlobal());
    EXPECT_FALSE(iommu.enableTranslation());
    EXPECT_FALSE(iommu.hasPendingFault());

    // Reject unsupported SAGAW and invalid IOTLB offset.
    MockVtdRegIo::cap = 0ULL;
    EXPECT_FALSE(iommu.probe(0x1000U));
    MockVtdRegIo::cap  = kVtdCapSagaw39;
    MockVtdRegIo::ecap = 0ULL;
    EXPECT_FALSE(iommu.probe(0x1000U));

    // Probe 39-bit fallback.
    MockVtdRegIo::ecap = 0x10ULL << 8U;
    ASSERT_TRUE(iommu.probe(0x1000U));
    EXPECT_EQ(iommu.addressWidthCode(), kVtdAw39Bit);
    EXPECT_EQ(iommu.iotlbOffset(), 0x100U);

    // Probe 48-bit preference.
    MockVtdRegIo::cap = kVtdCapSagaw39 | kVtdCapSagaw48;
    ASSERT_TRUE(iommu.probe(0x1000U));
    EXPECT_EQ(iommu.addressWidthCode(), kVtdAw48Bit);

    // Reject unaligned or zero root table pointer.
    EXPECT_FALSE(iommu.setRootTable(0ULL));
    EXPECT_FALSE(iommu.setRootTable(0x1001ULL));

    // Full enable sequence succeeds and preserves GSTS mask bits.
    MockVtdRegIo::gsts = 0x00000001U;
    ASSERT_TRUE(iommu.setRootTable(0x5000ULL));
    EXPECT_EQ(MockVtdRegIo::rtaddr, 0x5000ULL);
    EXPECT_EQ(MockVtdRegIo::lastGcmd, kVtdGcmdSrtp | 0x00000001U);
    ASSERT_TRUE(iommu.invalidateGlobal());
    EXPECT_EQ(MockVtdRegIo::ccmd, kVtdCcmdCirgGlobal);
    EXPECT_EQ(MockVtdRegIo::iotlb, kVtdIotlbIirgGlobal | kVtdIotlbDr | kVtdIotlbDw);
    ASSERT_TRUE(iommu.enableTranslation());
    EXPECT_NE(MockVtdRegIo::gsts & kVtdGcmdTe, 0U);
    EXPECT_FALSE(iommu.hasPendingFault());

    MockVtdRegIo::fsts = 0x02U;
    EXPECT_TRUE(iommu.hasPendingFault());

    // Timeout failures fail closed.
    MockVtdRegIo::reset();
    MockVtdRegIo::ackSrtp = false;
    ASSERT_TRUE(iommu.probe(0x1000U));
    EXPECT_FALSE(iommu.setRootTable(0x5000ULL));

    MockVtdRegIo::reset();
    MockVtdRegIo::clearIcc = false;
    ASSERT_TRUE(iommu.probe(0x1000U));
    EXPECT_FALSE(iommu.invalidateGlobal());

    MockVtdRegIo::reset();
    MockVtdRegIo::clearIvt = false;
    ASSERT_TRUE(iommu.probe(0x1000U));
    EXPECT_FALSE(iommu.invalidateGlobal());

    MockVtdRegIo::reset();
    MockVtdRegIo::ackTe = false;
    ASSERT_TRUE(iommu.probe(0x1000U));
    EXPECT_FALSE(iommu.enableTranslation());
}

TEST(IommuVtdTest, EnforcesMultiPageIroDomainWidthCoherencyRollbackAndIr)
{
    // 16 KiB window accepts ECAP.IRO at 0x1800 and rejects >= 0x4000.
    MockVtdRegIo::reset();
    MockVtdRegIo::cap  = kVtdCapSagaw39 | kVtdCapSagaw48 | 1ULL; // ND=1 -> 64 domains
    MockVtdRegIo::ecap = (0x180ULL << 8U) | kVtdEcapIr; // IRO=0x1800, non-coherent, IR supported
    IommuVtd<MockVtdRegIo> u0;
    ASSERT_TRUE(u0.probe(0x1000U));
    EXPECT_EQ(u0.iotlbOffset(), 0x1800U);
    EXPECT_EQ(u0.maxDomains(), 64U);
    EXPECT_FALSE(u0.isCoherent());
    EXPECT_TRUE(u0.supportsInterruptRemapping());
    ASSERT_TRUE(u0.enableInterruptRemapping(0x9000ULL, 7U));
    EXPECT_EQ(MockVtdRegIo::irta, 0x9007ULL);
    EXPECT_NE(MockVtdRegIo::gsts & kVtdGcmdIre, 0U);

    MockVtdRegIo::ecap = 0x400ULL << 8U; // 0x4000 exceeds 16 KiB window
    EXPECT_FALSE(u0.probe(0x1000U));

    // Intersect two units: 39-bit only + 16 domains + non-coherent.
    MockVtdRegIo::reset();
    MockVtdRegIo::cap  = kVtdCapSagaw39 | 0ULL;
    MockVtdRegIo::ecap = (0x10ULL << 8U) | kVtdEcapCoherent;
    IommuVtd<MockVtdRegIo> u1;
    ASSERT_TRUE(u1.probe(0x1000U));
    MockVtdRegIo::cap  = kVtdCapSagaw39 | kVtdCapSagaw48 | 2ULL;
    MockVtdRegIo::ecap = 0x10ULL << 8U;
    IommuVtd<MockVtdRegIo> u2;
    ASSERT_TRUE(u2.probe(0x1000U));
    const IommuVtd<MockVtdRegIo> units[2] { u1, u2 };
    VtdCommonCaps common {};
    ASSERT_TRUE(IommuVtd<MockVtdRegIo>::intersectCapabilities(units, 2U, common));
    EXPECT_EQ(common.awCode, kVtdAw39Bit);
    EXPECT_EQ(common.maxDomains, 16U);
    EXPECT_FALSE(common.allCoherent);
    EXPECT_FALSE(common.allSupportIr);

    // Domain limit enforcement, unmap, detach, and non-coherent cache-flush counting.
    MockVtdPageBackend backend;
    VtdDomainTable<MockVtdPageBackend> table(backend);
    ASSERT_TRUE(table.initialize(kVtdAw39Bit, 16U, false));
    uint64_t slpt = 0ULL;
    EXPECT_FALSE(table.createDomain(16U, slpt));
    ASSERT_TRUE(table.createDomain(1U, slpt));
    ASSERT_TRUE(table.mapDmaRange(slpt, 0x200000ULL, 0x200000ULL, 2U, true));
    EXPECT_GT(table.cacheFlushCount(), 0ULL);
    ASSERT_TRUE(table.attachDevice(0U, 4U, 0U, 1U, slpt));
    EXPECT_TRUE(table.detachDevice(0U, 4U, 0U));
    uint16_t dom  = 0U;
    uint64_t root = 0ULL;
    EXPECT_FALSE(table.isDeviceAttached(0U, 4U, 0U, dom, root));
    ASSERT_TRUE(table.unmapDmaRange(slpt, 0x200000ULL, 2U));
    uint64_t phys  = 0ULL;
    uint64_t flags = 0ULL;
    EXPECT_FALSE(table.translateDma(slpt, 0x200000ULL, phys, flags));

    // Partial failure in mapDmaRange rolls back earlier pages.
    MockVtdPageBackend tight;
    tight.allocLimit = 5U; // root + slpt + pdpt + pd + pt = 4 frames; 2nd pd/pt fails
    VtdDomainTable<MockVtdPageBackend> rollbackTable(tight);
    ASSERT_TRUE(rollbackTable.initialize(kVtdAw39Bit));
    uint64_t rSlpt = 0ULL;
    ASSERT_TRUE(rollbackTable.createDomain(1U, rSlpt));
    EXPECT_FALSE(rollbackTable.mapDmaRange(rSlpt, 0x200000ULL, 0x200000ULL, 513U, true));
    EXPECT_FALSE(rollbackTable.translateDma(rSlpt, 0x200000ULL, phys, flags));
}
