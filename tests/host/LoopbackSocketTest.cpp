#include "victorios/sys/LoopbackSocket.hpp"

#include <cstring>
#include <gtest/gtest.h>

using namespace victorios::abi;
using namespace victorios::sys;

TEST(LoopbackSocketTest, ConnectsAcceptsTransfersAndClosesStreamSockets)
{
    LoopbackSocketTable socks;
    socks.reset();

    EXPECT_EQ(socks.create(99, kSockStream), kErrInvalidArg);
    const int64_t srv = socks.create(kAfInet, kSockStream);
    const int64_t cli = socks.create(kAfInet, kSockStream);
    ASSERT_GE(srv, 0LL);
    ASSERT_GE(cli, 0LL);

    uint16_t port = 0U;
    ASSERT_EQ(socks.bind(static_cast<int32_t>(srv), 0U, port), 0LL);
    EXPECT_GE(port, 49152U);
    EXPECT_EQ(socks.boundPort(static_cast<int32_t>(srv)), port);

    uint16_t dupPort = 0U;
    EXPECT_EQ(socks.bind(static_cast<int32_t>(cli), port, dupPort), kErrAddrInUse);
    EXPECT_EQ(socks.connect(static_cast<int32_t>(cli), port), kErrConnRefused);
    ASSERT_EQ(socks.listen(static_cast<int32_t>(srv)), 0LL);
    EXPECT_EQ(socks.accept(static_cast<int32_t>(srv), dupPort), kErrAgain);

    ASSERT_EQ(socks.connect(static_cast<int32_t>(cli), port), 0LL);
    const int64_t acc = socks.accept(static_cast<int32_t>(srv), dupPort);
    ASSERT_GE(acc, 0LL);
    EXPECT_EQ(dupPort, port);

    const uint8_t tx[] = "ping";
    uint8_t rx[16] { };
    EXPECT_EQ(socks.recv(static_cast<int32_t>(acc), rx, sizeof(rx)), kErrAgain);
    EXPECT_EQ(socks.send(static_cast<int32_t>(cli), tx, sizeof(tx)), static_cast<int64_t>(sizeof(tx)));
    EXPECT_EQ(socks.recv(static_cast<int32_t>(acc), rx, sizeof(rx)), static_cast<int64_t>(sizeof(tx)));
    EXPECT_EQ(std::memcmp(rx, tx, sizeof(tx)), 0);

    socks.close(static_cast<int32_t>(cli));
    EXPECT_EQ(socks.recv(static_cast<int32_t>(acc), rx, sizeof(rx)), 0LL);
    socks.close(static_cast<int32_t>(acc));
    socks.close(static_cast<int32_t>(srv));

    int32_t pairA = -1;
    int32_t pairB = -1;
    ASSERT_EQ(socks.createPair(kAfUnix, kSockStream, pairA, pairB), 0LL);
    uint32_t ev = 0U;
    EXPECT_EQ(socks.pollEvents(-1, ev), kErrBadCap);
    ASSERT_EQ(socks.pollEvents(pairA, ev), 0LL);
    EXPECT_EQ(ev, 0x04U);
    EXPECT_EQ(socks.send(pairA, tx, 2U), 2LL);
    EXPECT_EQ(socks.recv(pairB, rx, 2U), 2LL);
    ASSERT_EQ(socks.pollEvents(pairB, ev), 0LL);
    EXPECT_EQ(ev, 0x04U);
    socks.close(pairA);
    ASSERT_EQ(socks.pollEvents(pairB, ev), 0LL);
    EXPECT_EQ(ev, 0x11U);
    socks.close(pairB);
}
