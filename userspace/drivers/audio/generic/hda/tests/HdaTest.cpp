#include "audio/generic/hda/HdaDriver.hpp"
#include "audio/generic/hda/HdaPcm.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <unordered_map>

namespace {

using namespace audio::generic::hda;

struct MockPciIo {
    static inline uint32_t lastAddr { 0U };
    static inline std::unordered_map<uint32_t, uint32_t> regs {};

    static void reset()
    {
        lastAddr = 0U;
        regs.clear();
    }

    static void set(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off, uint32_t val)
    {
        regs[victorios::hal::PciConfigSpace<MockPciIo>::encodeAddress(bus, dev, fn, off)] = val;
    }

    static uint32_t readDword(uint16_t port) noexcept
    {
        if (port == victorios::hal::kPciConfigAddressPort)
            return lastAddr;
        const auto it = regs.find(lastAddr);
        return (it != regs.end()) ? it->second : 0xFFFFFFFFU;
    }

    static void writeDword(uint16_t port, uint32_t val) noexcept
    {
        if (port == victorios::hal::kPciConfigAddressPort)
            lastAddr = val;
        else if (port == victorios::hal::kPciConfigDataPort)
            regs[lastAddr] = val;
    }
};

struct MockHdaMmio {
    static inline std::unordered_map<uint32_t, uint32_t> regs {};
    static inline std::unordered_map<uint32_t, uint32_t> readCounts {};
    static inline std::unordered_map<uint32_t, uint32_t> writeCounts {};
    static inline uint8_t* dmaBase { nullptr };

    static void reset()
    {
        regs.clear();
        readCounts.clear();
        writeCounts.clear();
        regs[kRegGcap] = (1U << 12U) | (1U << 8U) | kGcap64Ok;
        regs[0x0CU]    = 0x00010000U; // STATESTS occupies bits [31:16] of aligned dword 0x0C.
    }

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        EXPECT_EQ(offset & 3U, 0U);
        ++readCounts[offset];
        const auto it = regs.find(offset);
        return (it != regs.end()) ? it->second : 0U;
    }

    static void write32(uintptr_t, uint32_t offset, uint32_t value) noexcept
    {
        EXPECT_EQ(offset & 3U, 0U);
        ++writeCounts[offset];
        if (offset == kRegCorbWp) {
            regs[kRegCorbWp] = value;
            if (dmaBase != nullptr) {
                auto* rirb            = reinterpret_cast<uint64_t*>(dmaBase + 0x0400U);
                const uint32_t rirbWp = regs[kRegRirbWp] & 0xFFFFU;
                const uint32_t nextWp = (rirbWp + 1U) & 0xFFU;
                rirb[nextWp]          = 0x0000000010EC0887ULL;
                regs[kRegRirbWp]      = (regs[kRegRirbWp] & 0xFFFF0000U) | nextWp;
            }
            return;
        }
        if (offset == kRegRirbWp && ((value & 0x8000U) != 0U)) {
            regs[kRegRirbWp] = value & 0xFFFF0000U; // Reset RIRBWP while preserving RINTCNT.
            return;
        }
        if (offset == kRegIntSts) {
            regs[kRegIntSts] &= ~value;
            return;
        }
        regs[offset] = value;
    }
};

} // namespace

TEST(HdaTest, ValidatesClassBar0VerbsFormatsAndDma)
{
    EXPECT_TRUE(isHdaPciClass(0x04030005U));
    EXPECT_TRUE(isHdaPciClass(0x04038000U));
    EXPECT_FALSE(isHdaPciClass(0x04010000U));
    EXPECT_EQ(decodeHdaBar0(0xFBF10004U, 0U), 0xFBF10000ULL);
    EXPECT_EQ(decodeHdaBar0(0xFBF11004U, 0U), 0ULL);

    uint32_t verb = 0U;
    ASSERT_TRUE(encodeCodecVerb(0U, 2U, 0x000F0000U, verb));
    EXPECT_EQ(verb, 0x002F0000U);
    EXPECT_FALSE(encodeCodecVerb(15U, 0U, 0U, verb));
    EXPECT_FALSE(encodeCodecVerb(0U, 128U, 0U, verb));

    uint16_t fmt = 0U;
    ASSERT_TRUE(encodePcmFormat(48000U, 2U, 16U, fmt));
    EXPECT_EQ(fmt, 0x0011U);
    ASSERT_TRUE(encodePcmFormat(44100U, 2U, 24U, fmt));
    EXPECT_EQ(fmt, 0x4031U);
    EXPECT_FALSE(encodePcmFormat(96000U, 2U, 16U, fmt));
    EXPECT_FALSE(encodePcmFormat(48000U, 0U, 16U, fmt));

    EXPECT_TRUE(validateHdaDmaLayout(0x200000ULL, kHdaDmaBytes, 0U));
    EXPECT_FALSE(validateHdaDmaLayout(0x200040ULL, kHdaDmaBytes, kGcap64Ok));
    EXPECT_FALSE(validateHdaDmaLayout(0x100000000ULL, kHdaDmaBytes, 0U));
    EXPECT_TRUE(validateHdaDmaLayout(0x100000000ULL, kHdaDmaBytes, kGcap64Ok));
}

TEST(HdaTest, DiscoversIntelAndAmdControllersAndRunsVerbAndStream)
{
    MockPciIo::reset();
    MockPciIo::set(0U, 0x03U, 0U, kPciRegVendorDevice, 0x6F088086U);
    MockPciIo::set(0U, 0x03U, 0U, victorios::hal::kPciRegHeaderType, 0x00810000U);
    MockPciIo::set(0U, 0x03U, 0U, victorios::hal::kPciRegBusNumbers, 0x00020200U);
    MockPciIo::set(0U, 0x03U, 2U, kPciRegVendorDevice, 0x6F0A8086U);
    MockPciIo::set(0U, 0x03U, 2U, victorios::hal::kPciRegHeaderType, 0x00010000U);
    MockPciIo::set(0U, 0x03U, 2U, victorios::hal::kPciRegBusNumbers, 0x00010100U);
    MockPciIo::set(0U, 0x1BU, 0U, kPciRegVendorDevice, 0x8D208086U);
    MockPciIo::set(0U, 0x1BU, 0U, kPciRegClassRev, 0x04030005U);
    MockPciIo::set(0U, 0x1BU, 0U, kPciRegBar0Low, 0xFBF10004U);
    MockPciIo::set(0U, 0x1BU, 0U, kPciRegBar0High, 0U);
    MockPciIo::set(0U, 0x1BU, 0U, kPciRegInterrupt, 0x0000012DU);
    MockPciIo::set(0U, 0x1BU, 0U, kPciRegCommandStatus, 0xF9000000U);

    MockPciIo::set(1U, 0U, 0U, kPciRegVendorDevice, 0x67DF1002U);
    MockPciIo::set(1U, 0U, 0U, victorios::hal::kPciRegHeaderType, 0x00800000U);
    MockPciIo::set(1U, 0U, 1U, kPciRegVendorDevice, 0xAAF01002U);
    MockPciIo::set(1U, 0U, 1U, kPciRegClassRev, 0x04030000U);
    MockPciIo::set(1U, 0U, 1U, kPciRegBar0Low, 0xFBE60004U);
    MockPciIo::set(1U, 0U, 1U, kPciRegBar0High, 0U);
    MockPciIo::set(1U, 0U, 1U, kPciRegInterrupt, 0x0000022FU);

    HdaDeviceInfo infos[4] {};
    ASSERT_EQ(probeAllHdaPci<MockPciIo>(infos, 4U), 2U);
    EXPECT_EQ(infos[0].bus, 0U);
    EXPECT_EQ(infos[0].device, 0x1BU);
    EXPECT_EQ(infos[1].bus, 1U);
    EXPECT_EQ(infos[1].function, 1U);
    ASSERT_TRUE(enableHdaPci<MockPciIo>(infos[0]));
    EXPECT_EQ(
        victorios::hal::PciConfigSpace<MockPciIo>::readConfig32(0U, 0x1BU, 0U, kPciRegCommandStatus), 0x00000006U);

    alignas(128) uint8_t dma[kHdaDmaBytes] {};
    MockHdaMmio::reset();
    MockHdaMmio::dmaBase = dma;
    HdaDriver<MockHdaMmio, 8U> drv;
    ASSERT_EQ(drv.initialize(0x100000U, dma, 0x200000ULL), HdaStatus::Ok);
    EXPECT_EQ(drv.codecMask(), 0x0001U);

    uint64_t resp = 0ULL;
    ASSERT_EQ(drv.sendVerb(0U, 0U, 0x000F0000U, resp), HdaStatus::Ok);
    EXPECT_EQ(resp, 0x0000000010EC0887ULL);

    uint16_t fmt = 0U;
    ASSERT_TRUE(encodePcmFormat(48000U, 2U, 16U, fmt));
    ASSERT_EQ(drv.configureOutputStream(0x300000ULL, 4096U, 1U, fmt), HdaStatus::Ok);
    drv.setOutputStreamRunning(true);
    const uint32_t outBase = kRegStreamBase + kStreamStride;
    EXPECT_NE(MockHdaMmio::regs[outBase] & kSdCtlRun, 0U);
    drv.setOutputStreamRunning(false);
    EXPECT_EQ(MockHdaMmio::regs[outBase] & kSdCtlRun, 0U);

    MockHdaMmio::regs[kRegIntSts] = 0x80000001U;
    EXPECT_EQ(drv.acknowledgeInterrupt(), 0x80000001U);
    // INTSTS is read-only; driver clears RIRBSTS/SDnSTS instead of writing INTSTS.
    EXPECT_EQ(MockHdaMmio::regs[kRegIntSts], 0x80000001U);
}

TEST(HdaTest, FiltersUnsolicitedWrongCodecAndStaleLateRirbEntries)
{
    alignas(128) uint8_t dma[kHdaDmaBytes] {};
    MockHdaMmio::reset();
    MockHdaMmio::dmaBase = dma;
    HdaDriver<MockHdaMmio, 8U> drv;
    ASSERT_EQ(drv.initialize(0x100000U, dma, 0x200000ULL), HdaStatus::Ok);

    // Pre-stage an unsolicited event (bit 36) and a wrong-codec response (codec 3) before sendVerb(0).
    auto* rirb                    = reinterpret_cast<uint64_t*>(dma + 0x0400U);
    rirb[1]                       = (static_cast<uint64_t>(kRirbExUnsol | 0U) << 32U) | 0xAABBCCDDULL;
    rirb[2]                       = (static_cast<uint64_t>(3U) << 32U) | 0xDEAD0003ULL;
    MockHdaMmio::regs[kRegRirbWp] = (MockHdaMmio::regs[kRegRirbWp] & 0xFFFF0000U) | 2U;

    uint64_t resp = 0ULL;
    ASSERT_EQ(drv.sendVerb(0U, 0U, 0x000F0000U, resp), HdaStatus::Ok);
    EXPECT_EQ(resp, 0x0000000010EC0887ULL);

    // Unsolicited event must be preserved and readable separately.
    uint64_t unsol = 0ULL;
    ASSERT_TRUE(drv.popUnsolicitedEvent(unsol));
    EXPECT_EQ(unsol & 0xFFFFFFFFULL, 0xAABBCCDDULL);
    EXPECT_FALSE(drv.popUnsolicitedEvent(unsol));

    // Late solicited entry from a prior timed-out verb must be drained before next verb.
    rirb[4]                       = (static_cast<uint64_t>(0U) << 32U) | 0x11112222ULL;
    MockHdaMmio::regs[kRegRirbWp] = (MockHdaMmio::regs[kRegRirbWp] & 0xFFFF0000U) | 4U;
    ASSERT_EQ(drv.sendVerb(0U, 0U, 0x000F0000U, resp), HdaStatus::Ok);
    EXPECT_EQ(resp, 0x0000000010EC0887ULL);
}

namespace {

struct MockNativeHdaMmio {
    static inline std::unordered_map<uint32_t, uint32_t> regs32 {};
    static inline std::unordered_map<uint32_t, uint16_t> regs16 {};
    static inline std::unordered_map<uint32_t, uint8_t> regs8 {};
    static inline std::unordered_map<uint32_t, uint32_t> read16Counts {};
    static inline std::unordered_map<uint32_t, uint32_t> write16Counts {};
    static inline std::unordered_map<uint32_t, uint32_t> write8Counts {};
    static inline uint8_t* dmaBase { nullptr };

    static void reset()
    {
        regs32.clear();
        regs16.clear();
        regs8.clear();
        read16Counts.clear();
        write16Counts.clear();
        write8Counts.clear();
        regs16[kRegGcap]     = static_cast<uint16_t>((1U << 12U) | (1U << 8U) | kGcap64Ok);
        regs16[kRegStateSts] = 0x0001U;
    }

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        const auto it = regs32.find(offset);
        return (it != regs32.end()) ? it->second : 0U;
    }

    static void write32(uintptr_t, uint32_t offset, uint32_t value) noexcept
    {
        regs32[offset] = value;
    }

    static uint16_t read16(uintptr_t, uint32_t offset) noexcept
    {
        ++read16Counts[offset];
        const auto it = regs16.find(offset);
        return (it != regs16.end()) ? it->second : 0U;
    }

    static void write16(uintptr_t, uint32_t offset, uint16_t value) noexcept
    {
        ++write16Counts[offset];
        if (offset == kRegCorbWp) {
            regs16[kRegCorbWp] = value;
            if (dmaBase != nullptr) {
                auto* rirb            = reinterpret_cast<uint64_t*>(dmaBase + 0x0400U);
                const uint16_t nextWp = static_cast<uint16_t>((regs16[kRegRirbWp] + 1U) & 0xFFU);
                rirb[nextWp]          = 0x000000001AF40022ULL;
                regs16[kRegRirbWp]    = nextWp;
            }
            return;
        }
        if ((offset == kRegRirbWp) && ((value & 0x8000U) != 0U)) {
            regs16[kRegRirbWp] = 0U;
            return;
        }
        regs16[offset] = value;
    }

    static void write8(uintptr_t, uint32_t offset, uint8_t value) noexcept
    {
        ++write8Counts[offset];
        regs8[offset] = value;
    }
};

} // namespace

TEST(HdaTest, SupportsNativeEightAndSixteenBitMmioAccesses)
{
    alignas(128) uint8_t dma[kHdaDmaBytes] {};
    MockNativeHdaMmio::reset();
    MockNativeHdaMmio::dmaBase = dma;
    HdaDriver<MockNativeHdaMmio, 8U> drv;
    ASSERT_EQ(drv.initialize(0x100000U, dma, 0x200000ULL), HdaStatus::Ok);
    EXPECT_EQ(drv.codecMask(), 0x0001U);
    EXPECT_GT(MockNativeHdaMmio::read16Counts[kRegStateSts], 0U);
    EXPECT_EQ(MockNativeHdaMmio::regs8[kRegCorbSize], 0x02U);
    EXPECT_GT(MockNativeHdaMmio::write8Counts[kRegCorbSize], 0U);
    EXPECT_EQ(MockNativeHdaMmio::regs8[kRegRirbSize], 0x02U);
    EXPECT_GT(MockNativeHdaMmio::write8Counts[kRegRirbSize], 0U);
    EXPECT_GT(MockNativeHdaMmio::write8Counts[kRegRirbSts], 0U);
    EXPECT_EQ(MockNativeHdaMmio::regs16[kRegRintCnt], 1U);
    EXPECT_GT(MockNativeHdaMmio::write16Counts[kRegRintCnt], 0U);
    EXPECT_GT(MockNativeHdaMmio::write16Counts[kRegRirbWp], 0U);

    uint64_t resp = 0ULL;
    ASSERT_EQ(drv.sendVerb(0U, 0U, 0x000F0000U, resp), HdaStatus::Ok);
    EXPECT_EQ(resp, 0x000000001AF40022ULL);
    EXPECT_GT(MockNativeHdaMmio::write16Counts[kRegCorbWp], 0U);
    EXPECT_GT(MockNativeHdaMmio::read16Counts[kRegRirbWp], 0U);

    uint16_t fmt = 0U;
    ASSERT_TRUE(encodePcmFormat(48000U, 2U, 16U, fmt));
    ASSERT_EQ(drv.configureOutputStream(0x300000ULL, 4096U, 1U, fmt), HdaStatus::Ok);
    const uint32_t outBase = kRegStreamBase + kStreamStride;
    EXPECT_EQ(MockNativeHdaMmio::regs16[outBase + 0x0CU], 1U);
    EXPECT_EQ(MockNativeHdaMmio::regs16[outBase + 0x12U], fmt);
}

TEST(HdaTest, ConfiguresPcmOutputEngineSubmitsSamplesAndAcknowledgesIrq)
{
    alignas(128) uint8_t dma[kHdaPcmDmaBytes] {};
    MockHdaMmio::reset();
    MockHdaMmio::dmaBase = dma;
    HdaDriver<MockHdaMmio, 8U> drv;
    ASSERT_EQ(drv.initialize(0x100000U, dma, 0x200000ULL), HdaStatus::Ok);

    HdaPcmEngine<MockHdaMmio, 8U> pcm;
    EXPECT_FALSE(pcm.isReady());
    EXPECT_EQ(pcm.submitPcmBytes(nullptr, 0U), 0U);
    EXPECT_FALSE(pcm.acknowledgeStreamIrq(0x100000U));
    ASSERT_EQ(pcm.configureDefaultOutputPath(drv, 0x100000U, dma, 0x200000ULL), HdaStatus::Ok);
    EXPECT_TRUE(pcm.isReady());
    EXPECT_EQ(pcm.dacNid(), 2U);
    EXPECT_EQ(pcm.pinNid(), 3U);

    const uint8_t samples[32] = { 1U, 2U, 3U, 4U };
    EXPECT_EQ(pcm.submitPcmBytes(samples, sizeof(samples)), sizeof(samples));
    EXPECT_EQ(pcm.bytesSubmitted(), 32ULL);
    EXPECT_EQ(dma[kHdaPcmRingOffset], 1U);
    EXPECT_EQ(dma[kHdaPcmRingOffset + 3U], 4U);

    const uint32_t outBase     = kRegStreamBase + kStreamStride;
    MockHdaMmio::regs[outBase] = (0x04U << 24U) | kSdCtlRun;
    EXPECT_TRUE(pcm.acknowledgeStreamIrq(0x100000U));
    EXPECT_EQ(pcm.streamCompletions(), 1ULL);
    EXPECT_EQ(dma[kHdaPcmRingOffset], 0U);
    EXPECT_FALSE(pcm.acknowledgeStreamIrq(0U));

    // Verify odd-sized writes preserve 4-byte stereo S16_LE alignment across calls.
    const uint8_t partial3[3] = { 0x11U, 0x22U, 0x33U };
    const uint8_t next5[5]    = { 0x44U, 0x55U, 0x66U, 0x77U, 0x88U };
    EXPECT_EQ(pcm.submitPcmBytes(partial3, sizeof(partial3)), sizeof(partial3));
    EXPECT_EQ(dma[kHdaPcmRingOffset + 32U], 0U);
    EXPECT_EQ(pcm.submitPcmBytes(next5, sizeof(next5)), sizeof(next5));
    EXPECT_EQ(dma[kHdaPcmRingOffset + 32U], 0x11U);
    EXPECT_EQ(dma[kHdaPcmRingOffset + 35U], 0x44U);
    EXPECT_EQ(dma[kHdaPcmRingOffset + 36U], 0x55U);
    EXPECT_EQ(dma[kHdaPcmRingOffset + 39U], 0x88U);
    MockHdaMmio::regs[outBase] = (0x04U << 24U) | kSdCtlRun;
    EXPECT_TRUE(pcm.acknowledgeStreamIrq(0x100000U));
    EXPECT_EQ(dma[kHdaPcmRingOffset + 32U], 0U);
}

TEST(HdaTest, CachesOutputRunStateAndWrapsBulkPcmCopies)
{
    alignas(128) uint8_t dma[kHdaPcmDmaBytes] {};
    MockHdaMmio::reset();
    MockHdaMmio::dmaBase = dma;
    HdaDriver<MockHdaMmio, 8U> drv;
    EXPECT_FALSE(drv.isOutputStreamRunning());
    ASSERT_EQ(drv.initialize(0x100000U, dma, 0x200000ULL), HdaStatus::Ok);
    EXPECT_FALSE(drv.isOutputStreamRunning());

    uint16_t fmt = 0U;
    ASSERT_TRUE(encodePcmFormat(48000U, 2U, 16U, fmt));
    ASSERT_EQ(drv.configureOutputStream(0x202000ULL, kHdaPcmRingBytes, 1U, fmt), HdaStatus::Ok);
    const uint32_t outBase = kRegStreamBase + kStreamStride;
    MockHdaMmio::readCounts.clear();
    MockHdaMmio::writeCounts.clear();

    drv.setOutputStreamRunning(true);
    EXPECT_TRUE(drv.isOutputStreamRunning());
    EXPECT_EQ(MockHdaMmio::readCounts[outBase], 1U);
    EXPECT_EQ(MockHdaMmio::writeCounts[outBase], 1U);

    // Repeating the same state must skip MMIO entirely.
    drv.setOutputStreamRunning(true);
    EXPECT_EQ(MockHdaMmio::readCounts[outBase], 1U);
    EXPECT_EQ(MockHdaMmio::writeCounts[outBase], 1U);

    drv.setOutputStreamRunning(false);
    EXPECT_FALSE(drv.isOutputStreamRunning());
    EXPECT_EQ(MockHdaMmio::readCounts[outBase], 2U);
    EXPECT_EQ(MockHdaMmio::writeCounts[outBase], 2U);

    drv.setOutputStreamRunning(true);
    EXPECT_TRUE(drv.isOutputStreamRunning());
    ASSERT_EQ(drv.configureOutputStream(0x202000ULL, kHdaPcmRingBytes, 1U, fmt), HdaStatus::Ok);
    EXPECT_FALSE(drv.isOutputStreamRunning());

    HdaPcmEngine<MockHdaMmio, 8U> pcm;
    ASSERT_EQ(pcm.configureDefaultOutputPath(drv, 0x100000U, dma, 0x200000ULL), HdaStatus::Ok);
    uint8_t bulk[kHdaPcmRingBytes] {};
    for (size_t i = 0U; i < sizeof(bulk); ++i)
        bulk[i] = static_cast<uint8_t>(i & 0xFFU);
    // Advance by 3072 B, then wrap a 2049 B write (prefix + 2-slice wrap + 1 B stash).
    ASSERT_EQ(pcm.submitPcmBytes(bulk, 3072U), 3072U);
    ASSERT_EQ(pcm.submitPcmBytes(bulk + 16U, 2049U), 2049U);
    EXPECT_EQ(dma[kHdaPcmRingOffset + 3072U], bulk[16U]);
    EXPECT_EQ(dma[kHdaPcmRingOffset + 4095U], bulk[16U + 1023U]);
    EXPECT_EQ(dma[kHdaPcmRingOffset + 0U], bulk[16U + 1024U]);
    EXPECT_EQ(dma[kHdaPcmRingOffset + 1023U], bulk[16U + 2047U]);
    // Finish the stashed trailing byte with 3 more bytes.
    const uint8_t tail3[3] = { 0xAAU, 0xBBU, 0xCCU };
    ASSERT_EQ(pcm.submitPcmBytes(tail3, sizeof(tail3)), sizeof(tail3));
    EXPECT_EQ(dma[kHdaPcmRingOffset + 1024U], bulk[16U + 2048U]);
    EXPECT_EQ(dma[kHdaPcmRingOffset + 1025U], 0xAAU);
    EXPECT_EQ(dma[kHdaPcmRingOffset + 1027U], 0xCCU);
}
