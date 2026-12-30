#include "victorios/hal/AhciBlock.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <vector>

namespace {

using namespace victorios::hal;

struct MockAhciMmio {
    static constexpr uint32_t kMaxRegs = 0x400U;
    static inline uint32_t regs[kMaxRegs] {};
    static inline uint8_t* dmaBase { nullptr };
    static inline uint64_t dmaPhysBase { 0ULL };
    static inline std::vector<uint8_t> disk {};
    static inline uint16_t identifyWords[256] {};
    static inline bool forceTaskFileError { false };
    static inline uint32_t lastCommand { 0U };
    static inline uint32_t commandCount { 0U };

    static void reset(uint64_t sectors = 128ULL)
    {
        std::memset(regs, 0, sizeof(regs));
        std::memset(identifyWords, 0, sizeof(identifyWords));
        disk.assign(static_cast<size_t>(sectors) * kAhciSectorSize, 0U);
        forceTaskFileError = false;
        lastCommand        = 0U;
        commandCount       = 0U;

        // Default active SATA disk on port 1.
        regs[kAhciRegPi / 4U]         = (1U << 1U);
        const uint32_t p1             = (kAhciPortBase + 1U * kAhciPortStride) / 4U;
        regs[p1 + kAhciPortSsts / 4U] = 0x00000113U;
        regs[p1 + kAhciPortSig / 4U]  = kAhciSigSata;

        identifyWords[100] = static_cast<uint16_t>(sectors & 0xFFFFU);
        identifyWords[101] = static_cast<uint16_t>((sectors >> 16U) & 0xFFFFU);
        identifyWords[102] = static_cast<uint16_t>((sectors >> 32U) & 0xFFFFU);
        identifyWords[103] = static_cast<uint16_t>((sectors >> 48U) & 0xFFFFU);
    }

    static uint32_t read32(uintptr_t base, uint32_t off) noexcept
    {
        (void)base;
        return (off / 4U < kMaxRegs) ? regs[off / 4U] : 0U;
    }

    static void write32(uintptr_t base, uint32_t off, uint32_t value) noexcept
    {
        (void)base;
        if (off / 4U >= kMaxRegs)
            return;

        // Clear CR/FR immediately when ST/FRE are cleared.
        const uint32_t p1Off = kAhciPortBase + 1U * kAhciPortStride;
        if (off == p1Off + kAhciPortCmd) {
            uint32_t next = value & ~(kAhciPortCmdCr | kAhciPortCmdFr);
            if ((value & kAhciPortCmdSt) != 0U)
                next |= kAhciPortCmdCr;
            if ((value & kAhciPortCmdFre) != 0U)
                next |= kAhciPortCmdFr;
            regs[off / 4U] = next;
            return;
        }
        if (off == p1Off + kAhciPortIs || off == p1Off + kAhciPortSerr || off == kAhciRegIs) {
            regs[off / 4U] &= ~value;
            return;
        }
        if (off == p1Off + kAhciPortCi && (value & 1U) != 0U) {
            executeCommand();
            regs[off / 4U] = 0U;
            return;
        }
        regs[off / 4U] = value;
    }

    static void executeCommand() noexcept
    {
        if (dmaBase == nullptr)
            return;
        ++commandCount;
        const auto* hdr       = reinterpret_cast<const AhciCmdHeader*>(dmaBase);
        const uint64_t ctPhys = static_cast<uint64_t>(hdr->ctba) | (static_cast<uint64_t>(hdr->ctbau) << 32U);
        const auto* tbl = reinterpret_cast<const AhciCmdTable*>(dmaBase + static_cast<size_t>(ctPhys - dmaPhysBase));

        const uint8_t cmd = tbl->cfis[2];
        lastCommand       = cmd;
        const uint32_t p1 = (kAhciPortBase + 1U * kAhciPortStride) / 4U;
        if (forceTaskFileError) {
            regs[p1 + kAhciPortIs / 4U] |= kAhciPortIsTfes;
            regs[p1 + kAhciPortTfd / 4U] |= kAhciTfdErr;
            return;
        }

        if (cmd == kAtaCmdIdentify) {
            uint8_t* dst = dmaBase
                + static_cast<size_t>(
                    (static_cast<uint64_t>(tbl->prdt[0].dba) | (static_cast<uint64_t>(tbl->prdt[0].dbau) << 32U))
                    - dmaPhysBase);
            std::memcpy(dst, identifyWords, kAhciSectorSize);
            return;
        }
        if (cmd == kAtaCmdFlushCacheExt)
            return;

        const uint64_t lba = static_cast<uint64_t>(tbl->cfis[4]) | (static_cast<uint64_t>(tbl->cfis[5]) << 8U)
            | (static_cast<uint64_t>(tbl->cfis[6]) << 16U) | (static_cast<uint64_t>(tbl->cfis[8]) << 24U)
            | (static_cast<uint64_t>(tbl->cfis[9]) << 32U) | (static_cast<uint64_t>(tbl->cfis[10]) << 40U);
        const uint32_t sectors = static_cast<uint32_t>(tbl->cfis[12]) | (static_cast<uint32_t>(tbl->cfis[13]) << 8U);
        uint8_t* buf           = dmaBase
            + static_cast<size_t>(
                (static_cast<uint64_t>(tbl->prdt[0].dba) | (static_cast<uint64_t>(tbl->prdt[0].dbau) << 32U))
                - dmaPhysBase);
        const size_t diskOff = static_cast<size_t>(lba) * kAhciSectorSize;
        const size_t bytes   = static_cast<size_t>(sectors) * kAhciSectorSize;

        if (cmd == kAtaCmdReadDmaExt) {
            std::memcpy(buf, disk.data() + diskOff, bytes);
        } else if (cmd == kAtaCmdWriteDmaExt) {
            std::memcpy(disk.data() + diskOff, buf, bytes);
        }
    }
};

static_assert(MmioDevice<MockAhciMmio>);

} // namespace

TEST(AhciBlockTest, InitializesReadsWritesMultiChunkAndFlushesSectors)
{
    alignas(4096) uint8_t dma[kAhciDmaPages * 4096U] {};
    MockAhciMmio::reset(64ULL);
    MockAhciMmio::dmaBase     = dma;
    MockAhciMmio::dmaPhysBase = 0x20000000ULL;

    AhciBlock<MockAhciMmio> blk;
    ASSERT_TRUE(blk.initialize(0x100000ULL, dma, 0x20000000ULL, 1U));
    EXPECT_TRUE(blk.isInitialized());
    EXPECT_EQ(blk.portIndex(), 1U);
    EXPECT_EQ(blk.sectorCount(), 64ULL);

    // Multi-chunk transfer (> 8 sectors -> 10 sectors = 5120 bytes) verifies chunk loop.
    std::vector<uint8_t> tx(10U * kAhciSectorSize, 0U);
    for (size_t i = 0U; i < tx.size(); ++i)
        tx[i] = static_cast<uint8_t>((i * 13U + 7U) & 0xFFU);

    ASSERT_TRUE(blk.writeSectors(12ULL, 10U, victorios::types::Span<const uint8_t>(tx.data(), tx.size())));
    EXPECT_EQ(MockAhciMmio::lastCommand, kAtaCmdWriteDmaExt);

    std::vector<uint8_t> rx(10U * kAhciSectorSize, 0U);
    ASSERT_TRUE(blk.readSectors(12ULL, 10U, victorios::types::Span<uint8_t>(rx.data(), rx.size())));
    EXPECT_EQ(MockAhciMmio::lastCommand, kAtaCmdReadDmaExt);
    EXPECT_EQ(rx, tx);

    EXPECT_TRUE(blk.readSectors(0ULL, 0U, victorios::types::Span<uint8_t>()));
    EXPECT_TRUE(blk.writeSectors(0ULL, 0U, victorios::types::Span<const uint8_t>()));
    ASSERT_TRUE(blk.flush());
    EXPECT_EQ(MockAhciMmio::lastCommand, kAtaCmdFlushCacheExt);
}

TEST(AhciBlockTest, Supports28BitFallbackAndRejectsInvalidPortsOrErrors)
{
    alignas(4096) uint8_t dma[kAhciDmaPages * 4096U] {};
    MockAhciMmio::reset(32ULL);
    MockAhciMmio::dmaBase     = dma;
    MockAhciMmio::dmaPhysBase = 0x30000000ULL;

    // Force 28-bit fallback by zeroing LBA48 words 100..103 and setting words 60..61.
    MockAhciMmio::identifyWords[100] = 0U;
    MockAhciMmio::identifyWords[101] = 0U;
    MockAhciMmio::identifyWords[60]  = 32U;
    MockAhciMmio::identifyWords[61]  = 0U;

    AhciBlock<MockAhciMmio> blk;
    EXPECT_FALSE(blk.initialize(0U, dma, 0x30000000ULL, 1U));
    EXPECT_FALSE(blk.initialize(0x100000ULL, dma, 0x30000000ULL, 0U)); // PI bit 0 not set
    EXPECT_FALSE(blk.initialize(0x100000ULL, dma, 0x30000000ULL, 30U));
    EXPECT_FALSE(blk.initialize(0x100000ULL, dma, 0x30000000ULL, 31U));
    EXPECT_FALSE(blk.readSectors(0ULL, 1U, victorios::types::Span<uint8_t>(dma, kAhciSectorSize)));
    EXPECT_FALSE(blk.writeSectors(0ULL, 1U, victorios::types::Span<const uint8_t>(dma, kAhciSectorSize)));
    EXPECT_FALSE(blk.flush());

    ASSERT_TRUE(blk.initialize(0x100000ULL, dma, 0x30000000ULL, 1U));
    EXPECT_EQ(blk.sectorCount(), 32ULL);

    uint8_t oneSec[kAhciSectorSize] {};
    EXPECT_FALSE(blk.readSectors(30ULL, 4U, victorios::types::Span<uint8_t>(oneSec, sizeof(oneSec))));
    EXPECT_FALSE(blk.readSectors(0ULL, 1U, victorios::types::Span<uint8_t>(oneSec, 128U)));
    EXPECT_FALSE(blk.writeSectors(32ULL, 1U, victorios::types::Span<const uint8_t>(oneSec, sizeof(oneSec))));

    MockAhciMmio::forceTaskFileError = true;
    EXPECT_FALSE(blk.writeSectors(0ULL, 1U, victorios::types::Span<const uint8_t>(oneSec, sizeof(oneSec))));
    EXPECT_FALSE(blk.readSectors(0ULL, 1U, victorios::types::Span<uint8_t>(oneSec, sizeof(oneSec))));
    EXPECT_FALSE(blk.flush());

    // Wrong signature fails initialization.
    MockAhciMmio::reset(32ULL);
    const uint32_t p1                          = (kAhciPortBase + 1U * kAhciPortStride) / 4U;
    MockAhciMmio::regs[p1 + kAhciPortSig / 4U] = 0xEB140101U;
    EXPECT_FALSE(blk.initialize(0x100000ULL, dma, 0x30000000ULL, 1U));
}

TEST(AhciBlockTest, ReinitializesDirtyPortAfterActivePrimaryFailover)
{
    alignas(4096) uint8_t dma[kAhciDmaPages * 4096U] {};
    MockAhciMmio::reset(64ULL);
    MockAhciMmio::dmaBase     = dma;
    MockAhciMmio::dmaPhysBase = 0x40000000ULL;

    AhciBlock<MockAhciMmio> primary;
    ASSERT_TRUE(primary.initialize(0x100000ULL, dma, 0x40000000ULL, 1U));

    std::vector<uint8_t> sec5(kAhciSectorSize, 0U);
    for (size_t i = 0U; i < sec5.size(); ++i)
        sec5[i] = static_cast<uint8_t>((i * 29U + 3U) & 0xFFU);
    ASSERT_TRUE(primary.writeSectors(5ULL, 1U, victorios::types::Span<const uint8_t>(sec5.data(), sec5.size())));

    // Simulate an abrupt Primary crash leaving port running, errors latched, and DMA dirty.
    const uint32_t p1                           = (kAhciPortBase + 1U * kAhciPortStride) / 4U;
    MockAhciMmio::regs[p1 + kAhciPortCmd / 4U]  = kAhciPortCmdSt | kAhciPortCmdFre | kAhciPortCmdCr | kAhciPortCmdFr;
    MockAhciMmio::regs[p1 + kAhciPortIs / 4U]   = kAhciPortIsTfes | 0x01U;
    MockAhciMmio::regs[p1 + kAhciPortSerr / 4U] = 0xFFFFFFFFU;
    MockAhciMmio::regs[kAhciRegIs / 4U]         = (1U << 1U);
    std::memset(dma, 0xAA, sizeof(dma));

    AhciBlock<MockAhciMmio> promoted;
    ASSERT_TRUE(promoted.initialize(0x100000ULL, dma, 0x40000000ULL, 1U));
    EXPECT_EQ(MockAhciMmio::regs[p1 + kAhciPortIs / 4U], 0U);
    EXPECT_EQ(MockAhciMmio::regs[p1 + kAhciPortSerr / 4U], 0U);
    EXPECT_EQ(MockAhciMmio::regs[kAhciRegIs / 4U], 0U);

    std::vector<uint8_t> readBack(kAhciSectorSize, 0U);
    ASSERT_TRUE(promoted.readSectors(5ULL, 1U, victorios::types::Span<uint8_t>(readBack.data(), readBack.size())));
    EXPECT_EQ(readBack, sec5);

    std::vector<uint8_t> sec6(kAhciSectorSize, 0x5AU);
    ASSERT_TRUE(promoted.writeSectors(6ULL, 1U, victorios::types::Span<const uint8_t>(sec6.data(), sec6.size())));
    std::fill(readBack.begin(), readBack.end(), 0U);
    ASSERT_TRUE(promoted.readSectors(6ULL, 1U, victorios::types::Span<uint8_t>(readBack.data(), readBack.size())));
    EXPECT_EQ(readBack, sec6);
    EXPECT_TRUE(promoted.flush());
}
