#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/hal/E1000Nic.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/net/NetStack.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Global freestanding network stack instance owned by `net.elf`.
static victorios::net::NetStack g_netStack;

/// @brief Global Intel `82540EM` (`e1000`) `NIC` driver instance owned by `net.elf`.
static victorios::hal::E1000Nic<victorios::hal::VolatileMmio> g_nic;

/// @brief Read a `NetEndpointAddr` value from `SharedIpcBuffer::path`.
/// @param buf Shared `IPC` page holding serialised address bytes.
/// @return Deserialized `NetEndpointAddr`.
static victorios::net::NetEndpointAddr readEndpoint(const victorios::ipc::SharedIpcBuffer& buf) noexcept
{
    victorios::net::NetEndpointAddr addr { };
    const auto* src = reinterpret_cast<const uint8_t*>(buf.path);
    auto* dst = reinterpret_cast<uint8_t*>(&addr);
    for (size_t i = 0U; i < sizeof(addr); ++i)
        dst[i] = src[i];
    if (addr.pathLen >= victorios::net::kUnixPathMax)
        addr.pathLen = victorios::net::kUnixPathMax - 1U;
    addr.unixPath[addr.pathLen] = '\0';
    return addr;
}

/// @brief Write a `NetEndpointAddr` value into `SharedIpcBuffer::path`.
/// @param buf Target shared `IPC` page.
/// @param addr Address record to serialise.
static void writeEndpoint(victorios::ipc::SharedIpcBuffer& buf,
    const victorios::net::NetEndpointAddr& addr) noexcept
{
    const auto* src = reinterpret_cast<const uint8_t*>(&addr);
    auto* dst = reinterpret_cast<uint8_t*>(buf.path);
    for (size_t i = 0U; i < sizeof(addr); ++i)
        dst[i] = src[i];
}

/// @brief Ring-3 entry point for the network stack and `NIC` driver server (`net.elf`).
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void netServerEntry()
{
    using namespace victorios::abi;
    using namespace victorios::hal;
    using namespace victorios::ipc;
    using namespace victorios::net;
    using namespace victorios::user;

    initServerStackGuard();
    g_netStack.reset();
    uint8_t netSeed[victorios::sys::kEntropyKeyBytes] { };
    if (sysGetEntropy(netSeed, sizeof(netSeed)) == 0LL)
        g_netStack.seedEntropy(victorios::types::Span<const uint8_t>(netSeed, sizeof(netSeed)));
    volatile uint8_t* wipePtr = netSeed;
    for (size_t i = 0U; i < sizeof(netSeed); ++i)
        wipePtr[i] = 0U;

    if (sysMapFrame(2U, kPosixNetBufAddr, true) != 0LL)
        sysExit(1LL);

    auto* defaultNetBuf = reinterpret_cast<SharedIpcBuffer*>(static_cast<uintptr_t>(kPosixNetBufAddr));
    SharedIpcBuffer* workerNetBufs[kMaxServerWorkers] = { defaultNetBuf, defaultNetBuf, defaultNetBuf, defaultNetBuf };
    for (size_t w = 0U; w < kMaxServerWorkers - 1U; ++w) {
        const uint64_t addr = kPosixNetWorkerBufBase + static_cast<uint64_t>(w) * sizeof(SharedIpcBuffer);
        if (sysMapFrame(static_cast<uint32_t>(6U + w), addr, true) == 0LL)
            workerNetBufs[w + 1U] = reinterpret_cast<SharedIpcBuffer*>(static_cast<uintptr_t>(addr));
    }
    bool irqEnabled = false;
    bool irqVerified = false;

    const int64_t dmaPhys = sysQueryFramePhys(4U);
    if (dmaPhys > 0LL && sysMapFrame(3U, kNetMmioAddr, true) == 0LL
        && sysMapFrame(4U, kNetDmaAddr, true) == 0LL) {
        if (g_nic.initialize(static_cast<uintptr_t>(kNetMmioAddr),
                reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(kNetDmaAddr)),
                static_cast<uint64_t>(dmaPhys))) {
            static const char kNicOk[] = "[VICTORIOS] Net e1000: OK\n";
            (void)sysWriteDebug(kNicOk, sizeof(kNicOk) - 1U);
            if (sysIrqAck(5U) == 0LL) {
                g_nic.enableInterrupts(kE1000ImsRxt0 | kE1000ImsTxdw);
                irqEnabled = true;
            }
            (void)g_netStack.sendArpRequest(g_nic, kDefaultGatewayIp);
        }
    }

    bool hasPendingReply = false;
    IpcMessage pendingRep { };
    for (;;) {
        IpcMessage req { };
        if (hasPendingReply) {
            if (sysIpcReplyRecvFast(1U, &pendingRep, &req) != 0LL)
                sysExit(2LL);
        } else {
            if (sysIpcReceive(1U, &req) != 0LL)
                sysExit(2LL);
        }

        const NetOp op = static_cast<NetOp>(req.label);
        size_t bufIdx = 0U;
        if (req.badge > kNetWorkerBadgeBase && req.badge < kNetWorkerBadgeBase + kMaxServerWorkers)
            bufIdx = static_cast<size_t>(req.badge - kNetWorkerBadgeBase);
        SharedIpcBuffer* netBuf = workerNetBufs[bufIdx];
        bool pollNic = true;
        switch (op) {
        case NetOp::SendTo:
        case NetOp::RecvFrom:
        case NetOp::PollFd:
        case NetOp::SockName:
        case NetOp::PeerName:
        case NetOp::GetSockOpt:
        case NetOp::SetSockOpt:
        case NetOp::AddRef: {
            const int32_t opSockId = static_cast<int32_t>(static_cast<int64_t>(req.regs[0]));
            pollNic = g_netStack.needsHardwareRx(opSockId);
            break;
        }
        case NetOp::SocketPair:
        case NetOp::ServerShutdown: {
            pollNic = false;
            break;
        }
        default:
            break;
        }

        uint64_t nowTicks = 0ULL;
        if (pollNic) {
            if (irqEnabled && sysIrqWait(5U, 0ULL, 1ULL) > 0LL) {
                (void)g_nic.readAndClearInterrupts();
                (void)sysIrqAck(5U);
                if (!irqVerified) {
                    irqVerified = true;
                    static const char kIrqOk[] = "[VICTORIOS] Net e1000 IRQ: OK\n";
                    (void)sysWriteDebug(kIrqOk, sizeof(kIrqOk) - 1U);
                }
            }

            const int64_t ticksRaw = sysGetTicks();
            nowTicks = ticksRaw > 0LL ? static_cast<uint64_t>(ticksRaw) : 0ULL;
            g_netStack.pollRx(g_nic, nowTicks);
        }

        IpcMessage rep { };
        rep.label = req.label;

        switch (op) {
        case NetOp::Socket: {
            rep.regs[0] = static_cast<uint64_t>(g_netStack.create(
                static_cast<int32_t>(static_cast<int64_t>(req.regs[0])),
                static_cast<int32_t>(static_cast<int64_t>(req.regs[1])),
                static_cast<int32_t>(static_cast<int64_t>(req.regs[2])),
                (req.regs[3] & 1ULL) != 0ULL,
                static_cast<uint32_t>(req.regs[3] >> 1U)));
            break;
        }
        case NetOp::Bind: {
            const NetEndpointAddr addr = readEndpoint(*netBuf);
            NetEndpointAddr bound { };
            const int64_t rc = g_netStack.bind(
                static_cast<int32_t>(static_cast<int64_t>(req.regs[0])), addr, bound,
                (req.regs[1] & 1ULL) != 0ULL,
                static_cast<uint32_t>(req.regs[1] >> 1U));
            if (rc == 0LL)
                writeEndpoint(*netBuf, bound);
            rep.regs[0] = static_cast<uint64_t>(rc);
            break;
        }
        case NetOp::Listen: {
            rep.regs[0] = static_cast<uint64_t>(
                g_netStack.listen(static_cast<int32_t>(static_cast<int64_t>(req.regs[0]))));
            break;
        }
        case NetOp::Accept: {
            NetEndpointAddr peer { };
            const int64_t rc = g_netStack.accept(
                static_cast<int32_t>(static_cast<int64_t>(req.regs[0])), peer);
            if (rc >= 0LL)
                writeEndpoint(*netBuf, peer);
            rep.regs[0] = static_cast<uint64_t>(rc);
            break;
        }
        case NetOp::Connect: {
            const NetEndpointAddr addr = readEndpoint(*netBuf);
            rep.regs[0] = static_cast<uint64_t>(g_netStack.connect(
                g_nic, static_cast<int32_t>(static_cast<int64_t>(req.regs[0])), addr, nowTicks));
            break;
        }
        case NetOp::SendTo: {
            const size_t len = req.regs[1] < kIpcDataMax
                ? static_cast<size_t>(req.regs[1])
                : kIpcDataMax;
            const bool hasAddr = req.regs[2] != 0ULL;
            const NetEndpointAddr dst = hasAddr ? readEndpoint(*netBuf) : NetEndpointAddr { };
            rep.regs[0] = static_cast<uint64_t>(g_netStack.sendTo(g_nic,
                static_cast<int32_t>(static_cast<int64_t>(req.regs[0])),
                victorios::types::Span<const uint8_t>(netBuf->data, len),
                hasAddr ? &dst : nullptr));
            break;
        }
        case NetOp::RecvFrom: {
            const int32_t sockId = static_cast<int32_t>(static_cast<int64_t>(req.regs[0]));
            const size_t maxBytes = req.regs[1] < kIpcDataMax
                ? static_cast<size_t>(req.regs[1])
                : kIpcDataMax;
            const bool peek = req.regs[2] != 0ULL;
            NetEndpointAddr src { };
            int64_t rc = g_netStack.recvFrom(
                sockId, victorios::types::Span<uint8_t>(netBuf->data, maxBytes), &src, peek);
            if (rc == kErrAgain && irqEnabled && g_nic.isInitialized()
                && g_netStack.needsHardwareRx(sockId)) {
                if (sysIrqWait(5U, 15ULL, 0ULL) > 0LL) {
                    (void)g_nic.readAndClearInterrupts();
                    (void)sysIrqAck(5U);
                    if (!irqVerified) {
                        irqVerified = true;
                        static const char kIrqOk[] = "[VICTORIOS] Net e1000 IRQ: OK\n";
                        (void)sysWriteDebug(kIrqOk, sizeof(kIrqOk) - 1U);
                    }
                    const int64_t retryTicksRaw = sysGetTicks();
                    const uint64_t retryTicks
                        = retryTicksRaw > 0LL ? static_cast<uint64_t>(retryTicksRaw) : 0ULL;
                    g_netStack.pollRx(g_nic, retryTicks);
                    rc = g_netStack.recvFrom(
                        sockId, victorios::types::Span<uint8_t>(netBuf->data, maxBytes), &src, peek);
                }
            }
            if (rc >= 0LL)
                writeEndpoint(*netBuf, src);
            else if (rc == kErrAgain)
                rep.regs[1] = static_cast<uint64_t>(g_netStack.getRcvTimeoutMs(sockId));
            rep.regs[0] = static_cast<uint64_t>(rc);
            break;
        }
        case NetOp::Shutdown: {
            rep.regs[0] = static_cast<uint64_t>(g_netStack.shutdown(g_nic,
                static_cast<int32_t>(static_cast<int64_t>(req.regs[0])),
                static_cast<int32_t>(static_cast<int64_t>(req.regs[1]))));
            break;
        }
        case NetOp::Close: {
            g_netStack.release(g_nic, static_cast<int32_t>(static_cast<int64_t>(req.regs[0])));
            rep.regs[0] = 0ULL;
            break;
        }
        case NetOp::AddRef: {
            rep.regs[0] = static_cast<uint64_t>(
                g_netStack.addRef(static_cast<int32_t>(static_cast<int64_t>(req.regs[0]))));
            break;
        }
        case NetOp::PollFd: {
            uint32_t ev = 0U;
            const int64_t rc = g_netStack.pollEvents(
                static_cast<int32_t>(static_cast<int64_t>(req.regs[0])), ev);
            rep.regs[0] = static_cast<uint64_t>(rc);
            rep.regs[1] = static_cast<uint64_t>(ev);
            break;
        }
        case NetOp::SockName: {
            NetEndpointAddr addr { };
            const int64_t rc = g_netStack.getSockName(
                static_cast<int32_t>(static_cast<int64_t>(req.regs[0])), addr);
            if (rc == 0LL)
                writeEndpoint(*netBuf, addr);
            rep.regs[0] = static_cast<uint64_t>(rc);
            break;
        }
        case NetOp::PeerName: {
            NetEndpointAddr addr { };
            const int64_t rc = g_netStack.getPeerName(
                static_cast<int32_t>(static_cast<int64_t>(req.regs[0])), addr);
            if (rc == 0LL)
                writeEndpoint(*netBuf, addr);
            rep.regs[0] = static_cast<uint64_t>(rc);
            break;
        }
        case NetOp::GetSockOpt: {
            int32_t val = 0;
            const int64_t rc = g_netStack.getSockOpt(
                static_cast<int32_t>(static_cast<int64_t>(req.regs[0])),
                static_cast<int32_t>(static_cast<int64_t>(req.regs[1])),
                static_cast<int32_t>(static_cast<int64_t>(req.regs[2])), val);
            rep.regs[0] = static_cast<uint64_t>(rc);
            rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(val));
            break;
        }
        case NetOp::SetSockOpt: {
            rep.regs[0] = static_cast<uint64_t>(g_netStack.setSockOpt(
                static_cast<int32_t>(static_cast<int64_t>(req.regs[0])),
                static_cast<int32_t>(static_cast<int64_t>(req.regs[1])),
                static_cast<int32_t>(static_cast<int64_t>(req.regs[2])),
                static_cast<int32_t>(static_cast<int64_t>(req.regs[3]))));
            break;
        }
        case NetOp::SocketPair: {
            int32_t a = -1;
            int32_t b = -1;
            const int64_t rc = g_netStack.createPair(
                static_cast<int32_t>(static_cast<int64_t>(req.regs[0])),
                static_cast<int32_t>(static_cast<int64_t>(req.regs[1])), a, b);
            rep.regs[0] = static_cast<uint64_t>(rc);
            rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(a));
            rep.regs[2] = static_cast<uint64_t>(static_cast<int64_t>(b));
            break;
        }
        case NetOp::NicStatus: {
            rep.regs[0] = g_nic.isInitialized() ? 1ULL : 0ULL;
            rep.regs[1] = g_nic.isLinkUp() ? 1ULL : 0ULL;
            break;
        }
        case NetOp::ServerShutdown: {
            if (irqEnabled)
                g_nic.disableInterrupts();
            rep.regs[0] = 0ULL;
            (void)sysIpcReply(&rep);
            sysExit(0LL);
        }
        default: {
            rep.regs[0] = static_cast<uint64_t>(kErrNoSys);
            break;
        }
        }

        pendingRep = rep;
        hasPendingReply = true;
    }
}
