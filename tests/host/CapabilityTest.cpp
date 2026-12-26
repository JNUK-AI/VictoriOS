#include "victorios/ipc/Capability.hpp"
#include "victorios/ipc/CNode.hpp"

#include <gtest/gtest.h>

using victorios::ipc::Capability;
using victorios::ipc::CapabilityKind;
using victorios::ipc::CapabilityRights;
using victorios::ipc::CNode;
using victorios::ipc::kCNodeSlots;
using victorios::ipc::kRightAll;
using victorios::ipc::kRightGrant;
using victorios::ipc::kRightNone;
using victorios::ipc::kRightRead;
using victorios::ipc::kRightWrite;

TEST(CapabilityTest, EnforcesRightsAttenuationAndImmutableBadgeOnMint)
{
    const CapabilityRights rw { kRightRead | kRightWrite };
    EXPECT_TRUE(rw.canRead());
    EXPECT_TRUE(rw.canWrite());
    EXPECT_FALSE(rw.canGrant());
    EXPECT_TRUE(rw.contains(kRightRead));
    EXPECT_FALSE(rw.contains(kRightAll));

    const Capability unbadged {
        .kind     = CapabilityKind::Endpoint,
        .rights   = rw,
        .objectId = 42ULL,
        .badge    = 0ULL,
    };
    EXPECT_TRUE(unbadged.isValid());
    EXPECT_TRUE(unbadged.hasRights(kRightRead | kRightWrite));
    EXPECT_FALSE(unbadged.hasRights(kRightGrant));

    // Minting can add an initial badge and attenuate rights, never escalate them.
    const Capability badged = unbadged.mint(kRightRead | kRightGrant, 0x10ULL);
    EXPECT_TRUE(badged.isValid());
    EXPECT_EQ(badged.objectId, 42ULL);
    EXPECT_EQ(badged.badge, 0x10ULL);
    EXPECT_TRUE(badged.rights.canRead());
    EXPECT_FALSE(badged.rights.canWrite());
    EXPECT_FALSE(badged.rights.canGrant());

    // Minting from an already-badged capability must preserve its original badge.
    const Capability reMinted = badged.mint(kRightAll, 0x99ULL);
    EXPECT_EQ(reMinted.badge, 0x10ULL);
    EXPECT_EQ(reMinted.rights.mask, kRightRead);

    // Invalid capabilities cannot be minted or validated.
    const Capability invalid {};
    EXPECT_FALSE(invalid.isValid());
    EXPECT_FALSE(invalid.hasRights(kRightRead));
    EXPECT_FALSE(invalid.mint(kRightAll, 1ULL).isValid());
}

TEST(CapabilityTest, ManagesCNodeInsertLookupMintCopyAndRevoke)
{
    CNode serverNode;
    CNode clientNode;

    const Capability rootEndpoint {
        .kind     = CapabilityKind::Endpoint,
        .rights   = CapabilityRights { kRightAll },
        .objectId = 1ULL,
        .badge    = 0ULL,
    };

    EXPECT_TRUE(serverNode.insert(1U, rootEndpoint));
    EXPECT_EQ(serverNode.usedCount(), 1U);

    // Reject duplicate slot insertion, invalid capabilities, and out-of-range slots.
    EXPECT_FALSE(serverNode.insert(1U, rootEndpoint));
    EXPECT_FALSE(serverNode.insert(2U, Capability {}));
    EXPECT_FALSE(serverNode.insert(static_cast<uint32_t>(kCNodeSlots), rootEndpoint));
    EXPECT_EQ(serverNode.lookup(static_cast<uint32_t>(kCNodeSlots)), nullptr);
    EXPECT_EQ(serverNode.lookupMutable(static_cast<uint32_t>(kCNodeSlots)), nullptr);
    EXPECT_EQ(serverNode.lookupMutable(0U), nullptr);

    // Mint a write-only badged endpoint handle for the client.
    EXPECT_TRUE(clientNode.mint(1U, serverNode, 1U, kRightWrite, 0x10ULL));
    EXPECT_FALSE(clientNode.mint(2U, serverNode, 0U, kRightAll, 0x10ULL));

    Capability* clientSlot1 = clientNode.lookupMutable(1U);
    ASSERT_NE(clientSlot1, nullptr);
    EXPECT_EQ(clientSlot1->badge, 0x10ULL);
    EXPECT_TRUE(clientSlot1->hasRights(kRightWrite));
    EXPECT_FALSE(clientSlot1->hasRights(kRightRead));

    // Copy between CNodes and confirm revocation frees slots cleanly.
    EXPECT_TRUE(clientNode.copy(2U, serverNode, 1U));
    EXPECT_FALSE(clientNode.copy(3U, serverNode, 9U));
    EXPECT_EQ(clientNode.usedCount(), 2U);

    EXPECT_TRUE(clientNode.revoke(2U));
    EXPECT_FALSE(clientNode.revoke(2U));
    EXPECT_FALSE(clientNode.revoke(static_cast<uint32_t>(kCNodeSlots)));
    EXPECT_EQ(clientNode.lookup(2U), nullptr);
    EXPECT_EQ(clientNode.usedCount(), 1U);

    const uint64_t rtcRange = victorios::ipc::encodeIoPortRange(0x70U, 2U);
    EXPECT_TRUE(victorios::ipc::ioPortRangeContains(rtcRange, 0x70U));
    EXPECT_TRUE(victorios::ipc::ioPortRangeContains(rtcRange, 0x71U));
    EXPECT_FALSE(victorios::ipc::ioPortRangeContains(rtcRange, 0x6FU));
    EXPECT_FALSE(victorios::ipc::ioPortRangeContains(rtcRange, 0x72U));
    EXPECT_FALSE(victorios::ipc::ioPortRangeContains(victorios::ipc::encodeIoPortRange(0x70U, 0U), 0x70U));
    const Capability ioCap {
        .kind     = CapabilityKind::IoPort,
        .rights   = CapabilityRights { kRightRead },
        .objectId = rtcRange,
        .badge    = 0ULL,
    };
    EXPECT_TRUE(ioCap.isValid());
    EXPECT_TRUE(ioCap.hasRights(kRightRead));
    EXPECT_FALSE(ioCap.hasRights(kRightWrite));

    const uint64_t irqObj = victorios::ipc::encodeIrqGsi(11U);
    EXPECT_EQ(victorios::ipc::decodeIrqGsi(irqObj), 11U);
    EXPECT_EQ(victorios::ipc::decodeIrqGsi(0ULL), 0xFFFFFFFFU);
    const Capability irqCap {
        .kind     = CapabilityKind::Irq,
        .rights   = CapabilityRights { kRightRead | kRightWrite },
        .objectId = irqObj,
        .badge    = 0ULL,
    };
    EXPECT_TRUE(irqCap.isValid());
    EXPECT_TRUE(irqCap.hasRights(kRightRead | kRightWrite));

    const Capability frameCap {
        .kind     = CapabilityKind::MemoryFrame,
        .rights   = CapabilityRights { kRightAll },
        .objectId = 0x10000001ULL,
        .badge    = 0ULL,
    };
    const Capability mintedFrame = frameCap.mint(kRightRead | kRightWrite, 0xCAFEBABEULL);
    EXPECT_TRUE(mintedFrame.isValid());
    EXPECT_EQ(mintedFrame.badge, 0xCAFEBABEULL);
    EXPECT_EQ(mintedFrame.rights.mask, kRightRead | kRightWrite);
    EXPECT_EQ(mintedFrame.mint(kRightRead, 0x1111ULL).badge, 0xCAFEBABEULL);
    EXPECT_EQ(irqCap.mint(kRightRead, 0x1234ULL).badge, 0ULL);
}

TEST(CapabilityTest, CNodeSeqlockTracksMutationsAndReadsSnapshots)
{
    CNode node;
    EXPECT_EQ(node.writeSequence(), 0U);

    Capability snap {};
    EXPECT_TRUE(node.tryReadSlotSnapshot(0U, snap));
    EXPECT_FALSE(snap.isValid());

    EXPECT_TRUE(node.tryReadSlotSnapshot(static_cast<uint32_t>(kCNodeSlots), snap));
    EXPECT_FALSE(snap.isValid());

    const Capability epCap {
        .kind     = CapabilityKind::Endpoint,
        .rights   = CapabilityRights { kRightRead | kRightWrite },
        .objectId = 123ULL,
        .badge    = 7ULL,
    };
    ASSERT_TRUE(node.insert(3U, epCap));
    EXPECT_EQ(node.writeSequence(), 2U);

    EXPECT_TRUE(node.tryReadSlotSnapshot(3U, snap));
    EXPECT_TRUE(snap.isValid());
    EXPECT_EQ(snap.objectId, 123ULL);
    EXPECT_EQ(snap.badge, 7ULL);

    ASSERT_TRUE(node.revoke(3U));
    EXPECT_EQ(node.writeSequence(), 4U);
    EXPECT_TRUE(node.tryReadSlotSnapshot(3U, snap));
    EXPECT_FALSE(snap.isValid());
}
