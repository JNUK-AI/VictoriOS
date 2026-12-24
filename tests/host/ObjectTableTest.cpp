#include "victorios/ipc/ObjectTable.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <gtest/gtest.h>
#include <string_view>

using victorios::ipc::copyPathToBuffer;
using victorios::ipc::Endpoint;
using victorios::ipc::kMaxEndpoints;
using victorios::ipc::kMaxSharedFrames;
using victorios::ipc::ObjectTable;
using victorios::ipc::readPathFromBuffer;
using victorios::ipc::SharedFrame;
using victorios::ipc::SharedIpcBuffer;

TEST(ObjectTableTest, CreatesEndpointsAndRegistersSharedFramesWithinCapacity)
{
    ObjectTable table;
    EXPECT_EQ(table.endpointCount(), 0U);
    EXPECT_EQ(table.frameCount(), 0U);
    EXPECT_EQ(table.findEndpoint(0ULL), nullptr);
    EXPECT_EQ(table.findEndpoint(99ULL), nullptr);
    EXPECT_EQ(table.findEndpointIndex(0ULL), kMaxEndpoints);
    EXPECT_EQ(table.findEndpointIndex(99ULL), kMaxEndpoints);
    EXPECT_EQ(table.findFrame(0ULL), nullptr);
    EXPECT_EQ(table.findFrame(99ULL), nullptr);

    uint64_t epIds[kMaxEndpoints] { };
    for (size_t i = 0U; i < kMaxEndpoints; ++i) {
        Endpoint* ep = table.createEndpoint(epIds[i]);
        ASSERT_NE(ep, nullptr);
        EXPECT_NE(epIds[i], 0ULL);
        EXPECT_EQ(table.findEndpoint(epIds[i]), ep);
        EXPECT_EQ(table.findEndpointIndex(epIds[i]), i);
    }
    EXPECT_EQ(table.endpointCount(), kMaxEndpoints);

    uint64_t extraEpId = 0ULL;
    EXPECT_EQ(table.createEndpoint(extraEpId), nullptr);

    // Reject null, unaligned, or zero-size frames.
    uint64_t badFrameId = 0ULL;
    EXPECT_FALSE(table.registerFrame(0ULL, 4096ULL, badFrameId));
    EXPECT_FALSE(table.registerFrame(0x1000ULL, 0ULL, badFrameId));
    EXPECT_FALSE(table.registerFrame(0x1001ULL, 4096ULL, badFrameId));

    uint64_t frameIds[kMaxSharedFrames] { };
    for (size_t i = 0U; i < kMaxSharedFrames; ++i) {
        const uint64_t phys = 0x200000ULL + (static_cast<uint64_t>(i) * 4096ULL);
        const bool uncached = (i == 0U);
        ASSERT_TRUE(table.registerFrame(phys, 4096ULL, frameIds[i], uncached));
        const SharedFrame* frame = table.findFrame(frameIds[i]);
        ASSERT_NE(frame, nullptr);
        EXPECT_TRUE(frame->active);
        EXPECT_EQ(frame->cacheDisable, uncached);
        EXPECT_EQ(frame->physicalAddress, phys);
        EXPECT_EQ(frame->sizeBytes, 4096ULL);
    }
    EXPECT_EQ(table.frameCount(), kMaxSharedFrames);
    EXPECT_FALSE(table.registerFrame(0x300000ULL, 4096ULL, badFrameId));
}

TEST(ObjectTableTest, CopiesAndReadsBoundedPathsInsideSharedIpcBuffer)
{
    auto asStd = [](victorios::types::StringView sv) {
        return std::string_view(sv.data(), sv.size());
    };

    SharedIpcBuffer buf { };
    const size_t n1 = copyPathToBuffer(buf, "/etc/motd");
    EXPECT_EQ(n1, 9U);
    EXPECT_EQ(asStd(readPathFromBuffer(buf, n1)), "/etc/motd");
    EXPECT_EQ(asStd(readPathFromBuffer(buf, 4U)), "/etc");
    EXPECT_EQ(asStd(readPathFromBuffer(buf, 512U)), "/etc/motd");

    char longPath[300];
    for (size_t i = 0U; i < sizeof(longPath); ++i)
        longPath[i] = 'a';
    const size_t n2 = copyPathToBuffer(buf, victorios::types::StringView(longPath, sizeof(longPath)));
    EXPECT_EQ(n2, 255U);
    EXPECT_EQ(readPathFromBuffer(buf, n2).size(), 255U);
}
