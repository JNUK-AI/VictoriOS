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
    uint8_t rx[16] {};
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

TEST(LoopbackSocketTest, RejectsInvalidIdsExhaustionAndFaultPaths)
{
    LoopbackSocketTable socks;
    socks.reset();

    uint16_t port = 0U;
    uint32_t ev   = 0U;
    uint8_t buf[16] {};
    const int32_t badIds[] = { -1, static_cast<int32_t>(kMaxLoopbackSockets), 0 };
    for (const int32_t id : badIds) {
        EXPECT_EQ(socks.bind(id, 0U, port), kErrBadCap);
        EXPECT_EQ(socks.listen(id), kErrBadCap);
        EXPECT_EQ(socks.connect(id, 8080U), kErrBadCap);
        EXPECT_EQ(socks.accept(id, port), kErrBadCap);
        EXPECT_EQ(socks.send(id, buf, 4U), kErrBadCap);
        EXPECT_EQ(socks.recv(id, buf, 4U), kErrBadCap);
        EXPECT_EQ(socks.boundPort(id), 0U);
        EXPECT_EQ(socks.pollEvents(id, ev), kErrBadCap);
        socks.close(id);
    }

    // Fill all slots to test kErrMFile and createPair rollback with 1 slot free.
    int32_t ids[kMaxLoopbackSockets] {};
    for (size_t i = 0U; i < kMaxLoopbackSockets; ++i) {
        const int64_t id = socks.create(kAfInet, kSockStream);
        ASSERT_GE(id, 0LL);
        ids[i] = static_cast<int32_t>(id);
    }
    EXPECT_EQ(socks.create(kAfInet, kSockStream), kErrMFile);
    int32_t pairA = -1;
    int32_t pairB = -1;
    EXPECT_EQ(socks.createPair(kAfUnix, kSockStream, pairA, pairB), kErrMFile);
    socks.close(ids[kMaxLoopbackSockets - 1U]);
    EXPECT_EQ(socks.createPair(kAfUnix, kSockStream, pairA, pairB), kErrMFile);
    for (size_t i = 0U; i + 1U < kMaxLoopbackSockets; ++i)
        socks.close(ids[i]);
    EXPECT_EQ(socks.createPair(99, kSockStream, pairA, pairB), kErrInvalidArg);

    // Listen/connect/accept/send/recv error paths.
    const int32_t dgram = static_cast<int32_t>(socks.create(kAfInet, kSockDgram));
    ASSERT_GE(dgram, 0);
    EXPECT_EQ(socks.listen(dgram), kErrInvalidArg);
    ASSERT_EQ(socks.bind(dgram, 9000U, port), 0LL);
    EXPECT_EQ(socks.listen(dgram), kErrInvalidArg);
    EXPECT_EQ(socks.accept(dgram, port), kErrInvalidArg);
    EXPECT_EQ(socks.connect(dgram, 0U), kErrConnRefused);
    EXPECT_EQ(socks.send(dgram, buf, 4U), kErrNotConn);
    EXPECT_EQ(socks.recv(dgram, buf, 4U), kErrNotConn);
    ASSERT_EQ(socks.pollEvents(dgram, ev), 0LL);
    EXPECT_EQ(ev, 0x04U);
    socks.close(dgram);

    const int32_t unbound = static_cast<int32_t>(socks.create(kAfInet, kSockStream));
    EXPECT_EQ(socks.listen(unbound), kErrInvalidArg);
    socks.close(unbound);
}

TEST(LoopbackSocketTest, HandlesBacklogLimitBufferFullWrapAroundAndCloseWithPending)
{
    LoopbackSocketTable socks;
    socks.reset();

    const int32_t srv = static_cast<int32_t>(socks.create(kAfInet, kSockStream));
    uint16_t srvPort  = 0U;
    ASSERT_EQ(socks.bind(srv, 0U, srvPort), 0LL);
    ASSERT_EQ(socks.listen(srv), 0LL);

    uint32_t ev = 0U;
    ASSERT_EQ(socks.pollEvents(srv, ev), 0LL);
    EXPECT_EQ(ev, 0U);

    // Fill backlog completely and confirm 5th client is refused.
    int32_t clients[kMaxSocketBacklog + 1U] {};
    for (size_t i = 0U; i < kMaxSocketBacklog; ++i) {
        clients[i] = static_cast<int32_t>(socks.create(kAfInet, kSockStream));
        ASSERT_GE(clients[i], 0);
        ASSERT_EQ(socks.connect(clients[i], srvPort), 0LL);
    }
    clients[kMaxSocketBacklog] = static_cast<int32_t>(socks.create(kAfInet, kSockStream));
    EXPECT_EQ(socks.connect(clients[kMaxSocketBacklog], srvPort), kErrConnRefused);

    ASSERT_EQ(socks.pollEvents(srv, ev), 0LL);
    EXPECT_EQ(ev, 0x01U);

    // Accept one, then close listener with remaining pending connections queued.
    uint16_t peerPort = 0U;
    const int32_t acc = static_cast<int32_t>(socks.accept(srv, peerPort));
    ASSERT_GE(acc, 0);
    socks.close(srv);

    // Unaccepted queued client must observe EOF/POLLHUP and must not reach a recycled socket slot.
    const int32_t recycled = static_cast<int32_t>(socks.create(kAfInet, kSockStream));
    ASSERT_GE(recycled, 0);
    uint8_t injectByte = 0x5AU;
    EXPECT_EQ(socks.send(clients[1], &injectByte, 1U), kErrNotConn);
    ASSERT_EQ(socks.pollEvents(clients[1], ev), 0LL);
    EXPECT_NE(ev & 0x10U, 0U);
    socks.close(recycled);

    // Send/recv edge cases: zero length, null pointers, full buffer, wrap-around, and closed peer.
    uint8_t zeroByte = 0U;
    EXPECT_EQ(socks.send(clients[0], &zeroByte, 0U), 0LL);
    EXPECT_EQ(socks.send(clients[0], nullptr, 4U), kErrFault);
    EXPECT_EQ(socks.recv(acc, nullptr, 4U), kErrFault);

    uint8_t payload[kSocketBufferBytes] {};
    for (size_t i = 0U; i < sizeof(payload); ++i)
        payload[i] = static_cast<uint8_t>(i & 0xFFU);
    ASSERT_EQ(socks.send(clients[0], payload, sizeof(payload)), static_cast<int64_t>(kSocketBufferBytes));
    EXPECT_EQ(socks.send(clients[0], payload, 1U), kErrAgain);
    ASSERT_EQ(socks.pollEvents(clients[0], ev), 0LL);
    EXPECT_EQ(ev, 0U);

    // Partial drain + send exercises circular wrap-around.
    uint8_t rx[kSocketBufferBytes] {};
    ASSERT_EQ(socks.recv(acc, rx, 100U), 100LL);
    ASSERT_EQ(socks.send(clients[0], payload, 100U), 100LL);
    ASSERT_EQ(socks.recv(acc, rx + 100U, kSocketBufferBytes - 100U), static_cast<int64_t>(kSocketBufferBytes - 100U));
    ASSERT_EQ(socks.recv(acc, rx, 100U), 100LL);

    // Peer close clears peerId and causes kErrNotConn on send.
    socks.close(acc);
    EXPECT_EQ(socks.send(clients[0], payload, 1U), kErrNotConn);
    for (size_t i = 0U; i <= kMaxSocketBacklog; ++i)
        socks.close(clients[i]);
}
