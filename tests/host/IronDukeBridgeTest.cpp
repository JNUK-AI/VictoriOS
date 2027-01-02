#include "victorios/fs/IronDukeBridgeOps.hpp"

#include <gtest/gtest.h>
#include <stdint.h>
#include <string_view>

namespace {

using victorios::fs::IronDukeCredsHeader;
using victorios::fs::IronDukeHandleTable;
using victorios::fs::IronDukeMountMode;
using victorios::fs::isValidIronDukeCtlOp;
using victorios::fs::kIronDukeHandleBase;
using victorios::fs::kMaxIronDukeHandles;
using victorios::fs::matchIronDukeMount;
using victorios::fs::translateIronDukeDispatchError;
using victorios::types::StringView;

std::string_view toStd(StringView sv)
{
    return std::string_view(sv.data(), sv.size());
}

TEST(IronDukeBridgeTest, MatchesMountPrefixesAndExcludesVirtualRoots)
{
    StringView rel {};
    EXPECT_FALSE(matchIronDukeMount("/mnt/ironduke", IronDukeMountMode::Disabled, rel));
    EXPECT_FALSE(matchIronDukeMount("", IronDukeMountMode::Secondary, rel));
    EXPECT_FALSE(matchIronDukeMount("mnt/ironduke", IronDukeMountMode::Secondary, rel));
    EXPECT_FALSE(matchIronDukeMount("/mnt/ironduke2", IronDukeMountMode::Secondary, rel));
    EXPECT_FALSE(matchIronDukeMount("/dev/ironduke", IronDukeMountMode::Rootfs, rel));
    EXPECT_FALSE(matchIronDukeMount("/proc/status", IronDukeMountMode::Rootfs, rel));

    ASSERT_TRUE(matchIronDukeMount("/mnt/ironduke", IronDukeMountMode::Secondary, rel));
    EXPECT_EQ(toStd(rel), "/");
    ASSERT_TRUE(matchIronDukeMount("/mnt/ironduke/data/file.bin", IronDukeMountMode::Secondary, rel));
    EXPECT_EQ(toStd(rel), "/data/file.bin");

    ASSERT_TRUE(matchIronDukeMount("/", IronDukeMountMode::Rootfs, rel));
    EXPECT_EQ(toStd(rel), "/");
    ASSERT_TRUE(matchIronDukeMount("/etc/config", IronDukeMountMode::Rootfs, rel));
    EXPECT_EQ(toStd(rel), "/etc/config");
}

TEST(IronDukeBridgeTest, HandleTableLifecycleAndBounds)
{
    IronDukeHandleTable table;
    table.reset();
    EXPECT_EQ(table.activeCount(), 0U);
    EXPECT_EQ(table.lookup(kIronDukeHandleBase - 1), nullptr);
    EXPECT_EQ(table.lookup(kIronDukeHandleBase), nullptr);
    EXPECT_EQ(table.lookup(kIronDukeHandleBase + static_cast<int32_t>(kMaxIronDukeHandles)), nullptr);

    const int32_t h0 = table.allocate(42ULL, 0U, false, "/mnt/ironduke/a");
    ASSERT_GE(h0, kIronDukeHandleBase);
    EXPECT_EQ(table.activeCount(), 1U);
    auto* const slot = table.lookup(h0);
    ASSERT_NE(slot, nullptr);
    EXPECT_EQ(slot->kind, 1U);
    EXPECT_EQ(slot->refCount, 1U);
    EXPECT_EQ(table.addRef(h0), 0LL);
    EXPECT_EQ(slot->refCount, 2U);
    EXPECT_EQ(table.addRef(kIronDukeHandleBase - 1), victorios::abi::kErrBadCap);

    slot->refCount = UINT32_MAX;
    EXPECT_EQ(table.addRef(h0), victorios::abi::kErrInvalidArg);
    slot->refCount = 2U;

    bool freed = false;
    EXPECT_EQ(table.release(h0, freed), 0LL);
    EXPECT_FALSE(freed);
    EXPECT_EQ(table.release(kIronDukeHandleBase - 1, freed), victorios::abi::kErrBadCap);

    table.markAllDisconnected();
    EXPECT_TRUE(table.lookup(h0)->disconnected);

    EXPECT_EQ(table.release(h0, freed), 0LL);
    EXPECT_TRUE(freed);
    EXPECT_EQ(table.activeCount(), 0U);

    for (size_t i = 0U; i < kMaxIronDukeHandles; ++i) {
        ASSERT_GE(table.allocate(i + 1U, 2U, false, "/x"), kIronDukeHandleBase);
    }
    EXPECT_EQ(table.allocate(999ULL, 1U, false, "/full"), static_cast<int32_t>(victorios::abi::kErrMFile));
}

TEST(IronDukeBridgeTest, CredsPackOpcodesAndErrorTranslation)
{
    IronDukeCredsHeader hdr {};
    hdr.uid           = 1000U;
    hdr.gid           = 1001U;
    hdr.pid           = 42U;
    hdr.tid           = 7U;
    hdr.opcode        = 0x70FULL;
    hdr.payloadLength = 512U;
    hdr.flags         = 3U;
    uint8_t wire[32] {};
    hdr.packLe(wire);
    EXPECT_EQ(wire[0], 0xE8U);
    EXPECT_EQ(wire[1], 0x03U);
    EXPECT_EQ(wire[16], 0x0FU);
    EXPECT_EQ(wire[17], 0x07U);
    EXPECT_EQ(wire[24], 0x00U);
    EXPECT_EQ(wire[25], 0x02U);

    EXPECT_TRUE(isValidIronDukeCtlOp(0x701ULL, 0U));
    EXPECT_TRUE(isValidIronDukeCtlOp(0x70FULL, IronDukeCredsHeader::kMaxCtlPayloadBytes));
    EXPECT_TRUE(isValidIronDukeCtlOp(0x7FFULL, 64U));
    EXPECT_FALSE(isValidIronDukeCtlOp(0x700ULL, 0U));
    EXPECT_FALSE(isValidIronDukeCtlOp(0x710ULL, 0U));
    EXPECT_FALSE(isValidIronDukeCtlOp(0x701ULL, IronDukeCredsHeader::kMaxCtlPayloadBytes + 1U));

    EXPECT_EQ(translateIronDukeDispatchError(0U), 0LL);
    EXPECT_EQ(translateIronDukeDispatchError(1U), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(translateIronDukeDispatchError(2U), victorios::abi::kErrIo);
    EXPECT_EQ(translateIronDukeDispatchError(3U), victorios::abi::kErrBusy);
    EXPECT_EQ(translateIronDukeDispatchError(4U), victorios::abi::kErrNoDev);
    EXPECT_EQ(translateIronDukeDispatchError(99U), victorios::abi::kErrIo);
}

} // namespace
