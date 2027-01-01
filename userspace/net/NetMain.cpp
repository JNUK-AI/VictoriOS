#include "SyscallStubs.hpp"
#include "net/intel/i210/I210Driver.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/hal/E1000Nic.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/net/NetStack.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::net {
/// @brief Register one manifest pinhole rule inside the active packet filter.
bool registerSocketPinhole(uint8_t protocol, bool inbound, uint16_t dstPort) noexcept;
/// @brief Evaluate one Ethernet frame against the active packet filter.
bool filterNicEthernetFrame(victorios::types::Span<const uint8_t> frame, bool inbound, uint64_t nowTick) noexcept;
} // namespace victorios::net

/// @brief Runtime `NIC` adapter dispatching `NetFrameDevice` across `e1000` and `I210`/`igb`.
/// @satisfies VICTORIOS-SRV-NET-001-25
struct ProductionNicAdapter final {
    /// @brief Initialise either Intel `e1000` or `I210`/`igb` hardware backend.
    /// @param mmioBase Mapped `BAR0` virtual base address.
    /// @param dmaVirt Mapped `DMA` pool virtual base address.
    /// @param dmaPhys Physical base address of `dmaVirt`.
    /// @param useI210 True to activate `I210Driver`, false for `E1000Nic`.
    /// @return True when the selected controller initialised cleanly.
    /// @satisfies VICTORIOS-SRV-NET-001-25
    bool initialize(uintptr_t mmioBase, uint8_t* dmaVirt, uint64_t dmaPhys, bool useI210) noexcept
    {
        m_useI210 = useI210;
        if (useI210)
            return m_i210.initialize(mmioBase, dmaVirt, dmaPhys) == net::intel::i210::I210Status::Ok;
        return m_e1000.initialize(mmioBase, dmaVirt, dmaPhys);
    }

    /// @brief Toggle hardware receive/transmit interrupt delivery.
    /// @param enabled True to enable interrupts, false to mask them.
    /// @param e1000Mask Legacy `e1000` `IMS` mask when active.
    /// @satisfies VICTORIOS-SRV-NET-001-25
    void setInterruptsEnabled(bool enabled, uint32_t e1000Mask) const noexcept
    {
        if (m_useI210)
            m_i210.setInterruptsEnabled(enabled);
        else if (enabled)
            m_e1000.enableInterrupts(e1000Mask);
        else
            m_e1000.disableInterrupts();
    }

    /// @brief Read and acknowledge pending hardware interrupt cause flags.
    /// @return Captured interrupt cause bitmask.
    /// @satisfies VICTORIOS-SRV-NET-001-25
    uint32_t acknowledgeInterrupt() const noexcept
    {
        return m_useI210 ? m_i210.acknowledgeInterrupt() : m_e1000.readAndClearInterrupts();
    }

    /// @brief Report whether the active `NIC` backend initialised cleanly.
    /// @return True when ready for frame transmission and reception.
    /// @satisfies VICTORIOS-SRV-NET-001-25
    bool isInitialized() const noexcept
    {
        return m_useI210 ? m_i210.isInitialized() : m_e1000.isInitialized();
    }

    /// @brief Report whether the active `NIC` link is up.
    /// @return True when link status is asserted.
    /// @satisfies VICTORIOS-SRV-NET-001-25
    bool isLinkUp() const noexcept
    {
        return m_useI210 ? m_i210.isLinkUp() : m_e1000.isLinkUp();
    }

    /// @brief Transmit one Ethernet frame via the active `NIC` backend.
    /// @param frame Source frame bytes.
    /// @return True when queued for transmission.
    /// @satisfies VICTORIOS-SRV-NET-001-25
    bool transmitFrame(victorios::types::Span<const uint8_t> frame) noexcept
    {
        const int64_t ticks = victorios::user::sysGetTicks();
        if (!victorios::net::filterNicEthernetFrame(frame, false, ticks > 0LL ? static_cast<uint64_t>(ticks) : 0ULL)) {
            return false;
        }
        return m_useI210 ? (m_i210.transmitFrame(frame) == net::intel::i210::I210Status::Ok)
                         : m_e1000.transmitFrame(frame);
    }

    /// @brief Receive one completed Ethernet frame via the active `NIC` backend.
    /// @param dst Destination frame buffer.
    /// @param outLen Receives copied frame length in bytes.
    /// @return True when a valid frame was copied into `dst`.
    /// @satisfies VICTORIOS-SRV-NET-001-25
    bool receiveFrame(victorios::types::Span<uint8_t> dst, size_t& outLen) noexcept
    {
        const bool ok = m_useI210 ? (m_i210.receiveFrame(dst, outLen) == net::intel::i210::I210Status::Ok)
                                  : m_e1000.receiveFrame(dst, outLen);
        if (!ok) {
            return false;
        }
        const int64_t ticks = victorios::user::sysGetTicks();
        if (!victorios::net::filterNicEthernetFrame(victorios::types::Span<const uint8_t>(dst.data(), outLen), true,
                ticks > 0LL ? static_cast<uint64_t>(ticks) : 0ULL)) {
            outLen = 0U;
            return false;
        }
        return true;
    }

    /// @brief Return a pointer to the active 6-byte hardware `MAC` address.
    /// @return Pointer to the 6-byte `MAC` array.
    /// @satisfies VICTORIOS-SRV-NET-001-25
    const uint8_t* macAddress() const noexcept
    {
        return m_useI210 ? m_i210.macAddress() : m_e1000.macAddress();
    }

private:
    /// @brief Legacy Intel `82540EM` (`e1000`) backend.
    victorios::hal::E1000Nic<victorios::hal::VolatileMmio> m_e1000;
    /// @brief Intel `I210`/`I211`/`82576` (`igb`) backend.
    net::intel::i210::I210Driver<victorios::hal::VolatileMmio> m_i210;
    /// @brief True when the `I210`/`igb` backend is selected.
    bool m_useI210 { false };
};

static_assert(victorios::net::NetFrameDevice<ProductionNicAdapter>);

/// @brief Encapsulated runtime state owned by the Ring-3 network server (`net.elf`).
/// @satisfies VICTORIOS-SRV-NET-001-01
struct NetServerState {
    /// @brief Freestanding network stack instance.
    victorios::net::NetStack stack;
    /// @brief Active Intel `e1000` or `I210`/`igb` `NIC` adapter instance.
    ProductionNicAdapter nic;
    /// @brief Shared `IPC` buffers indexed by worker slot.
    victorios::ipc::SharedIpcBuffer* workerBufs[victorios::ipc::kMaxServerWorkers] {};
    /// @brief True when `I210`/`igb` hardware backend is active.
    bool useI210 { false };
    /// @brief Number of discovered supported `NIC` ports (`1..4`).
    uint8_t nicPortCount { 1U };
    /// @brief Active selected `NIC` port index (`0..3`).
    uint8_t activePortIdx { 0U };
    /// @brief True when hardware `NIC` interrupts are enabled.
    bool irqEnabled { false };
    /// @brief True once the server logs its first verified `NIC` interrupt.
    bool irqVerified { false };
    /// @brief True once `NIC` `MMIO`/`DMA` capability slots were present and mapped.
    bool nicCapsMapped { false };
};

/// @brief Return the singleton runtime state owned by `net.elf`.
/// @return Mutable reference to the network server state.
/// @satisfies VICTORIOS-SRV-NET-001-01
static NetServerState& netState() noexcept
{
    static NetServerState state;
    return state;
}

/// @brief Convert a 64-bit `IPC` register word into a signed 32-bit argument.
/// @param value Raw 64-bit register word.
/// @return Signed 32-bit value.
/// @satisfies VICTORIOS-SRV-NET-001-01
static int32_t regToInt32(uint64_t value) noexcept
{
    return static_cast<int32_t>(static_cast<int64_t>(value));
}

/// @brief Read a `NetEndpointAddr` value from `SharedIpcBuffer::path`.
/// @param buf Shared `IPC` page holding serialised address bytes.
/// @return Deserialised `NetEndpointAddr`.
/// @satisfies VICTORIOS-SRV-NET-001-01
static victorios::net::NetEndpointAddr readEndpoint(const victorios::ipc::SharedIpcBuffer& buf) noexcept
{
    victorios::net::NetEndpointAddr addr {};
    uint8_t* dst = static_cast<uint8_t*>(static_cast<void*>(&addr));
    for (size_t i = 0U; i < sizeof(addr); ++i)
        dst[i] = static_cast<uint8_t>(buf.path[i]);
    if (addr.pathLen >= victorios::net::kUnixPathMax)
        addr.pathLen = static_cast<unsigned int>(victorios::net::kUnixPathMax - 1U);
    addr.unixPath[addr.pathLen] = '\0';
    return addr;
}

/// @brief Write a `NetEndpointAddr` value into `SharedIpcBuffer::path`.
/// @param buf Target shared `IPC` page.
/// @param addr Address record to serialise.
/// @satisfies VICTORIOS-SRV-NET-001-01
static void writeEndpoint(victorios::ipc::SharedIpcBuffer& buf, const victorios::net::NetEndpointAddr& addr) noexcept
{
    const uint8_t* src = static_cast<const uint8_t*>(static_cast<const void*>(&addr));
    for (size_t i = 0U; i < sizeof(addr); ++i)
        buf.path[i] = static_cast<char>(src[i]);
}

/// @brief Seed the network stack entropy pool from the kernel and wipe the local buffer.
/// @param stack Target network stack instance.
/// @satisfies VICTORIOS-SRV-NET-001-01
static void seedNetworkEntropy(victorios::net::NetStack& stack) noexcept
{
    uint8_t netSeed[victorios::sys::kEntropyKeyBytes] {};
    if (victorios::user::sysGetEntropy(netSeed, sizeof(netSeed)) == 0LL)
        stack.seedEntropy(victorios::types::Span<const uint8_t>(netSeed, sizeof(netSeed)));
    volatile uint8_t* wipePtr = netSeed;
    for (size_t i = 0U; i < sizeof(netSeed); ++i)
        wipePtr[i] = 0U;
}

/// @brief Map the primary and per-worker shared `IPC` buffer pages for `net.elf`.
/// @param state Server state receiving mapped buffer pointers.
/// @satisfies VICTORIOS-SRV-NET-001-01
static void mapWorkerBuffers(NetServerState& state) noexcept
{
    if (victorios::user::sysMapFrame(2U, victorios::ipc::kPosixNetBufAddr, true) != 0LL)
        victorios::user::sysExit(1LL);

    victorios::ipc::SharedIpcBuffer* defaultBuf = __builtin_bit_cast(
        victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kPosixNetBufAddr));
    for (size_t w = 0U; w < victorios::ipc::kMaxServerWorkers; ++w)
        state.workerBufs[w] = defaultBuf;

    for (size_t w = 0U; w < victorios::ipc::kMaxServerWorkers - 1U; ++w) {
        const uint64_t addr = victorios::ipc::kPosixNetWorkerBufBase
            + static_cast<uint64_t>(w) * sizeof(victorios::ipc::SharedIpcBuffer);
        if (victorios::user::sysMapFrame(static_cast<uint32_t>(6U + w), addr, true) == 0LL) {
            state.workerBufs[w + 1U]
                = __builtin_bit_cast(victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(addr));
        }
    }
}

/// @brief Read optional multi-port `I210` metadata written by the kernel past `kTotalDmaBytes`.
/// @param state Server state receiving discovered port count and active index.
/// @param dmaVirt Mapped `DMA` pool virtual base address.
/// @param dmaSize Total mapped `DMA` pool size in bytes.
/// @satisfies VICTORIOS-SRV-NET-001-26
static void loadMultiNicMetadata(NetServerState& state, const uint8_t* dmaVirt, int64_t dmaSize) noexcept
{
    if (!state.useI210 || (dmaSize < (18 * 4096)))
        return;
    const auto* const meta = static_cast<const uint32_t*>(static_cast<const void*>(dmaVirt + (17U * 4096U)));
    if (meta[0] == 0x4E494332U) {
        state.nicPortCount  = static_cast<uint8_t>(meta[1] & 0xFFU);
        state.activePortIdx = static_cast<uint8_t>((meta[1] >> 8U) & 0xFFU);
    }
}

/// @brief Emit the selected multi-port `I210`/`igb` port index and total port count.
/// @param state Network server state holding discovered port metadata.
/// @satisfies VICTORIOS-SRV-NET-001-26
static void logI210PortSelection(const NetServerState& state) noexcept
{
    if (state.nicPortCount < 2U)
        return;
    static const char kTmpl[] = "[VICTORIOS] Net i210 port: 0/0\n";
    char buf[sizeof(kTmpl)] {};
    for (size_t i = 0U; i < sizeof(kTmpl); ++i)
        buf[i] = kTmpl[i];
    buf[27] = static_cast<char>('0' + static_cast<char>(state.activePortIdx % 10U));
    buf[29] = static_cast<char>('0' + static_cast<char>(state.nicPortCount % 10U));
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort boot diagnostic log
    (void)victorios::user::sysWriteDebug(buf, sizeof(kTmpl) - 1U);
}

/// @brief Map `e1000` `MMIO` and `DMA` regions, initialise the `NIC`, and send an initial `ARP` probe.
/// @param state Server state owning the `NIC` and network stack.
/// @satisfies VICTORIOS-SRV-NET-001-01
static void initializeNicHardware(NetServerState& state) noexcept
{
    if (state.nicCapsMapped)
        return;
    const int64_t dmaPhys = victorios::user::sysQueryFramePhys(4U);
    if (dmaPhys <= 0LL)
        return;
    state.nicCapsMapped = true;
    if ((victorios::user::sysMapFrame(3U, victorios::ipc::kNetMmioAddr, true) != 0LL)
        || (victorios::user::sysMapFrame(4U, victorios::ipc::kNetDmaAddr, true) != 0LL)) {
        return;
    }

    uint8_t* dmaVirt      = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(victorios::ipc::kNetDmaAddr));
    const int64_t dmaSize = victorios::user::sysQueryFrameSize(4U);
    state.useI210         = (dmaSize > static_cast<int64_t>(net::intel::i210::kTotalDmaBytes));
    loadMultiNicMetadata(state, dmaVirt, dmaSize);
    if (!state.nic.initialize(static_cast<uintptr_t>(victorios::ipc::kNetMmioAddr), dmaVirt,
            static_cast<uint64_t>(dmaPhys), state.useI210)) {
        return;
    }

    if (state.useI210) {
        static const char kI210Ok[] = "[VICTORIOS] Net i210: OK\n";
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
        (void)victorios::user::sysWriteDebug(kI210Ok, sizeof(kI210Ok) - 1U);
        logI210PortSelection(state);
    } else {
        static const char kNicOk[] = "[VICTORIOS] Net e1000: OK\n";
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
        (void)victorios::user::sysWriteDebug(kNicOk, sizeof(kNicOk) - 1U);
    }
    if (victorios::user::sysIrqAck(5U) == 0LL) {
        state.nic.setInterruptsEnabled(true, victorios::hal::kE1000ImsRxt0 | victorios::hal::kE1000ImsTxdw);
        state.irqEnabled = true;
    }
    (void)state.stack.sendArpRequest(state.nic, victorios::net::kDefaultGatewayIp);
}

/// @brief Clear hardware `NIC` interrupt status, acknowledge the `IRQ`, and log the first verified interrupt.
/// @param state Server state owning the `NIC` driver.
/// @satisfies VICTORIOS-SRV-NET-001-01
static void acknowledgeNicIrq(NetServerState& state) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
    (void)state.nic.acknowledgeInterrupt();
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
    (void)victorios::user::sysIrqAck(5U);
    if (!state.irqVerified) {
        state.irqVerified = true;
        if (state.useI210) {
            static const char kIrqOk[] = "[VICTORIOS] Net i210 IRQ: OK\n";
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort debug log write
            (void)victorios::user::sysWriteDebug(kIrqOk, sizeof(kIrqOk) - 1U);
        } else {
            static const char kIrqOk[] = "[VICTORIOS] Net e1000 IRQ: OK\n";
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort debug log write
            (void)victorios::user::sysWriteDebug(kIrqOk, sizeof(kIrqOk) - 1U);
        }
    }
}

/// @brief Lazily initialise `NIC` hardware when capabilities were transferred after failover.
/// @param state Server state owning the `NIC` backend.
/// @param op Incoming network operation opcode.
/// @satisfies VICTORIOS-SRV-NET-001-26
static void maybeActivateTransferredNic(NetServerState& state, victorios::ipc::NetOp op) noexcept
{
    if (state.nicCapsMapped)
        return;
    using victorios::ipc::NetOp;
    switch (op) {
    case NetOp::Connect:
    case NetOp::SendTo:
    case NetOp::RecvFrom:
    case NetOp::PollFd:
    case NetOp::GetSockOpt:
    case NetOp::SetSockOpt:
    case NetOp::NicStatus:
        initializeNicHardware(state);
        return;
    default:
        return;
    }
}

/// @brief Determine whether an incoming network operation requires polling hardware receive queues.
/// @param stack Network stack instance.
/// @param op Incoming network operation opcode.
/// @param sockId Target socket identifier from the request.
/// @return True when the server must poll the `NIC` before handling `op`.
/// @satisfies VICTORIOS-SRV-NET-001-01
static bool operationNeedsNicPoll(
    const victorios::net::NetStack& stack, victorios::ipc::NetOp op, int32_t sockId) noexcept
{
    using victorios::ipc::NetOp;

    switch (op) {
    case NetOp::SendTo:
    case NetOp::RecvFrom:
    case NetOp::PollFd:
    case NetOp::SockName:
    case NetOp::PeerName:
    case NetOp::GetSockOpt:
    case NetOp::SetSockOpt:
    case NetOp::AddRef:
        return stack.needsHardwareRx(sockId);
    case NetOp::SocketPair:
    case NetOp::ServerShutdown:
        return false;
    default:
        return true;
    }
}

/// @brief Poll the hardware `NIC` when required and return the current tick count.
/// @param state Server state owning the `NIC` and network stack.
/// @param op Incoming network operation opcode.
/// @param sockId Target socket identifier from the request.
/// @return Current kernel tick count, or zero when polling was skipped.
/// @satisfies VICTORIOS-SRV-NET-001-14
static uint64_t pollNicIfNeeded(NetServerState& state, victorios::ipc::NetOp op, int32_t sockId) noexcept
{
    if (!operationNeedsNicPoll(state.stack, op, sockId))
        return 0ULL;

    if (state.irqEnabled && (victorios::user::sysIrqWait(5U, 0ULL, 1ULL) > 0LL))
        acknowledgeNicIrq(state);

    const int64_t ticksRaw  = victorios::user::sysGetTicks();
    const uint64_t nowTicks = ticksRaw > 0LL ? static_cast<uint64_t>(ticksRaw) : 0ULL;
    state.stack.pollRx(state.nic, nowTicks);
    return nowTicks;
}

/// @brief Handle a `NetOp::RecvFrom` request, waiting briefly for a hardware interrupt when needed.
/// @param state Server state owning the `NIC` and network stack.
/// @param netBuf Shared `IPC` page receiving payload and source address.
/// @param req Incoming `IPC` request message.
/// @param rep Reply message populated with received byte count or timeout metadata.
/// @satisfies VICTORIOS-SRV-NET-001-14
static void handleRecvFrom(NetServerState& state, victorios::ipc::SharedIpcBuffer& netBuf,
    const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    const int32_t sockId = regToInt32(req.regs[0]);
    const size_t maxBytes
        = req.regs[1] < victorios::ipc::kIpcDataMax ? static_cast<size_t>(req.regs[1]) : victorios::ipc::kIpcDataMax;
    const bool peek = req.regs[2] != 0ULL;
    victorios::net::NetEndpointAddr src {};
    int64_t rc = state.stack.recvFrom(sockId, victorios::types::Span<uint8_t>(netBuf.data, maxBytes), &src, peek);

    if ((rc == victorios::abi::kErrAgain) && state.irqEnabled && state.nic.isInitialized()
        && state.stack.needsHardwareRx(sockId) && (victorios::user::sysIrqWait(5U, 0ULL, 1ULL) > 0LL)) {
        acknowledgeNicIrq(state);
        const int64_t retryTicksRaw = victorios::user::sysGetTicks();
        const uint64_t retryTicks   = retryTicksRaw > 0LL ? static_cast<uint64_t>(retryTicksRaw) : 0ULL;
        state.stack.pollRx(state.nic, retryTicks);
        rc = state.stack.recvFrom(sockId, victorios::types::Span<uint8_t>(netBuf.data, maxBytes), &src, peek);
    }

    if (rc >= 0LL)
        writeEndpoint(netBuf, src);
    else if (rc == victorios::abi::kErrAgain)
        rep.regs[1] = static_cast<uint64_t>(state.stack.getRcvTimeoutMs(sockId));
    rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Handle a `NetOp::Bind` request and serialise the bound endpoint on success.
/// @param stack Network stack instance.
/// @param netBuf Shared `IPC` page carrying endpoint addresses.
/// @param req Incoming `IPC` request message.
/// @return Zero on success, or a negative error code cast to `uint64_t`.
/// @satisfies VICTORIOS-SRV-NET-001-14
static uint64_t handleBind(victorios::net::NetStack& stack, victorios::ipc::SharedIpcBuffer& netBuf,
    const victorios::ipc::IpcMessage& req) noexcept
{
    const victorios::net::NetEndpointAddr addr = readEndpoint(netBuf);
    victorios::net::NetEndpointAddr bound {};
    // else: intentionally unhandled
    const int64_t rc = stack.bind(
        regToInt32(req.regs[0]), addr, bound, (req.regs[1] & 1ULL) != 0ULL, static_cast<uint32_t>(req.regs[1] >> 1U));
    if (rc == 0LL) {
        writeEndpoint(netBuf, bound);
        if (bound.family == static_cast<uint16_t>(victorios::net::kAfInet)) {
            const bool tcpOk = victorios::net::registerSocketPinhole(6U, true, bound.port);
            const bool udpOk = victorios::net::registerSocketPinhole(17U, true, bound.port);
            if (!tcpOk || !udpOk) {
                return static_cast<uint64_t>(victorios::abi::kErrNoSpc);
            }
        }
    }
    return static_cast<uint64_t>(rc);
}

/// @brief Handle a `NetOp::Accept` request and serialise the peer endpoint on success.
/// @param stack Network stack instance.
/// @param netBuf Shared `IPC` page receiving the peer endpoint.
/// @param sockId Listening socket identifier.
/// @return Accepted socket identifier, or a negative error code cast to `uint64_t`.
/// @satisfies VICTORIOS-SRV-NET-001-14
static uint64_t handleAccept(
    victorios::net::NetStack& stack, victorios::ipc::SharedIpcBuffer& netBuf, int32_t sockId) noexcept
{
    victorios::net::NetEndpointAddr peer {};
    const int64_t rc = stack.accept(sockId, peer);
    if (rc >= 0LL)
        writeEndpoint(netBuf, peer);
    return static_cast<uint64_t>(rc);
}

/// @brief Handle socket creation and connection lifecycle operations.
/// @param state Server state owning the `NIC` and network stack.
/// @param netBuf Shared `IPC` page for endpoint serialisation.
/// @param req Incoming `IPC` request message.
/// @param nowTicks Current kernel tick count.
/// @param rep Reply message populated when handled.
/// @return True when `req.label` matched a lifecycle operation.
/// @satisfies VICTORIOS-SRV-NET-001-14
static bool dispatchLifecycleOp(NetServerState& state, victorios::ipc::SharedIpcBuffer& netBuf,
    const victorios::ipc::IpcMessage& req, uint64_t nowTicks, victorios::ipc::IpcMessage& rep) noexcept
{
    using victorios::ipc::NetOp;

    switch (static_cast<NetOp>(req.label)) {
    case NetOp::Socket:
        rep.regs[0] = static_cast<uint64_t>(state.stack.create(regToInt32(req.regs[0]), regToInt32(req.regs[1]),
            regToInt32(req.regs[2]), (req.regs[3] & 1ULL) != 0ULL, static_cast<uint32_t>(req.regs[3] >> 1U)));
        return true;
    case NetOp::SocketPair: {
        int32_t a        = -1;
        int32_t b        = -1;
        const int64_t rc = state.stack.createPair(regToInt32(req.regs[0]), regToInt32(req.regs[1]), a, b);
        rep.regs[0]      = static_cast<uint64_t>(rc);
        rep.regs[1]      = static_cast<uint64_t>(static_cast<int64_t>(a));
        rep.regs[2]      = static_cast<uint64_t>(static_cast<int64_t>(b));
        return true;
    }
    case NetOp::Bind:
        rep.regs[0] = handleBind(state.stack, netBuf, req);
        return true;
    case NetOp::Listen:
        rep.regs[0] = static_cast<uint64_t>(state.stack.listen(regToInt32(req.regs[0])));
        return true;
    case NetOp::Accept:
        rep.regs[0] = handleAccept(state.stack, netBuf, regToInt32(req.regs[0]));
        return true;
    case NetOp::Connect: {
        const victorios::net::NetEndpointAddr addr = readEndpoint(netBuf);
        rep.regs[0] = static_cast<uint64_t>(state.stack.connect(state.nic, regToInt32(req.regs[0]), addr, nowTicks));
        return true;
    }
    default:
        return false;
    }
}

/// @brief Handle socket data transfer, reference counting, and poll operations.
/// @param state Server state owning the `NIC` and network stack.
/// @param netBuf Shared `IPC` page for payload and endpoint transfer.
/// @param req Incoming `IPC` request message.
/// @param rep Reply message populated when handled.
/// @return True when `req.label` matched a data or poll operation.
/// @satisfies VICTORIOS-SRV-NET-001-14
static bool dispatchDataOp(NetServerState& state, victorios::ipc::SharedIpcBuffer& netBuf,
    const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    using victorios::ipc::NetOp;

    switch (static_cast<NetOp>(req.label)) {
    case NetOp::SendTo: {
        const size_t len   = req.regs[1] < victorios::ipc::kIpcDataMax ? static_cast<size_t>(req.regs[1])
                                                                       : victorios::ipc::kIpcDataMax;
        const bool hasAddr = req.regs[2] != 0ULL;
        const victorios::net::NetEndpointAddr dst = hasAddr ? readEndpoint(netBuf) : victorios::net::NetEndpointAddr {};

        int32_t unixTargetId = -1;
        rep.regs[0]          = static_cast<uint64_t>(state.stack.sendToWithTarget(state.nic, regToInt32(req.regs[0]),
            victorios::types::Span<const uint8_t>(netBuf.data, len), hasAddr ? &dst : nullptr, unixTargetId));
        rep.regs[1]          = static_cast<uint64_t>(static_cast<int64_t>(unixTargetId));
        return true;
    }
    case NetOp::RecvFrom:
        handleRecvFrom(state, netBuf, req, rep);
        return true;
    case NetOp::Shutdown:
        rep.regs[0]
            = static_cast<uint64_t>(state.stack.shutdown(state.nic, regToInt32(req.regs[0]), regToInt32(req.regs[1])));
        return true;
    case NetOp::Close: {
        const bool closedLast = state.stack.release(state.nic, regToInt32(req.regs[0]));
        rep.regs[0]           = 0ULL;
        rep.regs[1]           = closedLast ? 1ULL : 0ULL;
        return true;
    }
    case NetOp::AddRef:
        rep.regs[0] = static_cast<uint64_t>(state.stack.addRef(regToInt32(req.regs[0])));
        return true;
    case NetOp::PollFd: {
        uint32_t ev      = 0U;
        const int64_t rc = state.stack.pollEvents(regToInt32(req.regs[0]), ev);
        rep.regs[0]      = static_cast<uint64_t>(rc);
        rep.regs[1]      = static_cast<uint64_t>(ev);
        return true;
    }
    default:
        return false;
    }
}

/// @brief Query a local or peer socket endpoint address and write it to `netBuf`.
/// @param stack Network stack instance.
/// @param netBuf Shared `IPC` page receiving the queried endpoint.
/// @param sockId Target socket identifier.
/// @param queryPeer True to query the peer endpoint, or false for the local endpoint.
/// @return Zero on success, or a negative error code cast to `uint64_t`.
/// @satisfies VICTORIOS-SRV-NET-001-14
static uint64_t handleEndpointNameQuery(
    victorios::net::NetStack& stack, victorios::ipc::SharedIpcBuffer& netBuf, int32_t sockId, bool queryPeer) noexcept
{
    victorios::net::NetEndpointAddr addr {};
    const int64_t rc = queryPeer ? stack.getPeerName(sockId, addr) : stack.getSockName(sockId, addr);
    if (rc == 0LL)
        writeEndpoint(netBuf, addr);
    return static_cast<uint64_t>(rc);
}

/// @brief Handle socket name, socket option, `NIC` status, and shutdown operations.
/// @param state Server state owning the `NIC` and network stack.
/// @param netBuf Shared `IPC` page for endpoint serialisation.
/// @param req Incoming `IPC` request message.
/// @param rep Reply message populated when handled.
/// @return True when `req.label` matched an option or administrative operation.
/// @satisfies VICTORIOS-SRV-NET-001-14
static bool dispatchAdminOp(NetServerState& state, victorios::ipc::SharedIpcBuffer& netBuf,
    const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    using victorios::ipc::NetOp;

    switch (static_cast<NetOp>(req.label)) {
    case NetOp::SockName:
        rep.regs[0] = handleEndpointNameQuery(state.stack, netBuf, regToInt32(req.regs[0]), false);
        return true;
    case NetOp::PeerName:
        rep.regs[0] = handleEndpointNameQuery(state.stack, netBuf, regToInt32(req.regs[0]), true);
        return true;
    case NetOp::GetSockOpt: {
        int32_t val = 0;
        const int64_t rc
            = state.stack.getSockOpt(regToInt32(req.regs[0]), regToInt32(req.regs[1]), regToInt32(req.regs[2]), val);
        rep.regs[0] = static_cast<uint64_t>(rc);
        rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(val));
        return true;
    }
    case NetOp::SetSockOpt:
        rep.regs[0] = static_cast<uint64_t>(state.stack.setSockOpt(
            regToInt32(req.regs[0]), regToInt32(req.regs[1]), regToInt32(req.regs[2]), regToInt32(req.regs[3])));
        return true;
    case NetOp::NicStatus:
        rep.regs[0] = state.nic.isInitialized() ? 1ULL : 0ULL;
        rep.regs[1] = state.nic.isLinkUp() ? 1ULL : 0ULL;
        rep.regs[2] = state.nicPortCount;
        rep.regs[3] = state.activePortIdx;
        return true;
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case NetOp::ServerShutdown:
        if (state.irqEnabled)
            state.nic.setInterruptsEnabled(false, 0U);
        rep.regs[0] = 0ULL;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
        (void)victorios::user::sysIpcReply(&rep);
        victorios::user::sysExit(0LL);
    default:
        return false;
    }
}

/// @brief Select the shared `IPC` buffer corresponding to the calling worker badge.
/// @param state Server state holding mapped worker buffers.
/// @param badge Sender capability badge from the `IPC` message.
/// @return Pointer to the selected shared `IPC` buffer.
/// @satisfies VICTORIOS-SRV-NET-001-14
static victorios::ipc::SharedIpcBuffer* selectWorkerBuffer(const NetServerState& state, uint64_t badge) noexcept
{
    size_t bufIdx = 0U;
    if ((badge > victorios::ipc::kNetWorkerBadgeBase)
        && (badge < victorios::ipc::kNetWorkerBadgeBase + victorios::ipc::kMaxServerWorkers)) {
        bufIdx = static_cast<size_t>(badge - victorios::ipc::kNetWorkerBadgeBase);
    }
    return state.workerBufs[bufIdx];
}

/// @brief Ring-3 entry point for the network stack and `NIC` driver server (`net.elf`).
/// @satisfies VICTORIOS-SRV-NET-001-14
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void netServerEntry()
{
    victorios::user::initServerStackGuard();

    NetServerState& state = netState();
    state.stack.reset();
    seedNetworkEntropy(state.stack);
    mapWorkerBuffers(state);
    initializeNicHardware(state);

    bool hasPendingReply = false;
    victorios::ipc::IpcMessage pendingRep {};
    for (;;) {
        victorios::ipc::IpcMessage req {};
        const int64_t rc = hasPendingReply ? victorios::user::sysIpcReplyRecvFast(1U, &pendingRep, &req)
                                           : victorios::user::sysIpcReceive(1U, &req);
        if (rc != 0LL)
            victorios::user::sysExit(2LL);

        victorios::ipc::SharedIpcBuffer* netBuf = selectWorkerBuffer(state, req.badge);
        const auto op                           = static_cast<victorios::ipc::NetOp>(req.label);
        maybeActivateTransferredNic(state, op);
        const uint64_t nowTicks = pollNicIfNeeded(state, op, regToInt32(req.regs[0]));

        victorios::ipc::IpcMessage rep {};
        rep.label          = req.label;
        const bool handled = dispatchLifecycleOp(state, *netBuf, req, nowTicks, rep)
            || dispatchDataOp(state, *netBuf, req, rep) || dispatchAdminOp(state, *netBuf, req, rep);
        if (!handled)
            rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoSys);

        pendingRep      = rep;
        hasPendingReply = true;
    }
}
