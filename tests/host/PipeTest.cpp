#include "victorios/fs/Pipe.hpp"

#include <gtest/gtest.h>
#include <vector>

using victorios::abi::kErrBadCap;
using victorios::abi::kErrPipe;
using victorios::fs::kPipeCapacity;
using victorios::fs::PipeBuffer;

TEST(PipeTest, TransfersBytesInFifoOrderWithWrapAroundAndCapLimits)
{
    PipeBuffer pipe;
    EXPECT_FALSE(pipe.isActive());

    const uint8_t sample[4] = { 'p', 'i', 'p', 'e' };
    uint8_t out[4] { };
    EXPECT_EQ(pipe.write(sample), kErrBadCap);
    EXPECT_EQ(pipe.read(out), kErrBadCap);

    pipe.openPair();
    EXPECT_TRUE(pipe.isActive());
    EXPECT_EQ(pipe.readerCount(), 1U);
    EXPECT_EQ(pipe.writerCount(), 1U);
    EXPECT_EQ(pipe.read(out), 0LL);

    // Fill 3000 bytes, drain 2000, then write 2500 more to wrap across kPipeCapacity.
    std::vector<uint8_t> firstWrite(3000U, 0x41U);
    EXPECT_EQ(pipe.write(firstWrite), 3000LL);
    EXPECT_EQ(pipe.available(), 3000U);

    std::vector<uint8_t> drain(2000U, 0U);
    EXPECT_EQ(pipe.read(drain), 2000LL);
    EXPECT_EQ(drain[0], 0x41U);
    EXPECT_EQ(pipe.available(), 1000U);

    std::vector<uint8_t> secondWrite(2500U, 0x5AU);
    EXPECT_EQ(pipe.write(secondWrite), 2500LL);
    EXPECT_EQ(pipe.available(), 3500U);

    std::vector<uint8_t> overfill(1000U, 0x7FU);
    EXPECT_EQ(pipe.write(overfill), static_cast<int64_t>(kPipeCapacity - 3500U));
    EXPECT_EQ(pipe.available(), kPipeCapacity);

    std::vector<uint8_t> verifyFirst(1000U, 0U);
    EXPECT_EQ(pipe.read(verifyFirst), 1000LL);
    EXPECT_EQ(verifyFirst[999], 0x41U);

    std::vector<uint8_t> verifySecond(2500U, 0U);
    EXPECT_EQ(pipe.read(verifySecond), 2500LL);
    EXPECT_EQ(verifySecond[0], 0x5AU);
}

TEST(PipeTest, HandlesRefcountsEofOnWriterCloseAndEpipeOnReaderClose)
{
    PipeBuffer pipe;
    pipe.openPair();
    pipe.addReader();
    pipe.addWriter();
    EXPECT_EQ(pipe.readerCount(), 2U);
    EXPECT_EQ(pipe.writerCount(), 2U);

    const uint8_t msg[3] = { 'o', 'k', '!' };
    EXPECT_EQ(pipe.write(victorios::types::Span<const uint8_t>(msg, 0U)), 0LL);
    EXPECT_EQ(pipe.write(msg), 3LL);

    pipe.closeWriter();
    EXPECT_EQ(pipe.writerCount(), 1U);
    pipe.closeWriter();
    EXPECT_EQ(pipe.writerCount(), 0U);
    EXPECT_TRUE(pipe.isActive());

    uint8_t out[8] { };
    EXPECT_EQ(pipe.peek(victorios::types::Span<uint8_t>(out, 2U)), 2LL);
    EXPECT_EQ(out[0], 'o');
    EXPECT_EQ(out[1], 'k');
    EXPECT_EQ(pipe.available(), 3U);
    EXPECT_EQ(pipe.read(out), 3LL);
    EXPECT_EQ(pipe.peek(out), 0LL);
    EXPECT_EQ(pipe.read(out), 0LL); // EOF after last writer closed and buffer drained.

    pipe.closeReader();
    pipe.closeReader();
    EXPECT_FALSE(pipe.isActive());
    EXPECT_EQ(pipe.peek(out), kErrBadCap);

    // Open fresh pipe and verify write fails with -EPIPE after last reader closes.
    pipe.openPair();
    pipe.closeReader();
    EXPECT_TRUE(pipe.isActive());
    EXPECT_EQ(pipe.write(msg), kErrPipe);
    pipe.closeWriter();
    EXPECT_FALSE(pipe.isActive());
}
