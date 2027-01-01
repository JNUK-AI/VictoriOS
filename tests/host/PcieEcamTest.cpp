#include "victorios/hal/PcieEcam.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <unordered_map>

namespace {

using namespace victorios::hal;

struct MockMcfgPhys {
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
        return (it != regions.end()) ? it->second : nullptr;
    }
};

struct MockEcamDevice {
    static inline std::unordered_map<uint32_t, uint32_t> mem {};

    static void reset()
    {
        mem.clear();
    }

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        const auto it = mem.find(offset);
        return (it != mem.end()) ? it->second : 0U;
    }

    static void write32(uintptr_t, uint32_t offset, uint32_t value) noexcept
    {
        mem[offset] = value;
    }
};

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

} // namespace

TEST(PcieEcamTest, ParsesXsdtAndRsdtMcfgAndRejectsMalformedTables)
{
    MockMcfgPhys::reset();

    uint8_t mcfgBuf[sizeof(AcpiMcfgHeader) + sizeof(AcpiMcfgEntry)] {};
    auto* hdr = reinterpret_cast<AcpiMcfgHeader*>(mcfgBuf);
    std::memcpy(hdr->sdt.signature, "MCFG", 4U);
    hdr->sdt.length     = sizeof(mcfgBuf);
    auto* entry         = reinterpret_cast<AcpiMcfgEntry*>(mcfgBuf + sizeof(AcpiMcfgHeader));
    entry->baseAddress  = 0xE0000000ULL;
    entry->segmentGroup = 0U;
    entry->startBus     = 0U;
    entry->endBus       = 63U;
    finalizeSdtChecksum(mcfgBuf, sizeof(mcfgBuf));

    uint8_t xsdtBuf[sizeof(AcpiSdtHeader) + 8U] {};
    auto* xsdt = reinterpret_cast<AcpiSdtHeader*>(xsdtBuf);
    std::memcpy(xsdt->signature, "XSDT", 4U);
    xsdt->length         = sizeof(xsdtBuf);
    const uint64_t mAddr = 0x200000ULL;
    std::memcpy(xsdtBuf + sizeof(AcpiSdtHeader), &mAddr, sizeof(mAddr));
    finalizeSdtChecksum(xsdtBuf, sizeof(xsdtBuf));

    AcpiRsdp rsdp {};
    std::memcpy(rsdp.signature, "RSD PTR ", 8U);
    rsdp.revision    = 2U;
    rsdp.length      = sizeof(AcpiRsdp);
    rsdp.xsdtAddress = 0x300000ULL;
    finalizeRsdpChecksums(rsdp);

    MockMcfgPhys::mapRegion(0x200000ULL, mcfgBuf);
    MockMcfgPhys::mapRegion(0x300000ULL, xsdtBuf);
    MockMcfgPhys::mapRegion(0x400000ULL, &rsdp);

    McfgInfo info {};
    ASSERT_TRUE(AcpiMcfgParser<MockMcfgPhys>::parse(0x400000ULL, info));
    ASSERT_EQ(info.segmentCount, 1U);
    EXPECT_EQ(info.segments[0].baseAddress, 0xE0000000ULL);
    EXPECT_EQ(info.segments[0].segmentGroup, 0U);
    EXPECT_EQ(info.segments[0].startBus, 0U);
    EXPECT_EQ(info.segments[0].endBus, 63U);

    // Reject zero RSDP and corrupted checksum.
    EXPECT_FALSE(AcpiMcfgParser<MockMcfgPhys>::parse(0ULL, info));
    mcfgBuf[sizeof(mcfgBuf) - 1U] ^= 0xFFU;
    EXPECT_FALSE(AcpiMcfgParser<MockMcfgPhys>::parse(0x400000ULL, info));

    // Reject misaligned baseAddress and startBus > endBus.
    mcfgBuf[sizeof(mcfgBuf) - 1U] ^= 0xFFU;
    entry->baseAddress = 0xE0000100ULL;
    hdr->sdt.checksum  = 0U;
    finalizeSdtChecksum(mcfgBuf, sizeof(mcfgBuf));
    EXPECT_FALSE(AcpiMcfgParser<MockMcfgPhys>::parse(0x400000ULL, info));

    entry->baseAddress = 0xE0000000ULL;
    entry->startBus    = 10U;
    entry->endBus      = 5U;
    hdr->sdt.checksum  = 0U;
    finalizeSdtChecksum(mcfgBuf, sizeof(mcfgBuf));
    EXPECT_FALSE(AcpiMcfgParser<MockMcfgPhys>::parse(0x400000ULL, info));
}

TEST(PcieEcamTest, ComputesOffsetsAndWalksCapabilitiesWithoutCycles)
{
    MockEcamDevice::reset();
    const McfgSegment seg { 0xE0000000ULL, 0U, 0U, 7U };
    const PciBdf bdf { 0U, 5U, 0U, 0U };

    uint64_t off = 0ULL;
    ASSERT_TRUE(PcieEcamSpace<MockEcamDevice>::computeOffset(seg, bdf, 0x34U, off));
    EXPECT_EQ(off, (5ULL << 20U) | 0x34ULL);
    EXPECT_FALSE(PcieEcamSpace<MockEcamDevice>::computeOffset(seg, PciBdf { 1U, 5U, 0U, 0U }, 0x00U, off));
    EXPECT_FALSE(PcieEcamSpace<MockEcamDevice>::computeOffset(seg, PciBdf { 0U, 8U, 0U, 0U }, 0x00U, off));
    EXPECT_FALSE(PcieEcamSpace<MockEcamDevice>::computeOffset(seg, PciBdf { 0U, 5U, 32U, 0U }, 0x00U, off));
    EXPECT_FALSE(PcieEcamSpace<MockEcamDevice>::computeOffset(seg, bdf, 0x02U, off));
    EXPECT_FALSE(PcieEcamSpace<MockEcamDevice>::computeOffset(seg, bdf, 0x1000U, off));

    const uint32_t base = static_cast<uint32_t>(5ULL << 20U);
    ASSERT_TRUE(PcieEcamSpace<MockEcamDevice>::writeConfig32(
        seg, 0x1000ULL, bdf, kPcieRegCommandStatus, static_cast<uint32_t>(kPcieStatusCapList) << 16U));
    ASSERT_TRUE(PcieEcamSpace<MockEcamDevice>::writeConfig32(seg, 0x1000ULL, bdf, kPcieRegCapPtr, 0x50U));
    MockEcamDevice::mem[base + 0x50U] = 0x00007001U;
    MockEcamDevice::mem[base + 0x70U] = 0x0000A005U;
    MockEcamDevice::mem[base + 0xA0U] = 0x00000011U;

    uint8_t capOff = 0U;
    ASSERT_TRUE(PcieEcamSpace<MockEcamDevice>::findCapability(seg, 0x1000ULL, bdf, kPcieCapIdMsi, capOff));
    EXPECT_EQ(capOff, 0x70U);
    ASSERT_TRUE(PcieEcamSpace<MockEcamDevice>::findCapability(seg, 0x1000ULL, bdf, kPcieCapIdMsix, capOff));
    EXPECT_EQ(capOff, 0xA0U);
    EXPECT_FALSE(PcieEcamSpace<MockEcamDevice>::findCapability(seg, 0x1000ULL, bdf, kPcieCapIdExpress, capOff));

    // Introduce a cycle 0xA0 -> 0x50 and verify termination.
    MockEcamDevice::mem[base + 0xA0U] = 0x00005011U;
    EXPECT_FALSE(PcieEcamSpace<MockEcamDevice>::findCapability(seg, 0x1000ULL, bdf, kPcieCapIdExpress, capOff));
}

TEST(PcieEcamTest, EncodesLapicMsiDecodesMsixAndProgramsMaskedFirst)
{
    MockEcamDevice::reset();
    MsiMessage msg {};
    EXPECT_FALSE(PcieMsiEncoder::encodeLapicMsi(0U, 31U, false, false, msg));
    EXPECT_FALSE(PcieMsiEncoder::encodeLapicMsi(0U, 255U, false, false, msg));
    ASSERT_TRUE(PcieMsiEncoder::encodeLapicMsi(4U, 52U, true, true, msg));
    EXPECT_EQ(msg.address, 0xFEE04000ULL);
    EXPECT_EQ(msg.data, 52U | (1U << 15U) | (1U << 14U));

    MsixCapInfo cap {};
    EXPECT_FALSE(PcieMsiEncoder::decodeMsixCap(0U, 6U, 0U, cap));
    EXPECT_FALSE(PcieMsiEncoder::decodeMsixCap(0U, 3U, 7U, cap));
    ASSERT_TRUE(PcieMsiEncoder::decodeMsixCap(0x0004U, 0x00002003U, 0x00003003U, cap));
    EXPECT_EQ(cap.tableSize, 5U);
    EXPECT_EQ(cap.tableBir, 3U);
    EXPECT_EQ(cap.tableOffset, 0x2000U);
    EXPECT_EQ(cap.pbaOffset, 0x3000U);

    EXPECT_FALSE(PcieMsiEncoder::programMsixEntryMasked<MockEcamDevice>(0U, 0U, 5U, msg));
    EXPECT_FALSE(PcieMsiEncoder::programMsixEntryMasked<MockEcamDevice>(0x4000ULL, 5U, 5U, msg));
    MsiMessage badAddr { 0x12340000ULL, 52U };
    EXPECT_FALSE(PcieMsiEncoder::programMsixEntryMasked<MockEcamDevice>(0x4000ULL, 0U, 5U, badAddr));

    ASSERT_TRUE(PcieMsiEncoder::programMsixEntryMasked<MockEcamDevice>(0x4000ULL, 2U, 5U, msg));
    EXPECT_EQ(MockEcamDevice::mem[32U + 0U], 0xFEE04000U);
    EXPECT_EQ(MockEcamDevice::mem[32U + 4U], 0U);
    EXPECT_EQ(MockEcamDevice::mem[32U + 8U], msg.data);
    EXPECT_EQ(MockEcamDevice::mem[32U + 12U], kMsixVectorCtrlMask);
}

TEST(PcieEcamTest, WalksExtendedCapabilitiesAndSnapshotsClearsAer)
{
    MockEcamDevice::reset();
    const McfgSegment seg { 0xE0000000ULL, 0U, 0U, 7U };
    const PciBdf bdf { 0U, 3U, 2U, 0U };
    const uint32_t base = static_cast<uint32_t>((3ULL << 20U) | (2ULL << 15U));

    // Advertise PCIe Root Port capability (capId=0x10, portType=4).
    MockEcamDevice::mem[base + kPcieRegCommandStatus] = static_cast<uint32_t>(kPcieStatusCapList) << 16U;
    MockEcamDevice::mem[base + kPcieRegCapPtr]        = 0x40U;
    MockEcamDevice::mem[base + 0x40U]                 = (4U << 20U) | 0x0010U;
    // Chain: 0x100 (cap 0x0002) -> 0x140 (AER 0x0001) -> end.
    MockEcamDevice::mem[base + 0x100U] = (0x140U << 20U) | 0x0002U;
    MockEcamDevice::mem[base + 0x140U] = 0x0001U;
    MockEcamDevice::mem[base + 0x144U] = 0x00004000U; // Uncorrectable completion timeout
    MockEcamDevice::mem[base + 0x14CU] = 0x00004000U; // Severity
    MockEcamDevice::mem[base + 0x150U] = 0x00000001U; // Correctable receiver error
    MockEcamDevice::mem[base + 0x158U] = 0x0000000EU; // First error pointer = 14
    MockEcamDevice::mem[base + 0x170U] = 0x00000005U; // Root error status
    MockEcamDevice::mem[base + 0x174U] = 0x01000100U; // Error source ID

    uint16_t aerOff = 0U;
    ASSERT_TRUE(PcieEcamSpace<MockEcamDevice>::findExtendedCapability(seg, 0x1000ULL, bdf, kPcieExtCapIdAer, aerOff));
    EXPECT_EQ(aerOff, 0x140U);

    AerSnapshot snap {};
    ASSERT_TRUE(PcieAerInspector::readSnapshot<MockEcamDevice>(seg, 0x1000ULL, bdf, aerOff, snap));
    EXPECT_TRUE(snap.valid);
    EXPECT_EQ(snap.uncorrStatus, 0x00004000U);
    EXPECT_EQ(snap.corrStatus, 0x00000001U);
    EXPECT_EQ(snap.rootErrStatus, 0x00000005U);
    EXPECT_EQ(snap.errSrcId, 0x01000100U);
    EXPECT_EQ(snap.firstErrorPtr, 14U);

    ASSERT_TRUE(PcieAerInspector::clearErrors<MockEcamDevice>(seg, 0x1000ULL, bdf, snap));
    EXPECT_EQ(MockEcamDevice::mem[base + 0x144U], 0x00004000U);

    // Reject out-of-range offset and cyclic chain.
    EXPECT_FALSE(PcieAerInspector::readSnapshot<MockEcamDevice>(seg, 0x1000ULL, bdf, 0x00F0U, snap));
    EXPECT_FALSE(PcieAerInspector::clearErrors<MockEcamDevice>(seg, 0x1000ULL, bdf, snap));
    MockEcamDevice::mem[base + 0x140U] = (0x100U << 20U) | 0x0003U;
    EXPECT_FALSE(PcieEcamSpace<MockEcamDevice>::findExtendedCapability(seg, 0x1000ULL, bdf, kPcieExtCapIdAer, aerOff));
    MockEcamDevice::mem[base + 0x100U] = 0xFFFFFFFFU;
    EXPECT_FALSE(PcieEcamSpace<MockEcamDevice>::findExtendedCapability(seg, 0x1000ULL, bdf, kPcieExtCapIdAer, aerOff));
}

namespace {

struct MockLegacyPciIo {
    static inline uint32_t lastAddr { 0U };
    static inline std::unordered_map<uint32_t, uint32_t> regs {};

    static void reset()
    {
        lastAddr = 0U;
        regs.clear();
    }

    static void set(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off, uint32_t val)
    {
        regs[PciConfigSpace<MockLegacyPciIo>::encodeAddress(bus, dev, fn, off)] = val;
    }

    static uint32_t get(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off)
    {
        return regs[PciConfigSpace<MockLegacyPciIo>::encodeAddress(bus, dev, fn, off)];
    }

    static uint32_t readDword(uint16_t port) noexcept
    {
        if (port == kPciConfigAddressPort)
            return lastAddr;
        const auto it = regs.find(lastAddr);
        return (it != regs.end()) ? it->second : 0xFFFFFFFFU;
    }

    static void writeDword(uint16_t port, uint32_t val) noexcept
    {
        if (port == kPciConfigAddressPort)
            lastAddr = val;
        else if (port == kPciConfigDataPort)
            regs[lastAddr] = val;
    }
};

} // namespace

TEST(PcieEcamTest, DiscoversAndProgramsStandardPciMsiSafely)
{
    MockLegacyPciIo::reset();
    const PciBdf bdf { 0U, 0U, 0x14U, 0U };
    MockLegacyPciIo::set(0U, 0x14U, 0U, kPciRegVendorDevice, 0x8D318086U);
    MockLegacyPciIo::set(0U, 0x14U, 0U, kPcieRegCommandStatus, (static_cast<uint32_t>(kPcieStatusCapList) << 16U) | 6U);
    MockLegacyPciIo::set(0U, 0x14U, 0U, kPcieRegCapPtr, 0x80U);
    // 64-bit MSI with per-vector masking (bits 7 and 8 in Message Control).
    MockLegacyPciIo::set(0U, 0x14U, 0U, 0x80U, (0x0180U << 16U) | 0x00000005U);
    MockLegacyPciIo::set(0U, 0x14U, 0U, 0x90U, 0xFFFFFFFFU);

    MsiMessage msg {};
    ASSERT_TRUE(PcieMsiEncoder::encodeLapicMsi(0U, 64U, false, false, msg));
    uint8_t capOff = 0U;
    ASSERT_TRUE(PcieMsiEncoder::findPciCapability<MockLegacyPciIo>(bdf, kPcieCapIdMsi, capOff));
    EXPECT_EQ(capOff, 0x80U);
    ASSERT_TRUE(PcieMsiEncoder::programPciMsi<MockLegacyPciIo>(bdf, msg));
    EXPECT_EQ(MockLegacyPciIo::get(0U, 0x14U, 0U, 0x84U), 0xFEE00000U);
    EXPECT_EQ(MockLegacyPciIo::get(0U, 0x14U, 0U, 0x88U), 0U);
    EXPECT_EQ(MockLegacyPciIo::get(0U, 0x14U, 0U, 0x8CU), 64U);
    EXPECT_EQ(MockLegacyPciIo::get(0U, 0x14U, 0U, 0x90U), 0U);
    EXPECT_EQ(MockLegacyPciIo::get(0U, 0x14U, 0U, kPcieRegCommandStatus) & 0xFFFFU, (1U << 10U) | 6U);
    EXPECT_NE(MockLegacyPciIo::get(0U, 0x14U, 0U, 0x80U) & (1U << 16U), 0U);

    // Reject invalid address and absent device.
    const MsiMessage badAddr { 0x10000000ULL, 64U };
    EXPECT_FALSE(PcieMsiEncoder::programPciMsi<MockLegacyPciIo>(bdf, badAddr));
    EXPECT_FALSE(PcieMsiEncoder::findPciCapability<MockLegacyPciIo>(PciBdf { 0U, 0U, 31U, 0U }, kPcieCapIdMsi, capOff));

    // Reject malformed MSI capabilities that would wrap past 0xFF into 0x00..0x0C.
    MockLegacyPciIo::set(0U, 0x14U, 0U, kPcieRegCommandStatus, (static_cast<uint32_t>(kPcieStatusCapList) << 16U) | 6U);
    MockLegacyPciIo::set(0U, 0x14U, 0U, kPcieRegCapPtr, 0xF0U);
    MockLegacyPciIo::set(0U, 0x14U, 0U, 0xF0U, (0x0180U << 16U) | 0x00000005U);
    EXPECT_FALSE(PcieMsiEncoder::programPciMsi<MockLegacyPciIo>(bdf, msg));
    EXPECT_EQ(MockLegacyPciIo::get(0U, 0x14U, 0U, kPciRegVendorDevice), 0x8D318086U);

    MockLegacyPciIo::set(0U, 0x14U, 0U, kPcieRegCapPtr, 0xF4U);
    MockLegacyPciIo::set(0U, 0x14U, 0U, 0xF4U, (0x0080U << 16U) | 0x00000005U);
    EXPECT_FALSE(PcieMsiEncoder::programPciMsi<MockLegacyPciIo>(bdf, msg));
    EXPECT_EQ(MockLegacyPciIo::get(0U, 0x14U, 0U, kPciRegVendorDevice), 0x8D318086U);

    MockLegacyPciIo::set(0U, 0x14U, 0U, kPcieRegCapPtr, 0xF8U);
    MockLegacyPciIo::set(0U, 0x14U, 0U, 0xF8U, 0x00000005U);
    EXPECT_FALSE(PcieMsiEncoder::programPciMsi<MockLegacyPciIo>(bdf, msg));
    EXPECT_EQ(MockLegacyPciIo::get(0U, 0x14U, 0U, kPciRegVendorDevice), 0x8D318086U);

    // Accept the boundary-valid 64-bit masked MSI capability at 0xEC (0xEC + 20 == 0x100).
    MockLegacyPciIo::set(0U, 0x14U, 0U, kPcieRegCapPtr, 0xECU);
    MockLegacyPciIo::set(0U, 0x14U, 0U, 0xECU, (0x0180U << 16U) | 0x00000005U);
    MockLegacyPciIo::set(0U, 0x14U, 0U, 0xFCU, 0xFFFFFFFFU);
    ASSERT_TRUE(PcieMsiEncoder::programPciMsi<MockLegacyPciIo>(bdf, msg));
    EXPECT_EQ(MockLegacyPciIo::get(0U, 0x14U, 0U, 0xFCU), 0U);
    EXPECT_EQ(MockLegacyPciIo::get(0U, 0x14U, 0U, kPciRegVendorDevice), 0x8D318086U);
}
