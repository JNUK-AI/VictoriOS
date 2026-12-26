#include "victorios/net/NetStack.hpp"

#include <cstring>
#include <deque>
#include <gtest/gtest.h>
#include <vector>

namespace {

using namespace victorios::net;

struct MockWireNic {
    uint8_t mac[6] { 0x52U, 0x54U, 0x00U, 0x12U, 0x34U, 0x56U };
    bool initialized { true };
    std::deque<std::vector<uint8_t>> rxQueue {};
    MockWireNic* peer { nullptr };

    bool transmitFrame(victorios::types::Span<const uint8_t> frame) noexcept
    {
        if (!initialized || peer == nullptr)
            return false;
        peer->rxQueue.emplace_back(frame.begin(), frame.end());
        return true;
    }

    bool receiveFrame(victorios::types::Span<uint8_t> outFrame, size_t& outLen) noexcept
    {
        outLen = 0U;
        if (!initialized || rxQueue.empty())
            return false;
        const auto& pkt = rxQueue.front();
        const size_t n  = pkt.size() < outFrame.size() ? pkt.size() : outFrame.size();
        for (size_t i = 0U; i < n; ++i)
            outFrame[i] = pkt[i];
        outLen = n;
        rxQueue.pop_front();
        return true;
    }

    const uint8_t* macAddress() const noexcept
    {
        return mac;
    }
    bool isInitialized() const noexcept
    {
        return initialized;
    }
};

static_assert(NetFrameDevice<MockWireNic>);

NetEndpointAddr makeInetAddr(uint32_t ip, uint16_t port)
{
    NetEndpointAddr a {};
    a.family = static_cast<uint16_t>(kAfInet);
    a.ipv4   = ip;
    a.port   = port;
    return a;
}

NetEndpointAddr makeUnixAddr(const char* path)
{
    NetEndpointAddr a {};
    a.family         = static_cast<uint16_t>(kAfUnix);
    const size_t len = std::strlen(path);
    a.pathLen        = static_cast<uint32_t>(len);
    std::memcpy(a.unixPath, path, len + 1U);
    return a;
}

} // namespace

TEST(NetStackTest, HandlesLoopbackTcpUdpUnixAndSocketOptions)
{
    NetStack stack;
    NullFrameDevice nullDev;

    // Loopback TCP bind/listen/connect/accept/send/recv/shutdown
    const int64_t srvRaw = stack.create(kAfInet, kSockStream);
    const int64_t cliRaw = stack.create(kAfInet, kSockStream);
    ASSERT_GE(srvRaw, 0LL);
    ASSERT_GE(cliRaw, 0LL);
    const int32_t srv = static_cast<int32_t>(srvRaw);
    const int32_t cli = static_cast<int32_t>(cliRaw);

    NetEndpointAddr bound {};
    ASSERT_EQ(stack.bind(srv, makeInetAddr(kLoopbackIp, 8080U), bound), 0LL);
    EXPECT_EQ(bound.port, 8080U);
    EXPECT_EQ(stack.bind(cli, makeInetAddr(kLoopbackIp, 8080U), bound), victorios::abi::kErrAddrInUse);
    ASSERT_EQ(stack.listen(srv), 0LL);

    NetEndpointAddr peer {};
    EXPECT_EQ(stack.accept(srv, peer), victorios::abi::kErrAgain);
    ASSERT_EQ(stack.connect(nullDev, cli, makeInetAddr(kLoopbackIp, 8080U), 0ULL), 0LL);

    const int64_t accRaw = stack.accept(srv, peer);
    ASSERT_GE(accRaw, 0LL);
    const int32_t acc = static_cast<int32_t>(accRaw);
    EXPECT_EQ(peer.ipv4, kLoopbackIp);

    NetEndpointAddr localInfo {};
    ASSERT_EQ(stack.getSockName(cli, localInfo), 0LL);
    EXPECT_EQ(localInfo.ipv4, kLoopbackIp);
    EXPECT_NE(localInfo.port, 0U);
    ASSERT_EQ(stack.getPeerName(cli, peer), 0LL);
    EXPECT_EQ(peer.port, 8080U);

    const uint8_t msg[4] = { 'p', 'i', 'n', 'g' };
    ASSERT_EQ(stack.sendTo(nullDev, cli, msg, nullptr), 4LL);
    uint8_t rx[16] {};
    ASSERT_EQ(stack.recvFrom(acc, victorios::types::Span<uint8_t>(rx, sizeof(rx)), nullptr), 4LL);
    EXPECT_EQ(std::memcmp(rx, msg, 4U), 0);

    uint32_t ev = 0U;
    ASSERT_EQ(stack.pollEvents(acc, ev), 0LL);
    EXPECT_NE(ev & 0x04U, 0U);

    // Refcount prevents premature close until final release.
    ASSERT_EQ(stack.addRef(cli), 0LL);
    stack.release(nullDev, cli);
    ASSERT_EQ(stack.sendTo(nullDev, cli, msg, nullptr), 4LL);
    ASSERT_EQ(stack.shutdown(nullDev, cli, kShutWr), 0LL);
    EXPECT_EQ(stack.sendTo(nullDev, cli, msg, nullptr), victorios::abi::kErrPipe);

    // Drain then hit EOF.
    ASSERT_EQ(stack.recvFrom(acc, victorios::types::Span<uint8_t>(rx, sizeof(rx)), nullptr), 4LL);
    EXPECT_EQ(stack.recvFrom(acc, victorios::types::Span<uint8_t>(rx, sizeof(rx)), nullptr), 0LL);

    // Socket options.
    int32_t optVal = 0;
    ASSERT_EQ(stack.setSockOpt(srv, kSolSocket, kSoReuseAddr, 1), 0LL);
    ASSERT_EQ(stack.getSockOpt(srv, kSolSocket, kSoReuseAddr, optVal), 0LL);
    EXPECT_EQ(optVal, 1);
    ASSERT_EQ(stack.getSockOpt(srv, kSolSocket, kSoAcceptConn, optVal), 0LL);
    EXPECT_EQ(optVal, 1);
    ASSERT_EQ(stack.getSockOpt(srv, kSolSocket, kSoDomain, optVal), 0LL);
    EXPECT_EQ(optVal, kAfInet);
    ASSERT_EQ(stack.getSockOpt(srv, kSolSocket, kSoType, optVal), 0LL);
    EXPECT_EQ(optVal, kSockStream);
    EXPECT_EQ(stack.getSockOpt(srv, 99, kSoType, optVal), victorios::abi::kErrNoProtoOpt);

    stack.release(nullDev, cli);
    stack.release(nullDev, acc);
    stack.release(nullDev, srv);

    // AF_UNIX bind + socketpair + UDP sendto/recvfrom with source address.
    int32_t uA = -1;
    int32_t uB = -1;
    ASSERT_EQ(stack.createPair(kAfUnix, kSockStream, uA, uB), 0LL);
    ASSERT_EQ(stack.sendTo(nullDev, uA, msg, nullptr), 4LL);
    ASSERT_EQ(stack.recvFrom(uB, victorios::types::Span<uint8_t>(rx, sizeof(rx)), nullptr), 4LL);
    stack.release(nullDev, uA);
    stack.release(nullDev, uB);

    const int32_t udpSrv = static_cast<int32_t>(stack.create(kAfInet, kSockDgram));
    const int32_t udpCli = static_cast<int32_t>(stack.create(kAfInet, kSockDgram));
    ASSERT_EQ(stack.bind(udpSrv, makeInetAddr(0U, 5353U), bound), 0LL);
    const NetEndpointAddr dst = makeInetAddr(kLoopbackIp, 5353U);
    ASSERT_EQ(stack.sendTo(nullDev, udpCli, msg, &dst), 4LL);
    NetEndpointAddr srcOut {};
    ASSERT_EQ(stack.recvFrom(udpSrv, victorios::types::Span<uint8_t>(rx, sizeof(rx)), &srcOut), 4LL);
    EXPECT_EQ(srcOut.ipv4, kLoopbackIp);
    EXPECT_NE(srcOut.port, 0U);
    stack.release(nullDev, udpSrv);
    stack.release(nullDev, udpCli);

    const int32_t unixSock = static_cast<int32_t>(stack.create(kAfUnix, kSockDgram));
    ASSERT_EQ(stack.bind(unixSock, makeUnixAddr("/tmp/s.sock"), bound), 0LL);
    EXPECT_EQ(stack.bind(unixSock, makeUnixAddr("/tmp/s.sock"), bound), 0LL);
    stack.release(nullDev, unixSock);
}

TEST(NetStackTest, ExchangesArpIcmpUdpAndTcpAcrossTwoSimulatedNics)
{
    NetStack client;
    NetStack gateway;
    gateway.configureIpv4(kDefaultGatewayIp, kDefaultNetmask, kDefaultGatewayIp);

    MockWireNic clientNic;
    clientNic.mac[5] = 0x56U;
    MockWireNic gwNic;
    gwNic.mac[5]   = 0x02U;
    clientNic.peer = &gwNic;
    gwNic.peer     = &clientNic;

    // 1. Ping queues IP packet, sends ARP request, gateway replies, client flushes ping, gateway replies.
    ASSERT_TRUE(client.sendPing(clientNic, kDefaultGatewayIp, 0x0102U, 1U));
    gateway.pollRx(gwNic, 1ULL); // receives ARP request, sends ARP reply
    client.pollRx(clientNic, 2ULL); // learns ARP, flushes queued ICMP Echo Request
    gateway.pollRx(gwNic, 3ULL); // receives ICMP Echo Request, sends Echo Reply
    client.pollRx(clientNic, 4ULL); // receives ICMP Echo Reply
    EXPECT_TRUE(client.hasArpEntry(kDefaultGatewayIp));
    EXPECT_TRUE(client.hasPingReply(0x0102U, 1U));

    // 2. Remote UDP sendto/recvfrom across wire.
    const int32_t gwUdp = static_cast<int32_t>(gateway.create(kAfInet, kSockDgram));
    NetEndpointAddr gwBound {};
    ASSERT_EQ(gateway.bind(gwUdp, makeInetAddr(kDefaultGatewayIp, 53U), gwBound), 0LL);

    const int32_t cliUdp        = static_cast<int32_t>(client.create(kAfInet, kSockDgram));
    const NetEndpointAddr gwDst = makeInetAddr(kDefaultGatewayIp, 53U);
    const uint8_t dnsQuery[4]   = { 0xABU, 0xCDU, 0x01U, 0x00U };
    ASSERT_EQ(client.sendTo(clientNic, cliUdp, dnsQuery, &gwDst), 4LL);
    gateway.pollRx(gwNic, 5ULL);

    uint8_t udpRx[64] {};
    NetEndpointAddr udpSrc {};
    ASSERT_EQ(gateway.recvFrom(gwUdp, victorios::types::Span<uint8_t>(udpRx, sizeof(udpRx)), &udpSrc), 4LL);
    EXPECT_EQ(udpSrc.ipv4, kDefaultLocalIp);
    EXPECT_EQ(std::memcmp(udpRx, dnsQuery, 4U), 0);

    const uint8_t dnsReply[4] = { 0xABU, 0xCDU, 0x81U, 0x80U };
    ASSERT_EQ(gateway.sendTo(gwNic, gwUdp, dnsReply, &udpSrc), 4LL);
    client.pollRx(clientNic, 6ULL);
    ASSERT_EQ(client.recvFrom(cliUdp, victorios::types::Span<uint8_t>(udpRx, sizeof(udpRx)), &udpSrc), 4LL);
    EXPECT_EQ(udpSrc.ipv4, kDefaultGatewayIp);
    EXPECT_EQ(udpSrc.port, 53U);

    // 3. Remote TCP 3-way handshake, data transfer, FIN, and RST error handling.
    const int32_t tcpCli            = static_cast<int32_t>(client.create(kAfInet, kSockStream));
    const NetEndpointAddr remoteTcp = makeInetAddr(0x08080808U, 80U);
    EXPECT_EQ(client.connect(clientNic, tcpCli, remoteTcp, 10ULL), victorios::abi::kErrInProgress);
    ASSERT_EQ(gwNic.rxQueue.size(), 1U);

    // Verify SYN segment arrived at gateway wire and craft SYN+ACK back.
    EthernetView synEth {};
    Ipv4View synIp {};
    TcpView synTcp {};
    const auto synFrame = gwNic.rxQueue.front();
    gwNic.rxQueue.pop_front();
    ASSERT_TRUE(parseEthernet(synFrame, synEth));
    ASSERT_TRUE(parseIpv4(synEth.payload, synIp));
    ASSERT_TRUE(parseTcp(synIp.srcIp, synIp.dstIp, synIp.payload, synTcp));
    EXPECT_EQ(synTcp.flags, kTcpFlagSyn);
    EXPECT_EQ(synTcp.dstPort, 80U);

    uint8_t tcpSeg[128] {};
    size_t segLen = encodeTcp({ 0x08080808U, kDefaultLocalIp, 80U, synTcp.srcPort, 0x50000000U, synTcp.seqNum + 1U,
                                  kTcpFlagSyn | kTcpFlagAck, 8192U },
        {}, tcpSeg);
    uint8_t ipPkt[160] {};
    size_t ipLen = encodeIpv4({ 0x08080808U, kDefaultLocalIp, kIpProtoTcp, 1U },
        victorios::types::Span<const uint8_t>(tcpSeg, segLen), ipPkt);
    uint8_t ethFrame[200] {};
    size_t ethLen = encodeEthernet(
        clientNic.mac, gwNic.mac, kEthTypeIpv4, victorios::types::Span<const uint8_t>(ipPkt, ipLen), ethFrame);
    clientNic.rxQueue.emplace_back(ethFrame, ethFrame + ethLen);

    client.pollRx(clientNic, 11ULL);
    uint32_t pollEv = 0U;
    ASSERT_EQ(client.pollEvents(tcpCli, pollEv), 0LL);
    EXPECT_NE(pollEv & 0x04U, 0U);
    ASSERT_EQ(gwNic.rxQueue.size(), 1U); // ACK emitted
    gwNic.rxQueue.pop_front();

    // Send data and receive data + FIN.
    const uint8_t httpGet[4] = { 'G', 'E', 'T', '\n' };
    ASSERT_EQ(client.sendTo(clientNic, tcpCli, httpGet, nullptr), 4LL);
    ASSERT_EQ(gwNic.rxQueue.size(), 1U);
    gwNic.rxQueue.pop_front();

    const uint8_t httpResp[3] = { 'O', 'K', '\n' };
    segLen = encodeTcp({ 0x08080808U, kDefaultLocalIp, 80U, synTcp.srcPort, 0x50000001U, synTcp.seqNum + 5U,
                           kTcpFlagPsh | kTcpFlagAck | kTcpFlagFin, 8192U },
        httpResp, tcpSeg);
    ipLen  = encodeIpv4({ 0x08080808U, kDefaultLocalIp, kIpProtoTcp, 2U },
        victorios::types::Span<const uint8_t>(tcpSeg, segLen), ipPkt);
    ethLen = encodeEthernet(
        clientNic.mac, gwNic.mac, kEthTypeIpv4, victorios::types::Span<const uint8_t>(ipPkt, ipLen), ethFrame);
    clientNic.rxQueue.emplace_back(ethFrame, ethFrame + ethLen);

    client.pollRx(clientNic, 12ULL);
    uint8_t httpRx[16] {};
    ASSERT_EQ(client.recvFrom(tcpCli, victorios::types::Span<uint8_t>(httpRx, sizeof(httpRx)), nullptr), 3LL);
    EXPECT_EQ(std::memcmp(httpRx, httpResp, 3U), 0);
    EXPECT_EQ(client.recvFrom(tcpCli, victorios::types::Span<uint8_t>(httpRx, sizeof(httpRx)), nullptr), 0LL);

    client.release(clientNic, tcpCli);
    client.release(clientNic, cliUdp);
    gateway.release(gwNic, gwUdp);

    // Without initialized NIC, remote connect returns ENETUNREACH.
    NullFrameDevice noNic;
    EXPECT_FALSE(noNic.transmitFrame(httpGet));
    size_t dummyLen = 99U;
    EXPECT_FALSE(noNic.receiveFrame(victorios::types::Span<uint8_t>(httpRx, sizeof(httpRx)), dummyLen));
    EXPECT_EQ(dummyLen, 0U);
    EXPECT_EQ(noNic.macAddress()[0], 0U);
    EXPECT_FALSE(noNic.isInitialized());
    EXPECT_FALSE(client.sendArpRequest(noNic, kDefaultGatewayIp));
    EXPECT_FALSE(client.sendPing(noNic, kDefaultGatewayIp, 1U, 1U));

    const int32_t unreach = static_cast<int32_t>(client.create(kAfInet, kSockStream));
    EXPECT_EQ(client.connect(noNic, unreach, remoteTcp, 20ULL), victorios::abi::kErrNetUnreach);
    client.release(noNic, unreach);
}

TEST(NetStackTest, ExercisesErrorPathsOptionsSynTimeoutAndResetHandling)
{
    NetStack stack;
    MockWireNic nic;
    MockWireNic peer;
    peer.mac[5] = 0x77U;
    nic.peer    = &peer;
    peer.peer   = &nic;

    // Invalid create / bind / listen / accept / connect / send / recv / opt inputs
    EXPECT_EQ(stack.create(99, kSockStream), victorios::abi::kErrAfNoSupport);
    EXPECT_EQ(stack.create(kAfInet, 99), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(stack.addRef(-1), victorios::abi::kErrBadCap);

    const int32_t s = static_cast<int32_t>(stack.create(kAfInet, kSockStream));
    NetEndpointAddr bound {};
    EXPECT_EQ(stack.bind(-1, makeInetAddr(kLoopbackIp, 1000U), bound), victorios::abi::kErrBadCap);
    EXPECT_EQ(stack.bind(s, makeUnixAddr("/tmp/x"), bound), victorios::abi::kErrAfNoSupport);
    EXPECT_EQ(stack.bind(s, makeInetAddr(0x01020304U, 1000U), bound), victorios::abi::kErrAddrNotAvail);
    EXPECT_EQ(stack.bind(s, makeInetAddr(0U, 0U), bound), 0LL);
    EXPECT_NE(bound.port, 0U);

    EXPECT_EQ(stack.listen(-1), victorios::abi::kErrBadCap);
    EXPECT_EQ(stack.accept(-1, bound), victorios::abi::kErrBadCap);
    EXPECT_EQ(stack.accept(s, bound), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(stack.connect(nic, -1, makeInetAddr(kLoopbackIp, 99U), 0ULL), victorios::abi::kErrBadCap);
    EXPECT_EQ(stack.connect(nic, s, makeUnixAddr("/tmp/x"), 0ULL), victorios::abi::kErrAfNoSupport);
    EXPECT_EQ(stack.connect(nic, s, makeInetAddr(kLoopbackIp, 9999U), 0ULL), victorios::abi::kErrConnRefused);
    EXPECT_EQ(stack.connect(nic, s, makeInetAddr(kLoopbackIp, 0U), 0ULL), victorios::abi::kErrConnRefused);

    uint8_t buf[8] {};
    EXPECT_EQ(stack.sendTo(nic, -1, buf, nullptr), victorios::abi::kErrBadCap);
    EXPECT_EQ(stack.sendTo(nic, s, buf, nullptr), victorios::abi::kErrNotConn);
    EXPECT_EQ(
        stack.recvFrom(-1, victorios::types::Span<uint8_t>(buf, sizeof(buf)), nullptr), victorios::abi::kErrBadCap);
    EXPECT_EQ(
        stack.recvFrom(s, victorios::types::Span<uint8_t>(buf, sizeof(buf)), nullptr), victorios::abi::kErrNotConn);
    EXPECT_EQ(stack.shutdown(nic, s, 99), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(stack.shutdown(nic, -1, kShutRdWr), victorios::abi::kErrBadCap);
    EXPECT_EQ(stack.shutdown(nic, s, kShutRdWr), 0LL);
    EXPECT_EQ(stack.recvFrom(s, victorios::types::Span<uint8_t>(buf, sizeof(buf)), nullptr), 0LL);

    uint32_t ev = 0U;
    EXPECT_EQ(stack.pollEvents(-1, ev), victorios::abi::kErrBadCap);
    EXPECT_EQ(stack.getSockName(-1, bound), victorios::abi::kErrBadCap);
    EXPECT_EQ(stack.getPeerName(-1, bound), victorios::abi::kErrBadCap);
    EXPECT_EQ(stack.getPeerName(s, bound), victorios::abi::kErrNotConn);

    int32_t opt = 0;
    EXPECT_EQ(stack.setSockOpt(s, kSolSocket, kSoBroadcast, 1), 0LL);
    EXPECT_EQ(stack.getSockOpt(s, kSolSocket, kSoBroadcast, opt), 0LL);
    EXPECT_EQ(opt, 1);
    EXPECT_EQ(stack.setSockOpt(s, kSolSocket, kSoKeepAlive, 1), 0LL);
    EXPECT_EQ(stack.getSockOpt(s, kSolSocket, kSoKeepAlive, opt), 0LL);
    EXPECT_EQ(opt, 1);
    EXPECT_EQ(stack.setSockOpt(s, kSolSocket, kSoSndBuf, 4096), 0LL);
    EXPECT_EQ(stack.getSockOpt(s, kSolSocket, kSoSndBuf, opt), 0LL);
    EXPECT_EQ(stack.getSockOpt(s, kSolSocket, kSoProtocol, opt), 0LL);
    EXPECT_EQ(stack.getSockOpt(s, kSolSocket, kSoError, opt), 0LL);
    EXPECT_EQ(stack.getSockOpt(s, kSolSocket, 999, opt), victorios::abi::kErrNoProtoOpt);
    EXPECT_EQ(stack.setSockOpt(s, kSolSocket, 999, 1), victorios::abi::kErrNoProtoOpt);
    EXPECT_EQ(stack.setSockOpt(s, 99, kSoReuseAddr, 1), victorios::abi::kErrNoProtoOpt);
    stack.release(nic, s);

    // Datagram error and peek paths
    const int32_t d = static_cast<int32_t>(stack.create(kAfInet, kSockDgram));
    EXPECT_EQ(stack.listen(d), victorios::abi::kErrOpNotSupp);
    EXPECT_EQ(stack.accept(d, bound), victorios::abi::kErrOpNotSupp);
    EXPECT_EQ(stack.sendTo(nic, d, buf, nullptr), victorios::abi::kErrDestAddrReq);
    const NetEndpointAddr uDst = makeUnixAddr("/tmp/u");
    EXPECT_EQ(stack.sendTo(nic, d, buf, &uDst), victorios::abi::kErrAfNoSupport);
    const std::vector<uint8_t> bigDgram(kMaxDgramBytes + 1U, 0x55U);
    const NetEndpointAddr loDst = makeInetAddr(kLoopbackIp, 7777U);
    EXPECT_EQ(stack.sendTo(nic, d, bigDgram, &loDst), victorios::abi::kErrMsgSize);
    EXPECT_EQ(stack.bind(d, makeInetAddr(kLoopbackIp, 7777U), bound), 0LL);
    EXPECT_EQ(stack.connect(nic, d, loDst, 0ULL), 0LL);
    const uint8_t hi[2] = { 'h', 'i' };
    EXPECT_EQ(stack.sendTo(nic, d, victorios::types::Span<const uint8_t>(hi, 2U), nullptr), 2LL);
    EXPECT_EQ(stack.recvFrom(d, victorios::types::Span<uint8_t>(buf, sizeof(buf)), nullptr, true), 2LL);
    EXPECT_EQ(stack.recvFrom(d, victorios::types::Span<uint8_t>(buf, sizeof(buf)), nullptr, false), 2LL);
    EXPECT_EQ(stack.pollEvents(d, ev), 0LL);
    stack.release(nic, d);

    // Resolve gateway ARP and exercise incoming ICMP Echo Request reply
    NetStack gw;
    gw.configureIpv4(kDefaultGatewayIp, kDefaultNetmask, kDefaultGatewayIp);
    ASSERT_TRUE(stack.sendArpRequest(nic, kDefaultGatewayIp));
    gw.pollRx(peer, 1ULL);
    stack.pollRx(nic, 2ULL);
    ASSERT_TRUE(stack.hasArpEntry(kDefaultGatewayIp));
    ASSERT_TRUE(gw.sendPing(peer, kDefaultLocalIp, 0x55U, 1U));
    stack.pollRx(nic, 3ULL);
    gw.pollRx(peer, 4ULL);
    EXPECT_TRUE(gw.hasPingReply(0x55U, 1U));

    // SYN retransmission, timeout, and RST on SynSent -> ECONNREFUSED
    const int32_t t1             = static_cast<int32_t>(stack.create(kAfInet, kSockStream));
    const NetEndpointAddr remote = makeInetAddr(0x08080808U, 443U);
    EXPECT_EQ(stack.connect(nic, t1, remote, 0ULL), victorios::abi::kErrInProgress);
    EXPECT_EQ(stack.connect(nic, t1, remote, 1ULL), victorios::abi::kErrAlready);
    EXPECT_EQ(stack.sendTo(nic, t1, buf, nullptr), victorios::abi::kErrAgain);
    peer.rxQueue.clear();
    // Advance ticks past 4 intervals (0->50->100->150->200) -> ETIMEDOUT
    stack.pollRx(nic, 50ULL);
    stack.pollRx(nic, 100ULL);
    stack.pollRx(nic, 150ULL);
    stack.pollRx(nic, 200ULL);
    EXPECT_EQ(stack.getSockOpt(t1, kSolSocket, kSoError, opt), 0LL);
    EXPECT_EQ(opt, 110);
    stack.release(nic, t1);
    peer.rxQueue.clear();

    // RST during SynSent sets ECONNREFUSED (111)
    const int32_t t2 = static_cast<int32_t>(stack.create(kAfInet, kSockStream));
    EXPECT_EQ(stack.connect(nic, t2, remote, 10ULL), victorios::abi::kErrInProgress);
    ASSERT_FALSE(peer.rxQueue.empty());
    EthernetView synEth {};
    Ipv4View synIp {};
    TcpView synTcp {};
    ASSERT_TRUE(parseEthernet(peer.rxQueue.front(), synEth));
    ASSERT_TRUE(parseIpv4(synEth.payload, synIp));
    ASSERT_TRUE(parseTcp(synIp.srcIp, synIp.dstIp, synIp.payload, synTcp));
    peer.rxQueue.clear();

    uint8_t rstSeg[64] {};
    const size_t rstLen = encodeTcp(
        { 0x08080808U, kDefaultLocalIp, 443U, synTcp.srcPort, 0U, synTcp.seqNum + 1U, kTcpFlagRst | kTcpFlagAck, 0U },
        {}, rstSeg);
    uint8_t ipPkt[128] {};
    const size_t ipLen = encodeIpv4({ 0x08080808U, kDefaultLocalIp, kIpProtoTcp, 1U },
        victorios::types::Span<const uint8_t>(rstSeg, rstLen), ipPkt);
    uint8_t ethFrame[160] {};
    const size_t ethLen = encodeEthernet(
        nic.mac, peer.mac, kEthTypeIpv4, victorios::types::Span<const uint8_t>(ipPkt, ipLen), ethFrame);
    nic.rxQueue.emplace_back(ethFrame, ethFrame + ethLen);
    stack.pollRx(nic, 11ULL);
    EXPECT_EQ(stack.pollEvents(t2, ev), 0LL);
    EXPECT_NE(ev & 0x08U, 0U);
    EXPECT_EQ(stack.recvFrom(t2, victorios::types::Span<uint8_t>(buf, sizeof(buf)), nullptr), -111LL);
    stack.release(nic, t2);

    // Explicit reset clears ARP, ping state, sockets, and restores defaults.
    stack.configureIpv4(0x0A000299U, kDefaultNetmask, kDefaultGatewayIp);
    stack.reset();
    EXPECT_TRUE(stack.isLocalIpv4(kDefaultLocalIp));
    EXPECT_FALSE(stack.hasArpEntry(kDefaultGatewayIp));
    EXPECT_FALSE(stack.hasPingReply(0x55U, 1U));
}

TEST(NetStackTest, SupportsRawIcmpSocketsRemotePassiveTcpAndExtendedOptions)
{
    NetStack client;
    NetStack gateway;
    gateway.configureIpv4(kDefaultGatewayIp, kDefaultNetmask, kDefaultGatewayIp);

    MockWireNic cliNic;
    cliNic.mac[5] = 0x56U;
    MockWireNic gwNic;
    gwNic.mac[5] = 0x02U;
    cliNic.peer  = &gwNic;
    gwNic.peer   = &cliNic;

    // Seed ARP on both sides cleanly.
    ASSERT_TRUE(client.sendArpRequest(cliNic, kDefaultGatewayIp));
    gateway.pollRx(gwNic, 1ULL);
    client.pollRx(cliNic, 2ULL);
    ASSERT_TRUE(client.hasArpEntry(kDefaultGatewayIp));

    // Extended socket options: SO_RCVTIMEO, SO_SNDTIMEO, IP_TTL, TCP_NODELAY.
    EXPECT_EQ(client.create(kAfUnix, kSockRaw, kIpProtoIcmp), victorios::abi::kErrProtoNoSupport);
    EXPECT_EQ(client.create(kAfInet, kSockRaw, kIpProtoTcp), victorios::abi::kErrProtoNoSupport);
    const int32_t rawSock = static_cast<int32_t>(client.create(kAfInet, kSockRaw, kIpProtoIcmp));
    ASSERT_GE(rawSock, 0);

    int32_t val = 0;
    ASSERT_EQ(client.setSockOpt(rawSock, kSolSocket, kSoRcvTimeoNew, 1500), 0LL);
    ASSERT_EQ(client.getSockOpt(rawSock, kSolSocket, kSoRcvTimeoOld, val), 0LL);
    EXPECT_EQ(val, 1500);
    EXPECT_EQ(client.getRcvTimeoutMs(rawSock), 1500U);
    EXPECT_EQ(client.getRcvTimeoutMs(-1), 0U);
    EXPECT_EQ(client.getRcvTimeoutMs(999), 0U);
    ASSERT_EQ(client.setSockOpt(rawSock, kSolSocket, kSoSndTimeoOld, 2500), 0LL);
    ASSERT_EQ(client.getSockOpt(rawSock, kSolSocket, kSoSndTimeoNew, val), 0LL);
    EXPECT_EQ(val, 2500);
    EXPECT_EQ(client.setSockOpt(rawSock, kSolSocket, kSoRcvTimeoNew, -1), victorios::abi::kErrInvalidArg);
    ASSERT_EQ(client.setSockOpt(rawSock, kIpProtoIp, kIpTtl, 32), 0LL);
    ASSERT_EQ(client.getSockOpt(rawSock, kIpProtoIp, kIpTtl, val), 0LL);
    EXPECT_EQ(val, 32);
    EXPECT_EQ(client.setSockOpt(rawSock, kIpProtoIp, kIpTtl, 0), victorios::abi::kErrInvalidArg);
    ASSERT_EQ(client.setSockOpt(rawSock, kIpProtoTcp, kTcpNoDelay, 1), 0LL);
    ASSERT_EQ(client.getSockOpt(rawSock, kIpProtoTcp, kTcpNoDelay, val), 0LL);
    EXPECT_EQ(val, 1);

    NetEndpointAddr boundRaw {};
    ASSERT_EQ(client.bind(rawSock, makeInetAddr(kLoopbackIp, 999U), boundRaw), 0LL);
    EXPECT_EQ(boundRaw.port, 0U);

    // Raw ICMP echo over loopback AND over simulated e1000 wire to gateway.
    const uint8_t echoPayload[4] = { 'p', 'i', 'n', 'g' };
    uint8_t icmpPkt[16] {};
    const size_t icmpLen          = encodeIcmpEcho(kIcmpTypeEchoRequest, 0x1234U, 1U, echoPayload, icmpPkt);
    const NetEndpointAddr loopDst = makeInetAddr(kLoopbackIp, 0U);
    ASSERT_EQ(client.sendTo(cliNic, rawSock, victorios::types::Span<const uint8_t>(icmpPkt, icmpLen), &loopDst),
        static_cast<int64_t>(icmpLen));

    uint8_t rxFrame[128] {};
    NetEndpointAddr rxSrc {};
    const int64_t loopRxLen
        = client.recvFrom(rawSock, victorios::types::Span<uint8_t>(rxFrame, sizeof(rxFrame)), &rxSrc);
    ASSERT_GE(loopRxLen, 32LL);
    Ipv4View loopIp {};
    ASSERT_TRUE(parseIpv4(victorios::types::Span<const uint8_t>(rxFrame, static_cast<size_t>(loopRxLen)), loopIp));
    EXPECT_EQ(loopIp.protocol, kIpProtoIcmp);
    EXPECT_EQ(loopIp.srcIp, kLoopbackIp);
    IcmpEchoView loopIcmp {};
    ASSERT_TRUE(parseIcmpEcho(loopIp.payload, loopIcmp));
    EXPECT_EQ(loopIcmp.type, kIcmpTypeEchoReply);
    EXPECT_EQ(loopIcmp.identifier, 0x1234U);

    // Wire raw ICMP ping to gateway 10.0.2.2.
    const NetEndpointAddr gwDst = makeInetAddr(kDefaultGatewayIp, 0U);
    ASSERT_EQ(client.connect(cliNic, rawSock, gwDst, 3ULL), 0LL);
    ASSERT_EQ(client.sendTo(cliNic, rawSock, victorios::types::Span<const uint8_t>(icmpPkt, icmpLen), nullptr),
        static_cast<int64_t>(icmpLen));
    gateway.pollRx(gwNic, 4ULL);
    client.pollRx(cliNic, 5ULL);
    uint32_t rawEv = 0U;
    ASSERT_EQ(client.pollEvents(rawSock, rawEv), 0LL);
    EXPECT_NE(rawEv & 0x01U, 0U);
    const int64_t wireRxLen
        = client.recvFrom(rawSock, victorios::types::Span<uint8_t>(rxFrame, sizeof(rxFrame)), &rxSrc);
    ASSERT_GE(wireRxLen, 32LL);
    EXPECT_EQ(rxSrc.ipv4, kDefaultGatewayIp);
    Ipv4View wireIp {};
    ASSERT_TRUE(parseIpv4(victorios::types::Span<const uint8_t>(rxFrame, static_cast<size_t>(wireRxLen)), wireIp));
    IcmpEchoView wireIcmp {};
    ASSERT_TRUE(parseIcmpEcho(wireIp.payload, wireIcmp));
    EXPECT_EQ(wireIcmp.type, kIcmpTypeEchoReply);
    client.release(cliNic, rawSock);

    // Remote passive TCP server on gateway (listen -> SYN -> SYN+ACK -> ACK -> accept -> data + FIN).
    const int32_t srv = static_cast<int32_t>(gateway.create(kAfInet, kSockStream));
    NetEndpointAddr srvBound {};
    ASSERT_EQ(gateway.bind(srv, makeInetAddr(kDefaultGatewayIp, 8080U), srvBound), 0LL);
    ASSERT_EQ(gateway.listen(srv), 0LL);

    const int32_t cli = static_cast<int32_t>(client.create(kAfInet, kSockStream));
    EXPECT_EQ(
        client.connect(cliNic, cli, makeInetAddr(kDefaultGatewayIp, 8080U), 10ULL), victorios::abi::kErrInProgress);
    gateway.pollRx(gwNic, 11ULL); // receives SYN, sends SYN+ACK
    client.pollRx(cliNic, 12ULL); // receives SYN+ACK, sends ACK
    gateway.pollRx(gwNic, 13ULL); // receives ACK, moves to Connected and enqueues backlog

    NetEndpointAddr acceptedPeer {};
    const int32_t acc = static_cast<int32_t>(gateway.accept(srv, acceptedPeer));
    ASSERT_GE(acc, 0);
    EXPECT_EQ(acceptedPeer.ipv4, kDefaultLocalIp);

    const uint8_t httpGet[4] = { 'G', 'E', 'T', '!' };
    ASSERT_EQ(client.sendTo(cliNic, cli, httpGet, nullptr), 4LL);
    gateway.pollRx(gwNic, 14ULL);
    uint8_t srvRx[16] {};
    ASSERT_EQ(gateway.recvFrom(acc, victorios::types::Span<uint8_t>(srvRx, sizeof(srvRx)), nullptr), 4LL);
    EXPECT_EQ(std::memcmp(srvRx, httpGet, 4U), 0);

    const uint8_t httpResp[3] = { '2', '0', '0' };
    ASSERT_EQ(gateway.sendTo(gwNic, acc, httpResp, nullptr), 3LL);
    client.pollRx(cliNic, 15ULL);
    uint8_t cliRx[16] {};
    ASSERT_EQ(client.recvFrom(cli, victorios::types::Span<uint8_t>(cliRx, sizeof(cliRx)), nullptr), 3LL);
    EXPECT_EQ(std::memcmp(cliRx, httpResp, 3U), 0);

    // Closed port receives RST|ACK -> client sees ECONNREFUSED on poll/recv.
    const int32_t closedProbe = static_cast<int32_t>(client.create(kAfInet, kSockStream));
    EXPECT_EQ(client.connect(cliNic, closedProbe, makeInetAddr(kDefaultGatewayIp, 9999U), 20ULL),
        victorios::abi::kErrInProgress);
    gateway.pollRx(gwNic, 21ULL);
    client.pollRx(cliNic, 22ULL);
    EXPECT_EQ(client.recvFrom(closedProbe, victorios::types::Span<uint8_t>(cliRx, sizeof(cliRx)), nullptr), -111LL);

    client.release(cliNic, closedProbe);
    client.release(cliNic, cli);
    gateway.release(gwNic, acc);
    gateway.release(gwNic, srv);
}

TEST(NetStackTest, UnixDgramSocketPairEnforcesBufferBackpressure)
{
    using namespace victorios::net;
    NetStack stack;
    NullFrameDevice nullDev;
    int32_t a = -1;
    int32_t b = -1;
    ASSERT_EQ(stack.createPair(kAfUnix, kSockDgram, a, b), 0LL);

    uint8_t payload[1024] {};
    for (size_t i = 0U; i < sizeof(payload); ++i)
        payload[i] = static_cast<uint8_t>(i & 0xFFU);

    // Two 1024-byte datagrams fill kNetStreamBufBytes (2048); the third returns EAGAIN.
    ASSERT_EQ(stack.sendTo(nullDev, a, payload, nullptr), 1024LL);
    ASSERT_EQ(stack.sendTo(nullDev, a, payload, nullptr), 1024LL);
    EXPECT_EQ(stack.sendTo(nullDev, a, payload, nullptr), victorios::abi::kErrAgain);

    // Draining one datagram frees room for another send.
    uint8_t rx[1024] {};
    ASSERT_EQ(stack.recvFrom(b, victorios::types::Span<uint8_t>(rx, sizeof(rx)), nullptr), 1024LL);
    EXPECT_EQ(stack.sendTo(nullDev, a, payload, nullptr), 1024LL);

    stack.release(nullDev, a);
    stack.release(nullDev, b);
}

TEST(NetStackTest, HardensTcpIsnRstFinSynFloodArpAndPrivilegedBinds)
{
    NetStack stack;
    MockWireNic nic;
    MockWireNic peer;
    peer.mac[5] = 0x02U;
    nic.peer    = &peer;
    peer.peer   = &nic;

    // 1. Privileged socket/port enforcement.
    EXPECT_EQ(stack.create(kAfInet, kSockRaw, kIpProtoIcmp, false), victorios::abi::kErrPerm);
    const int32_t unprivTcp = static_cast<int32_t>(stack.create(kAfInet, kSockStream, 0, false));
    ASSERT_GE(unprivTcp, 0);
    NetEndpointAddr bound {};
    EXPECT_EQ(stack.bind(unprivTcp, makeInetAddr(kLoopbackIp, 80U), bound, false), victorios::abi::kErrPermission);
    EXPECT_EQ(stack.bind(unprivTcp, makeInetAddr(kLoopbackIp, 8080U), bound, false), 0LL);
    stack.release(nic, unprivTcp);

    // 2. Unsolicited ARP reply is dropped; solicited gateway ARP is pinned against spoofing.
    auto pushArp = [&](uint16_t op, const uint8_t sMac[6], uint32_t sIp, uint32_t tIp) {
        ArpPacket pkt {
            .opcode    = op,
            .senderMac = { sMac[0], sMac[1], sMac[2], sMac[3], sMac[4], sMac[5] },
            .senderIp  = sIp,
            .targetMac = {},
            .targetIp  = tIp,
        };
        uint8_t aBuf[kArpPacketLen] {};
        (void)encodeArp(pkt, aBuf);
        uint8_t eBuf[64] {};
        const size_t eLen = encodeEthernet(nic.mac, sMac, kEthTypeArp, aBuf, eBuf);
        nic.rxQueue.emplace_back(eBuf, eBuf + eLen);
    };
    const uint8_t evilMac[6] = { 0xDEU, 0xADU, 0xBEU, 0xEFU, 0x00U, 0x01U };
    pushArp(kArpOpReply, evilMac, kDefaultGatewayIp, kDefaultLocalIp);
    stack.pollRx(nic, 1ULL);
    EXPECT_FALSE(stack.hasArpEntry(kDefaultGatewayIp));

    ASSERT_TRUE(stack.sendArpRequest(nic, kDefaultGatewayIp));
    peer.rxQueue.clear();
    pushArp(kArpOpReply, peer.mac, kDefaultGatewayIp, kDefaultLocalIp);
    stack.pollRx(nic, 2ULL);
    EXPECT_TRUE(stack.hasArpEntry(kDefaultGatewayIp));

    // Attempted spoof of pinned gateway MAC via ARP request is ignored.
    pushArp(kArpOpRequest, evilMac, kDefaultGatewayIp, kDefaultLocalIp);
    stack.pollRx(nic, 3ULL);
    ASSERT_FALSE(peer.rxQueue.empty());
    EthernetView replyEth {};
    ASSERT_TRUE(parseEthernet(peer.rxQueue.front(), replyEth));
    peer.rxQueue.clear();

    // 3. Seeded CSPRNG produces distinct TCP ISNs across connections.
    const uint8_t seedA[32] { 0x01U, 0x02U, 0x03U, 0x04U, 0x55U, 0xAAU, 0x77U, 0x99U };
    stack.seedEntropy(seedA);
    const int32_t c1 = static_cast<int32_t>(stack.create(kAfInet, kSockStream));
    const int32_t c2 = static_cast<int32_t>(stack.create(kAfInet, kSockStream));
    ASSERT_EQ(stack.connect(nic, c1, makeInetAddr(0x08080808U, 80U), 10ULL), victorios::abi::kErrInProgress);
    ASSERT_EQ(stack.connect(nic, c2, makeInetAddr(0x08080808U, 80U), 10ULL), victorios::abi::kErrInProgress);
    ASSERT_EQ(peer.rxQueue.size(), 2U);
    EthernetView e1 {}, e2 {};
    Ipv4View i1 {}, i2 {};
    TcpView t1 {}, t2 {};
    ASSERT_TRUE(parseEthernet(peer.rxQueue[0], e1));
    ASSERT_TRUE(parseIpv4(e1.payload, i1));
    ASSERT_TRUE(parseTcp(i1.srcIp, i1.dstIp, i1.payload, t1));
    ASSERT_TRUE(parseEthernet(peer.rxQueue[1], e2));
    ASSERT_TRUE(parseIpv4(e2.payload, i2));
    ASSERT_TRUE(parseTcp(i2.srcIp, i2.dstIp, i2.payload, t2));
    EXPECT_NE(t1.seqNum, t2.seqNum);
    peer.rxQueue.clear();

    // Off-path RST on SynSent with wrong ACK is ignored.
    auto pushTcp = [&](uint16_t srcPort, uint16_t dstPort, uint32_t seq, uint32_t ack, uint8_t flags) {
        uint8_t seg[64] {};
        const size_t sLen
            = encodeTcp({ 0x08080808U, kDefaultLocalIp, srcPort, dstPort, seq, ack, flags, 4096U }, {}, seg);
        uint8_t ip[128] {};
        const size_t iLen = encodeIpv4(
            { 0x08080808U, kDefaultLocalIp, kIpProtoTcp, 1U }, victorios::types::Span<const uint8_t>(seg, sLen), ip);
        uint8_t eth[160] {};
        const size_t eLen
            = encodeEthernet(nic.mac, peer.mac, kEthTypeIpv4, victorios::types::Span<const uint8_t>(ip, iLen), eth);
        nic.rxQueue.emplace_back(eth, eth + eLen);
    };
    pushTcp(80U, t1.srcPort, 0U, t1.seqNum + 99U, kTcpFlagRst | kTcpFlagAck);
    stack.pollRx(nic, 11ULL);
    int32_t sockErr = 0;
    ASSERT_EQ(stack.getSockOpt(c1, kSolSocket, kSoError, sockErr), 0LL);
    EXPECT_EQ(sockErr, 0);

    // Complete handshake on c1, then verify out-of-order RST and FIN are ignored.
    pushTcp(80U, t1.srcPort, 0x70000000U, t1.seqNum + 1U, kTcpFlagSyn | kTcpFlagAck);
    stack.pollRx(nic, 12ULL);
    peer.rxQueue.clear();
    pushTcp(80U, t1.srcPort, 0x70000000U + 10U, t1.seqNum + 1U, kTcpFlagRst);
    stack.pollRx(nic, 13ULL);
    ASSERT_EQ(stack.getSockOpt(c1, kSolSocket, kSoError, sockErr), 0LL);
    EXPECT_EQ(sockErr, 0);
    peer.rxQueue.clear();
    pushTcp(80U, t1.srcPort, 0x70000000U + 10U, t1.seqNum + 1U, kTcpFlagFin | kTcpFlagAck);
    stack.pollRx(nic, 14ULL);
    uint8_t rxBuf[8] {};
    EXPECT_EQ(
        stack.recvFrom(c1, victorios::types::Span<uint8_t>(rxBuf, sizeof(rxBuf)), nullptr), victorios::abi::kErrAgain);
    stack.release(nic, c1);
    stack.release(nic, c2);

    // 4. SYN flood cap (kMaxHalfOpenSynSockets) and expiration timeout.
    const int32_t srv = static_cast<int32_t>(stack.create(kAfInet, kSockStream));
    ASSERT_EQ(stack.bind(srv, makeInetAddr(kDefaultLocalIp, 9090U), bound), 0LL);
    ASSERT_EQ(stack.listen(srv), 0LL);
    for (uint16_t p = 0U; p < 31U; ++p) {
        uint8_t seg[64] {};
        const size_t sLen = encodeTcp({ 0x08080808U, kDefaultLocalIp, static_cast<uint16_t>(40000U + p), 9090U,
                                          0x1000U + p, 0U, kTcpFlagSyn, 4096U },
            {}, seg);
        uint8_t ip[128] {};
        const size_t iLen = encodeIpv4(
            { 0x08080808U, kDefaultLocalIp, kIpProtoTcp, p }, victorios::types::Span<const uint8_t>(seg, sLen), ip);
        uint8_t eth[160] {};
        const size_t eLen
            = encodeEthernet(nic.mac, peer.mac, kEthTypeIpv4, victorios::types::Span<const uint8_t>(ip, iLen), eth);
        nic.rxQueue.emplace_back(eth, eth + eLen);
    }
    stack.pollRx(nic, 100ULL);
    // Remaining socket slots stay available for UDP / AF_UNIX.
    const int32_t spareUdp = static_cast<int32_t>(stack.create(kAfInet, kSockDgram));
    ASSERT_GE(spareUdp, 0);
    stack.release(nic, spareUdp);
    // Advancing past kSynRecvTimeoutTicks expires all half-open sockets.
    stack.pollRx(nic, 100ULL + kSynRecvTimeoutTicks);

    // 5. createPair rejects non-AF_UNIX and SOCK_RAW; SO_REUSEADDR cannot hijack an active listener.
    int32_t badA = -1;
    int32_t badB = -1;
    EXPECT_EQ(stack.createPair(kAfInet, kSockStream, badA, badB), victorios::abi::kErrAfNoSupport);
    EXPECT_EQ(stack.createPair(kAfUnix, kSockRaw, badA, badB), victorios::abi::kErrOpNotSupp);

    ASSERT_EQ(stack.setSockOpt(srv, kSolSocket, kSoReuseAddr, 1), 0LL);
    const int32_t hijack = static_cast<int32_t>(stack.create(kAfInet, kSockStream));
    ASSERT_GE(hijack, 0);
    ASSERT_EQ(stack.setSockOpt(hijack, kSolSocket, kSoReuseAddr, 1), 0LL);
    EXPECT_EQ(stack.bind(hijack, makeInetAddr(kDefaultLocalIp, 9090U), bound), victorios::abi::kErrAddrInUse);
    stack.release(nic, hijack);
    stack.release(nic, srv);

    // 6. SO_REUSEADDR allows same-owner non-listening reuse and blocks cross-UID reuse.
    const int32_t u1a = static_cast<int32_t>(stack.create(kAfInet, kSockDgram, 0, false, 1000U));
    const int32_t u1b = static_cast<int32_t>(stack.create(kAfInet, kSockDgram, 0, false, 1000U));
    const int32_t u2  = static_cast<int32_t>(stack.create(kAfInet, kSockDgram, 0, false, 2000U));
    ASSERT_GE(u1a, 0);
    ASSERT_GE(u1b, 0);
    ASSERT_GE(u2, 0);
    ASSERT_EQ(stack.setSockOpt(u1a, kSolSocket, kSoReuseAddr, 1), 0LL);
    ASSERT_EQ(stack.setSockOpt(u1b, kSolSocket, kSoReuseAddr, 1), 0LL);
    ASSERT_EQ(stack.setSockOpt(u2, kSolSocket, kSoReuseAddr, 1), 0LL);
    ASSERT_EQ(stack.bind(u1a, makeInetAddr(kDefaultLocalIp, 12000U), bound, false, 1000U), 0LL);
    EXPECT_EQ(
        stack.bind(u2, makeInetAddr(kDefaultLocalIp, 12000U), bound, false, 2000U), victorios::abi::kErrAddrInUse);
    EXPECT_EQ(stack.bind(u1b, makeInetAddr(kDefaultLocalIp, 12000U), bound, false, 1000U), 0LL);
    stack.release(nic, u1a);
    stack.release(nic, u1b);
    stack.release(nic, u2);
}

TEST(NetStackTest, NeedsHardwareRxFiltersLocalAndInvalidSockets)
{
    NetStack stack;
    NullFrameDevice nullDev;

    // Invalid and unused socket slots do not need hardware RX polling.
    EXPECT_FALSE(stack.needsHardwareRx(-1));
    EXPECT_FALSE(stack.needsHardwareRx(static_cast<int32_t>(kMaxNetSockets)));
    EXPECT_FALSE(stack.needsHardwareRx(0));

    // AF_UNIX sockets and socketpairs stay strictly local.
    const int32_t unixSock = static_cast<int32_t>(stack.create(kAfUnix, kSockStream));
    ASSERT_GE(unixSock, 0);
    EXPECT_FALSE(stack.needsHardwareRx(unixSock));
    stack.release(nullDev, unixSock);

    int32_t pairA = -1;
    int32_t pairB = -1;
    ASSERT_EQ(stack.createPair(kAfUnix, kSockStream, pairA, pairB), 0LL);
    EXPECT_FALSE(stack.needsHardwareRx(pairA));
    EXPECT_FALSE(stack.needsHardwareRx(pairB));
    stack.release(nullDev, pairA);
    stack.release(nullDev, pairB);

    // Unbound or non-loopback AF_INET sockets may receive hardware NIC frames.
    const int32_t inetDgram = static_cast<int32_t>(stack.create(kAfInet, kSockDgram));
    ASSERT_GE(inetDgram, 0);
    EXPECT_TRUE(stack.needsHardwareRx(inetDgram));

    NetEndpointAddr bound {};
    ASSERT_EQ(stack.bind(inetDgram, makeInetAddr(kDefaultLocalIp, 15000U), bound), 0LL);
    EXPECT_TRUE(stack.needsHardwareRx(inetDgram));
    stack.release(nullDev, inetDgram);

    // Loopback-bound AF_INET sockets do not need hardware RX polling.
    const int32_t loDgram = static_cast<int32_t>(stack.create(kAfInet, kSockDgram));
    ASSERT_GE(loDgram, 0);
    ASSERT_EQ(stack.bind(loDgram, makeInetAddr(kLoopbackIp, 15001U), bound), 0LL);
    EXPECT_FALSE(stack.needsHardwareRx(loDgram));
    stack.release(nullDev, loDgram);

    // Locally connected AF_INET stream sockets (peerId >= 0) skip hardware RX polling.
    const int32_t srv = static_cast<int32_t>(stack.create(kAfInet, kSockStream));
    const int32_t cli = static_cast<int32_t>(stack.create(kAfInet, kSockStream));
    ASSERT_GE(srv, 0);
    ASSERT_GE(cli, 0);
    ASSERT_EQ(stack.bind(srv, makeInetAddr(0U, 15002U), bound), 0LL);
    EXPECT_TRUE(stack.needsHardwareRx(srv));
    ASSERT_EQ(stack.listen(srv), 0LL);
    ASSERT_EQ(stack.connect(nullDev, cli, makeInetAddr(kLoopbackIp, 15002U), 0ULL), 0LL);
    EXPECT_FALSE(stack.needsHardwareRx(cli));
    NetEndpointAddr peer {};
    const int32_t acc = static_cast<int32_t>(stack.accept(srv, peer));
    ASSERT_GE(acc, 0);
    EXPECT_FALSE(stack.needsHardwareRx(acc));
    stack.release(nullDev, acc);
    stack.release(nullDev, cli);
    stack.release(nullDev, srv);
}

TEST(NetStackTest, CloseListenerResetsBacklogClientsAndPreventsSlotReuseInjection)
{
    NetStack stack;
    NullFrameDevice nullDev;

    const int32_t srv = static_cast<int32_t>(stack.create(kAfUnix, kSockStream));
    const int32_t cli = static_cast<int32_t>(stack.create(kAfUnix, kSockStream));
    ASSERT_GE(srv, 0);
    ASSERT_GE(cli, 0);

    const NetEndpointAddr path = makeUnixAddr("/tmp/s1");
    NetEndpointAddr bound {};
    ASSERT_EQ(stack.bind(srv, path, bound), 0LL);
    ASSERT_EQ(stack.listen(srv), 0LL);
    ASSERT_EQ(stack.connect(nullDev, cli, path, 0ULL), 0LL);

    // Close listener without calling accept(): backlog client must be reset.
    stack.release(nullDev, srv);

    // Reusing a socket slot must not receive data written by the orphaned client.
    const int32_t reused = static_cast<int32_t>(stack.create(kAfUnix, kSockStream));
    ASSERT_GE(reused, 0);
    const uint8_t payload[] = { 'X', 'Y', 'Z' };
    const int64_t sendRc    = stack.sendTo(nullDev, cli, payload, nullptr);
    EXPECT_LT(sendRc, 0LL);

    uint8_t rx[8] {};
    EXPECT_LE(stack.recvFrom(reused, victorios::types::Span<uint8_t>(rx, sizeof(rx)), nullptr), 0LL);
    stack.release(nullDev, reused);
    stack.release(nullDev, cli);
}
