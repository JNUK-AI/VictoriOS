#include "smbus/intel/i801/I801Driver.hpp"

#include <gtest/gtest.h>
#include <unordered_map>
#include <vector>

namespace {

using namespace smbus::intel::i801;

struct MockPciState {
    std::unordered_map<uint32_t, uint32_t> cfg {};
    uint32_t lastAddr { 0U };
};

struct MockPciPortIo32 {
    static inline MockPciState state {};

    static void reset() noexcept
    {
        state = MockPciState {};
    }

    static uint32_t key(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off) noexcept
    {
        return victorios::hal::PciConfigSpace<MockPciPortIo32>::encodeAddress(bus, dev, fn, off);
    }

    static void writeDword(uint16_t port, uint32_t value) noexcept
    {
        if (port == victorios::hal::kPciConfigAddressPort) {
            state.lastAddr = value;
        } else if (port == victorios::hal::kPciConfigDataPort) {
            state.cfg[state.lastAddr] = value;
        }
    }

    static uint32_t readDword(uint16_t port) noexcept
    {
        if (port != victorios::hal::kPciConfigDataPort) {
            return 0xFFFFFFFFU;
        }
        const auto it = state.cfg.find(state.lastAddr);
        return (it != state.cfg.end()) ? it->second : 0xFFFFFFFFU;
    }
};

struct MockI801State {
    uint16_t base { 0x0580U };
    uint8_t hstSts { 0U };
    uint8_t hstCnt { 0U };
    uint8_t hstCmd { 0U };
    uint8_t xmitSlva { 0U };
    uint8_t hstD0 { 0U };
    uint8_t hstD1 { 0U };
    uint8_t auxSts { 0U };
    uint8_t auxCtl { 0U };
    uint8_t blockBuf[kSmbusMaxBlockBytes] {};
    uint8_t blockIdx { 0U };
    uint32_t preBusyZeroPolls { 0U };
    uint32_t busyPollsRemaining { 0U };
    bool pendingStartCompletion { false };
    bool stuckBusy { false };
    bool hangOnStart { false };
    bool inUse { false };
    uint8_t nextDoneSts { kHstStsIntr };
    uint8_t nextAuxSts { 0U };
    uint8_t nextRxByte { 0U };
    uint16_t nextRxWord { 0U };
    uint8_t nextBlockLen { 0U };
    std::vector<uint8_t> writtenBlock {};
    bool killIssued { false };
    uint8_t lastProtocol { 0U };
};

struct MockI801PortIo {
    static inline MockI801State s {};

    static void reset(uint16_t base = 0x0580U) noexcept
    {
        s      = MockI801State {};
        s.base = base;
    }

    static uint8_t readByte(uint16_t port) noexcept
    {
        const uint16_t off = static_cast<uint16_t>(port - s.base);
        switch (off) {
        case kRegHstSts:
            return readHostStatus();
        case kRegHstCnt:
            s.blockIdx = 0U;
            return s.hstCnt;
        case kRegHstCmd:
            return s.hstCmd;
        case kRegXmitSlva:
            return s.xmitSlva;
        case kRegHstD0:
            return s.hstD0;
        case kRegHstD1:
            return s.hstD1;
        case kRegHostBlockDb:
            return readBlockByte();
        case kRegAuxSts:
            return s.auxSts;
        case kRegAuxCtl:
            return s.auxCtl;
        default:
            return 0U;
        }
    }

    static void writeByte(uint16_t port, uint8_t value) noexcept
    {
        const uint16_t off = static_cast<uint16_t>(port - s.base);
        switch (off) {
        case kRegHstSts:
            s.hstSts = static_cast<uint8_t>(s.hstSts & ~(value & kHstStsClearMask));
            if ((value & kHstStsInUse) != 0U) {
                s.inUse = false;
            }
            break;
        case kRegHstCnt:
            handleHostControl(value);
            break;
        case kRegHstCmd:
            s.hstCmd = value;
            break;
        case kRegXmitSlva:
            s.xmitSlva = value;
            break;
        case kRegHstD0:
            s.hstD0 = value;
            break;
        case kRegHstD1:
            s.hstD1 = value;
            break;
        case kRegHostBlockDb:
            writeBlockByte(value);
            break;
        case kRegAuxSts:
            s.auxSts = static_cast<uint8_t>(s.auxSts & ~value);
            break;
        case kRegAuxCtl:
            s.auxCtl = value;
            break;
        default:
            break;
        }
    }

private:
    static uint8_t readHostStatus() noexcept
    {
        uint8_t val = s.hstSts;
        if (s.stuckBusy) {
            val |= kHstStsBusy;
        } else if (s.preBusyZeroPolls > 0U) {
            --s.preBusyZeroPolls;
            val = 0U;
        } else if (s.busyPollsRemaining > 0U) {
            --s.busyPollsRemaining;
            val |= kHstStsBusy;
        } else if (s.pendingStartCompletion) {
            s.pendingStartCompletion = false;
            s.hstSts                 = s.nextDoneSts;
            val                      = s.hstSts;
        }
        if (s.inUse) {
            val |= kHstStsInUse;
        } else {
            s.inUse = true;
        }
        return val;
    }

    static uint8_t readBlockByte() noexcept
    {
        if (s.blockIdx >= kSmbusMaxBlockBytes) {
            return 0U;
        }
        return s.blockBuf[s.blockIdx++];
    }

    static void writeBlockByte(uint8_t value) noexcept
    {
        if (s.blockIdx < kSmbusMaxBlockBytes) {
            s.blockBuf[s.blockIdx++] = value;
            s.writtenBlock.push_back(value);
        }
    }

    static void handleHostControl(uint8_t value) noexcept
    {
        s.hstCnt = value;
        if ((value & kHstCntKill) != 0U) {
            s.killIssued = true;
            s.hstSts |= kHstStsFailed;
            return;
        }
        if ((value & kHstCntStart) == 0U) {
            return;
        }
        if (s.hangOnStart) {
            s.stuckBusy = true;
            return;
        }
        s.lastProtocol = static_cast<uint8_t>(value & 0x1CU);
        s.auxSts       = s.nextAuxSts;
        if ((s.preBusyZeroPolls > 0U) || (s.busyPollsRemaining > 0U)) {
            s.hstSts                 = 0U;
            s.pendingStartCompletion = true;
        } else {
            s.hstSts = s.nextDoneSts;
        }
        if (s.lastProtocol == kHstCntByte || s.lastProtocol == kHstCntByteData) {
            if ((s.xmitSlva & 1U) != 0U) {
                s.hstD0 = s.nextRxByte;
            }
        } else if (s.lastProtocol == kHstCntWordData && (s.xmitSlva & 1U) != 0U) {
            s.hstD0 = static_cast<uint8_t>(s.nextRxWord & 0xFFU);
            s.hstD1 = static_cast<uint8_t>((s.nextRxWord >> 8U) & 0xFFU);
        } else if (s.lastProtocol == kHstCntBlockData && (s.xmitSlva & 1U) != 0U) {
            s.hstD0 = s.nextBlockLen;
        }
    }
};

static_assert(victorios::hal::PortIo32Device<MockPciPortIo32>);
static_assert(victorios::hal::PortIoDevice<MockI801PortIo>);

void seedHost001f3(uint16_t deviceId, uint32_t rawBar4, uint8_t rawHostc)
{
    MockPciPortIo32::reset();
    auto& cfg                                             = MockPciPortIo32::state.cfg;
    const uint32_t id                                     = (static_cast<uint32_t>(deviceId) << 16U) | kI801VendorId;
    cfg[MockPciPortIo32::key(0U, 0x1FU, 3U, 0x00U)]       = id;
    cfg[MockPciPortIo32::key(0U, 0x1FU, 3U, 0x04U)]       = 0x02800000U;
    cfg[MockPciPortIo32::key(0U, 0x1FU, 3U, 0x10U)]       = 0xFBF15004U;
    cfg[MockPciPortIo32::key(0U, 0x1FU, 3U, 0x14U)]       = 0x00000000U;
    cfg[MockPciPortIo32::key(0U, 0x1FU, 3U, kPciRegBar4)] = rawBar4;
    cfg[MockPciPortIo32::key(0U, 0x1FU, 3U, kPciRegSubsysIds)] = 0x86001043U;
    cfg[MockPciPortIo32::key(0U, 0x1FU, 3U, 0x3CU)]            = 0x00000312U;
    cfg[MockPciPortIo32::key(0U, 0x1FU, 3U, kPciRegHostc)]     = rawHostc;
}

} // namespace

TEST(I801Test, HelperValidationAndErrorPrecedence)
{
    EXPECT_TRUE(isSupportedDeviceId(kI801VendorId, kI801DeviceIdC610));
    EXPECT_TRUE(isSupportedDeviceId(kI801VendorId, kI801DeviceIdIch9));
    EXPECT_FALSE(isSupportedDeviceId(0x1022U, kI801DeviceIdC610));
    EXPECT_FALSE(isSupportedDeviceId(kI801VendorId, 0x1234U));

    EXPECT_EQ(decodeIoBar4(0x0581U), 0x0580U);
    EXPECT_EQ(decodeIoBar4(0x0580U), 0U);
    EXPECT_EQ(decodeIoBar4(0x0001U), 0U);
    EXPECT_EQ(decodeIoBar4(0x00010581U), 0U);
    EXPECT_EQ(decodeIoBar4(0xFFE1U), 0xFFE0U);
    EXPECT_FALSE(isValidIoBase(0x0581U));
    EXPECT_FALSE(isValidIoBase(0x0000U));

    EXPECT_EQ(sanitiseHostc(0x17U), 0x11U);
    EXPECT_EQ(sanitiseHostc(0x00U), 0x01U);

    EXPECT_FALSE(isValidTargetAddress(0x07U));
    EXPECT_TRUE(isValidTargetAddress(0x08U));
    EXPECT_TRUE(isValidTargetAddress(0x50U));
    EXPECT_TRUE(isValidTargetAddress(0x77U));
    EXPECT_FALSE(isValidTargetAddress(0x78U));

    EXPECT_TRUE(isSpdWriteBlocked(0x50U, true, true));
    EXPECT_TRUE(isSpdWriteBlocked(0x57U, true, true));
    EXPECT_FALSE(isSpdWriteBlocked(0x50U, false, true));
    EXPECT_FALSE(isSpdWriteBlocked(0x50U, true, false));
    EXPECT_FALSE(isSpdWriteBlocked(0x4FU, true, true));

    EXPECT_EQ(encodeTargetAddress(0x50U, false), 0xA0U);
    EXPECT_EQ(encodeTargetAddress(0x50U, true), 0xA1U);

    EXPECT_EQ(classifyTransferStatus(kHstStsIntr | kHstStsDevErr | kHstStsBusErr, kAuxStsCrcErr),
        SmbusStatus::PecOrKillError);
    EXPECT_EQ(classifyTransferStatus(kHstStsFailed | kHstStsBusErr, 0U), SmbusStatus::PecOrKillError);
    EXPECT_EQ(classifyTransferStatus(kHstStsBusErr | kHstStsDevErr, 0U), SmbusStatus::BusCollision);
    EXPECT_EQ(classifyTransferStatus(kHstStsDevErr, 0U), SmbusStatus::DeviceError);
    EXPECT_EQ(classifyTransferStatus(kHstStsIntr, 0U), SmbusStatus::Ok);
    EXPECT_EQ(classifyTransferStatus(0U, 0U), SmbusStatus::Timeout);
}

TEST(I801Test, ProbeC610AndIch9AndRejectInvalidBar4)
{
    seedHost001f3(kI801DeviceIdC610, 0x00000581U, 0x16U);
    I801DeviceInfo info {};
    ASSERT_TRUE(probeI801Pci<MockPciPortIo32>(0U, 0x1FU, 3U, info));
    EXPECT_EQ(info.vendorId, kI801VendorId);
    EXPECT_EQ(info.deviceId, kI801DeviceIdC610);
    EXPECT_EQ(info.subsystemId, 0x86001043U);
    EXPECT_EQ(info.mmioBar0, 0xFBF15000ULL);
    EXPECT_EQ(info.ioBase, 0x0580U);
    EXPECT_EQ(info.irqLine, 18U);
    EXPECT_EQ(info.irqPin, 3U);
    EXPECT_EQ(info.hostc, static_cast<uint8_t>(kHostcSpdWd | kHostcHstEn));
    const uint32_t updatedCmd = MockPciPortIo32::state.cfg[MockPciPortIo32::key(0U, 0x1FU, 3U, 0x04U)];
    EXPECT_NE(updatedCmd & kPciCmdIoSpace, 0U);
    EXPECT_NE(updatedCmd & victorios::hal::kPciCmdMemorySpace, 0U);
    EXPECT_EQ(updatedCmd & 0xFFFF0000U, 0U);

    EXPECT_FALSE(probeI801Pci<MockPciPortIo32>(0U, 32U, 0U, info));
    EXPECT_FALSE(probeI801Pci<MockPciPortIo32>(0U, 0U, 8U, info));

    seedHost001f3(kI801DeviceIdIch9, 0x00000701U, 0x00U);
    ASSERT_TRUE(probeI801Pci<MockPciPortIo32>(0U, 0x1FU, 3U, info));
    EXPECT_EQ(info.deviceId, kI801DeviceIdIch9);
    EXPECT_EQ(info.ioBase, 0x0700U);

    seedHost001f3(0x9999U, 0x00000581U, 0x00U);
    EXPECT_FALSE(probeI801Pci<MockPciPortIo32>(0U, 0x1FU, 3U, info));

    seedHost001f3(kI801DeviceIdC610, 0x00000580U, 0x00U);
    EXPECT_FALSE(probeI801Pci<MockPciPortIo32>(0U, 0x1FU, 3U, info));
}

TEST(I801Test, ScalarAndSpdProtectionOperations)
{
    MockI801PortIo::reset(0x0580U);
    I801Driver<MockI801PortIo, 16U> drv;
    uint8_t outByte  = 0xFFU;
    uint16_t outWord = 0xFFFFU;
    EXPECT_EQ(drv.quickCommand(0x20U, true), SmbusStatus::NotInitialized);
    EXPECT_EQ(drv.readByte(0x20U, outByte), SmbusStatus::NotInitialized);
    EXPECT_EQ(outByte, 0U);

    EXPECT_FALSE(drv.initialize(0x0581U));
    seedHost001f3(kI801DeviceIdC610, 0x00000581U, kHostcSpdWd);
    I801DeviceInfo info {};
    ASSERT_TRUE(probeI801Pci<MockPciPortIo32>(0U, 0x1FU, 3U, info));
    ASSERT_TRUE(drv.initializeFromPci(info));
    EXPECT_TRUE(drv.isInitialized());
    EXPECT_EQ(drv.ioBase(), 0x0580U);
    EXPECT_TRUE(drv.isSpdWriteDisabled());

    EXPECT_EQ(drv.quickCommand(0x20U, false), SmbusStatus::Ok);
    EXPECT_EQ(MockI801PortIo::s.xmitSlva, 0x40U);
    EXPECT_EQ(MockI801PortIo::s.lastProtocol, kHstCntQuick);

    MockI801PortIo::s.nextRxByte = 0x5AU;
    ASSERT_EQ(drv.readByte(0x50U, outByte), SmbusStatus::Ok);
    EXPECT_EQ(outByte, 0x5AU);
    EXPECT_EQ(drv.writeByte(0x30U, 0xA5U), SmbusStatus::Ok);
    EXPECT_EQ(MockI801PortIo::s.hstCmd, 0xA5U);

    MockI801PortIo::s.nextRxByte = 0x3CU;
    ASSERT_EQ(drv.readByteData(0x50U, 0x02U, outByte), SmbusStatus::Ok);
    EXPECT_EQ(outByte, 0x3CU);
    EXPECT_EQ(drv.writeByteData(0x50U, 0x02U, 0x11U), SmbusStatus::SpdWriteProtected);
    EXPECT_EQ(drv.writeByteData(0x30U, 0x04U, 0x7EU), SmbusStatus::Ok);
    EXPECT_EQ(MockI801PortIo::s.hstD0, 0x7EU);

    MockI801PortIo::s.nextRxWord = 0xBEEFU;
    ASSERT_EQ(drv.readWordData(0x44U, 0x10U, outWord), SmbusStatus::Ok);
    EXPECT_EQ(outWord, 0xBEEFU);
    ASSERT_EQ(drv.writeWordData(0x44U, 0x12U, 0x1234U), SmbusStatus::Ok);
    EXPECT_EQ(MockI801PortIo::s.hstD0, 0x34U);
    EXPECT_EQ(MockI801PortIo::s.hstD1, 0x12U);

    EXPECT_EQ(drv.readByteData(0x04U, 0x00U, outByte), SmbusStatus::InvalidArgument);
    EXPECT_EQ(outByte, 0U);
}

TEST(I801Test, BlockTransfersBoundsTimeoutAndSemaphore)
{
    MockI801PortIo::reset(0x0580U);
    I801Driver<MockI801PortIo, 4U> drv;
    ASSERT_TRUE(drv.initialize(0x0580U, false));
    // Verify initialize() released the INUSE_STS bit latched during waitForHostIdle().
    EXPECT_TRUE(drv.acquireBusSemaphore());
    EXPECT_FALSE(drv.acquireBusSemaphore());
    drv.releaseBusSemaphore();
    EXPECT_TRUE(drv.acquireBusSemaphore());
    drv.releaseBusSemaphore();

    const uint8_t txData[4] { 0x10U, 0x20U, 0x30U, 0x40U };
    ASSERT_EQ(drv.writeBlockData(0x28U, 0x09U, victorios::types::Span<const uint8_t>(txData, 4U)), SmbusStatus::Ok);
    EXPECT_EQ(MockI801PortIo::s.writtenBlock.size(), 4U);
    EXPECT_EQ(MockI801PortIo::s.writtenBlock[3], 0x40U);
    EXPECT_EQ(MockI801PortIo::s.auxCtl, 0U);

    EXPECT_EQ(drv.writeBlockData(0x28U, 0x09U, victorios::types::Span<const uint8_t>()), SmbusStatus::InvalidArgument);
    uint8_t tooLong[33] {};
    EXPECT_EQ(drv.writeBlockData(0x28U, 0x09U, victorios::types::Span<const uint8_t>(tooLong, 33U)),
        SmbusStatus::InvalidArgument);

    for (uint8_t i = 0U; i < 3U; ++i) {
        MockI801PortIo::s.blockBuf[i] = static_cast<uint8_t>(0xA0U + i);
    }
    MockI801PortIo::s.nextBlockLen = 3U;
    SmbusBlockBuffer rxBlock {};
    ASSERT_EQ(drv.readBlockData(0x28U, 0x0AU, rxBlock), SmbusStatus::Ok);
    EXPECT_EQ(rxBlock.length, 3U);
    EXPECT_EQ(rxBlock.bytes[0], 0xA0U);
    EXPECT_EQ(rxBlock.bytes[2], 0xA2U);
    EXPECT_EQ(MockI801PortIo::s.auxCtl, 0U);

    MockI801PortIo::s.nextBlockLen = 33U;
    EXPECT_EQ(drv.readBlockData(0x28U, 0x0AU, rxBlock), SmbusStatus::DeviceError);
    EXPECT_EQ(rxBlock.length, 0U);
    EXPECT_EQ(MockI801PortIo::s.auxCtl, 0U);

    MockI801PortIo::s.nextBlockLen = 0U;
    EXPECT_EQ(drv.readBlockData(0x28U, 0x0AU, rxBlock), SmbusStatus::DeviceError);
    EXPECT_EQ(rxBlock.length, 0U);

    // Delayed start: poll 0 sees BUSY=0/INTR=0, poll 1 sees BUSY=1, poll 2 sees BUSY=0/INTR=1.
    MockI801PortIo::s.preBusyZeroPolls   = 1U;
    MockI801PortIo::s.busyPollsRemaining = 1U;
    MockI801PortIo::s.nextRxByte         = 0x6DU;
    uint8_t delayedVal                   = 0U;
    EXPECT_EQ(drv.readByteData(0x28U, 0x0BU, delayedVal), SmbusStatus::Ok);
    EXPECT_EQ(delayedVal, 0x6DU);
    EXPECT_EQ(MockI801PortIo::s.preBusyZeroPolls, 0U);
    EXPECT_EQ(MockI801PortIo::s.busyPollsRemaining, 0U);

    MockI801PortIo::s.hangOnStart = true;
    EXPECT_EQ(drv.quickCommand(0x28U, true), SmbusStatus::Timeout);
    EXPECT_TRUE(MockI801PortIo::s.killIssued);

    I801Driver<MockI801PortIo, 4U> stuckDrv;
    EXPECT_FALSE(stuckDrv.initialize(0x0580U));
}

TEST(I801Test, FaultInjectionClassifiesHardwareErrors)
{
    MockI801PortIo::reset(0x0580U);
    I801Driver<MockI801PortIo, 8U> drv;
    ASSERT_TRUE(drv.initialize(0x0580U));

    uint8_t value                 = 0xAAU;
    MockI801PortIo::s.nextDoneSts = kHstStsDevErr;
    EXPECT_EQ(drv.readByteData(0x20U, 0x01U, value), SmbusStatus::DeviceError);
    EXPECT_EQ(value, 0U);

    MockI801PortIo::s.nextDoneSts = kHstStsBusErr;
    EXPECT_EQ(drv.writeByteData(0x20U, 0x01U, 0x02U), SmbusStatus::BusCollision);

    MockI801PortIo::s.nextDoneSts = kHstStsIntr;
    MockI801PortIo::s.nextAuxSts  = kAuxStsCrcErr;
    EXPECT_EQ(drv.readByte(0x20U, value), SmbusStatus::PecOrKillError);
    EXPECT_EQ(value, 0U);
}
