#include "victorios/libc/Runtime.hpp"

#include <gtest/gtest.h>
#include <vector>

namespace {

struct SyscallCall {
    uint64_t num { 0ULL };
    uint64_t a0 { 0ULL };
    uint64_t a1 { 0ULL };
    uint64_t a2 { 0ULL };
    uint64_t a3 { 0ULL };
};

class MockTransport {
public:
    int64_t syscall3(uint64_t num, uint64_t a0, uint64_t a1, uint64_t a2) noexcept
    {
        calls.push_back(SyscallCall { num, a0, a1, a2, 0ULL });
        using SN = victorios::abi::SyscallNumber;
        if (num == static_cast<uint64_t>(SN::MapFrame))
            return mapFrameRc;
        if (num == static_cast<uint64_t>(SN::GetTid))
            return tidRc;
        if (num == static_cast<uint64_t>(SN::SetFsBase))
            return setFsRc;
        if (num == static_cast<uint64_t>(SN::GetTicks)) {
            auto* ticks = reinterpret_cast<uint64_t*>(a0);
            if (ticks != nullptr) {
                ticks[0] = 100ULL;
                ticks[1] = 200ULL;
            }
            return 0LL;
        }
        if (num == static_cast<uint64_t>(SN::IpcCall)) {
            if (ipcTransportRc != 0LL)
                return ipcTransportRc;
            auto* req = reinterpret_cast<const victorios::ipc::IpcMessage*>(a1);
            auto* rep = reinterpret_cast<victorios::ipc::IpcMessage*>(a2);
            ipcOps.push_back(req->label);
            if (req->label == static_cast<uint64_t>(victorios::ipc::PosixOp::Write)) {
                writeReqLens.push_back(req->regs[2]);
                if (!writeReplies.empty()) {
                    const int64_t v = writeReplies.front();
                    writeReplies.erase(writeReplies.begin());
                    rep->regs[0] = static_cast<uint64_t>(v);
                    if (v > 0LL) {
                        writtenBytes.insert(writtenBytes.end(), buffer.data, buffer.data + static_cast<size_t>(v));
                    }
                    return 0LL;
                }
            }
            if (req->label == static_cast<uint64_t>(victorios::ipc::PosixOp::GetPid)) {
                rep->regs[0] = static_cast<uint64_t>(getPidReply);
                return 0LL;
            }
            rep->regs[0] = static_cast<uint64_t>(ipcReplyRc);
            return 0LL;
        }
        return 0LL;
    }

    int64_t syscall4(uint64_t num, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) noexcept
    {
        calls.push_back(SyscallCall { num, a0, a1, a2, a3 });
        return 0LL;
    }

    victorios::ipc::SharedIpcBuffer* sharedBuffer() noexcept
    {
        return &buffer;
    }

    victorios::ipc::SharedIpcBuffer buffer { };
    std::vector<SyscallCall> calls;
    std::vector<uint64_t> ipcOps;
    std::vector<int64_t> writeReplies;
    std::vector<uint64_t> writeReqLens;
    std::vector<uint8_t> writtenBytes;
    int64_t mapFrameRc { 0LL };
    int64_t tidRc { 7LL };
    int64_t setFsRc { 0LL };
    int64_t ipcTransportRc { 0LL };
    int64_t ipcReplyRc { 0LL };
    int64_t getPidReply { 42LL };
};

std::vector<int>* g_atExitOrder = nullptr;
victorios::libc::AtExitRegistry* g_reentrantRegistry = nullptr;

void handlerOne()
{
    g_atExitOrder->push_back(1);
}

void handlerTwo()
{
    g_atExitOrder->push_back(2);
}

void handlerRegistersFour()
{
    g_atExitOrder->push_back(3);
    (void)g_reentrantRegistry->registerSimple([]() { g_atExitOrder->push_back(4); });
}

void cxaHandler(void* arg)
{
    g_atExitOrder->push_back(*static_cast<int*>(arg));
}

} // namespace

TEST(LibcPhase1Test, ParsesStartupStackAndSearchesAuxv)
{
    char arg0[] = "prog";
    char arg1[] = "--flag";
    char env0[] = "PATH=/bin";
    victorios::libc::AuxVectorEntry aux[3] = {
        { 6ULL, 4096ULL },
        { 9ULL, 0x401000ULL },
        { 0ULL, 0ULL }
    };

    uintptr_t stack[12] = {
        2U,
        reinterpret_cast<uintptr_t>(arg0),
        reinterpret_cast<uintptr_t>(arg1),
        0U,
        reinterpret_cast<uintptr_t>(env0),
        0U,
        static_cast<uintptr_t>(aux[0].type),
        static_cast<uintptr_t>(aux[0].value),
        static_cast<uintptr_t>(aux[1].type),
        static_cast<uintptr_t>(aux[1].value),
        0U,
        0U
    };

    const auto info = victorios::libc::parseStartupStack(stack);
    EXPECT_EQ(info.argc, 2);
    ASSERT_NE(info.argv, nullptr);
    EXPECT_STREQ(info.argv[0], "prog");
    EXPECT_STREQ(info.argv[1], "--flag");
    EXPECT_EQ(info.argv[2], nullptr);
    ASSERT_NE(info.envp, nullptr);
    EXPECT_STREQ(info.envp[0], "PATH=/bin");
    EXPECT_EQ(info.envp[1], nullptr);

    uint64_t val = 0ULL;
    EXPECT_TRUE(info.findAuxv(6ULL, val));
    EXPECT_EQ(val, 4096ULL);
    EXPECT_TRUE(info.findAuxv(9ULL, val));
    EXPECT_EQ(val, 0x401000ULL);
    EXPECT_FALSE(info.findAuxv(99ULL, val));

    const auto emptyInfo = victorios::libc::parseStartupStack(nullptr);
    EXPECT_EQ(emptyInfo.argc, 0);
    EXPECT_FALSE(emptyInfo.findAuxv(6ULL, val));

    uintptr_t negStack[2] = { static_cast<uintptr_t>(-1LL), 0U };
    const auto negInfo = victorios::libc::parseStartupStack(negStack);
    EXPECT_EQ(negInfo.argc, 0);
}

TEST(LibcPhase1Test, RunsAtExitHandlersInLifoAndSupportsCxaAndCapacity)
{
    std::vector<int> order;
    g_atExitOrder = &order;

    victorios::libc::AtExitRegistry reg;
    g_reentrantRegistry = &reg;

    EXPECT_FALSE(reg.registerSimple(nullptr));
    EXPECT_FALSE(reg.registerCxa(nullptr, nullptr, nullptr));

    int cxaVal = 99;
    EXPECT_TRUE(reg.registerSimple(handlerOne));
    EXPECT_TRUE(reg.registerCxa(cxaHandler, &cxaVal, &cxaVal));
    EXPECT_TRUE(reg.registerSimple(handlerRegistersFour));
    EXPECT_TRUE(reg.registerSimple(handlerTwo));
    EXPECT_EQ(reg.count(), 4U);

    reg.runAll();
    EXPECT_EQ(reg.count(), 0U);
    ASSERT_EQ(order.size(), 5U);
    EXPECT_EQ(order[0], 2);
    EXPECT_EQ(order[1], 3);
    EXPECT_EQ(order[2], 4);
    EXPECT_EQ(order[3], 99);
    EXPECT_EQ(order[4], 1);

    for (size_t i = 0U; i < victorios::libc::kAtExitCapacity; ++i)
        EXPECT_TRUE(reg.registerSimple(handlerOne));
    EXPECT_FALSE(reg.registerSimple(handlerOne));
    reg.reset();
    EXPECT_EQ(reg.count(), 0U);
}

TEST(LibcPhase1Test, InitializesTcbMapsFrameRegistersTidAndSetsFsBase)
{
    MockTransport transport;
    victorios::libc::IpcClient client(transport);

    EXPECT_EQ(client.mapClientFrame(), 0LL);
    EXPECT_EQ(client.registerTid(), 7LL);

    victorios::libc::ThreadControlBlock tcb;
    victorios::libc::initMainTcb(tcb, 7ULL);
    EXPECT_EQ(tcb.self, &tcb);
    EXPECT_EQ(tcb.tid, 7ULL);
    EXPECT_EQ(tcb.errNo, 0);

    EXPECT_EQ(client.setFsBase(&tcb), 0LL);
    EXPECT_EQ(client.setFsBase(nullptr), victorios::abi::kErrInvalidArg);

    transport.tidRc = -3LL;
    EXPECT_EQ(client.registerTid(), -3LL);
    EXPECT_EQ(victorios::libc::toErrno(-22LL), 22);
    EXPECT_EQ(victorios::libc::toErrno(0LL), 0);
}

TEST(LibcPhase1Test, CopiesBuffersAndHandlesPosixCallErrors)
{
    MockTransport transport;
    victorios::libc::IpcClient client(transport);

    EXPECT_EQ(client.copyPath("/etc/motd"), 9U);
    EXPECT_STREQ(transport.buffer.path, "/etc/motd");
    EXPECT_EQ(client.copyPath(nullptr), 0U);
    EXPECT_EQ(transport.buffer.path[0], '\0');

    std::string longPath(400U, 'a');
    EXPECT_EQ(client.copyPath(longPath.c_str()), victorios::ipc::kIpcPathMax - 1U);
    EXPECT_EQ(transport.buffer.path[victorios::ipc::kIpcPathMax - 1U], '\0');

    uint8_t payload[4] = { 1U, 2U, 3U, 4U };
    EXPECT_EQ(client.copyData(payload, 4U), 4U);
    EXPECT_EQ(transport.buffer.data[3], 4U);
    EXPECT_EQ(client.copyData(nullptr, 4U), 0U);

    victorios::ipc::IpcMessage rep { };
    transport.ipcTransportRc = -5LL;
    EXPECT_EQ(client.posixCall(victorios::ipc::PosixOp::GetPid, 0ULL, 0ULL, 0ULL, rep), -5LL);
    transport.ipcTransportRc = 0LL;
    EXPECT_EQ(client.getPid(), 42LL);
    transport.getPidReply = -1LL;
    EXPECT_EQ(client.getPid(), 1LL);
}

TEST(LibcPhase1Test, WritesMultiChunkShortWriteAndEpipe)
{
    MockTransport transport;
    victorios::libc::IpcClient client(transport);
    int err = 0;

    EXPECT_EQ(client.writeFd(1, "x", 0U, err), 0LL);
    EXPECT_EQ(client.writeFd(1, nullptr, 4U, err), -1LL);
    EXPECT_EQ(err, victorios::libc::kErrFaultPositive);

    std::vector<uint8_t> big(4000U, 0x5AU);
    // The real posix.elf server consumes at most kIpcPayloadMax bytes per
    // Write call (kIpcDataMax minus the credentials tail), so emulate that cap.
    transport.writeReplies = { 3752LL, 248LL };
    EXPECT_EQ(client.writeFd(1, big.data(), big.size(), err), 4000LL);
    EXPECT_EQ(transport.writtenBytes.size(), 4000U);
    ASSERT_EQ(transport.writeReqLens.size(), 2U);
    EXPECT_LE(transport.writeReqLens[0], victorios::ipc::kIpcPayloadMax);
    EXPECT_LE(transport.writeReqLens[1], victorios::ipc::kIpcPayloadMax);

    // A full-page (4096-byte) write must complete despite the per-call cap.
    transport.writeReqLens.clear();
    transport.writtenBytes.clear();
    std::vector<uint8_t> page(4096U, 0xA5U);
    transport.writeReplies = { 3752LL, 344LL };
    EXPECT_EQ(client.writeFd(1, page.data(), page.size(), err), 4096LL);
    EXPECT_EQ(transport.writtenBytes.size(), 4096U);
    for (const uint64_t len : transport.writeReqLens)
        EXPECT_LE(len, victorios::ipc::kIpcPayloadMax);

    transport.writeReplies = { 100LL, -5LL };
    EXPECT_EQ(client.writeFd(1, big.data(), 500U, err), 100LL);

    transport.writeReplies = { 10LL };
    EXPECT_EQ(client.writeFd(1, big.data(), 100U, err), 10LL);

    transport.calls.clear();
    transport.writeReplies = { victorios::abi::kErrPipe };
    EXPECT_EQ(client.writeFd(1, "hi", 2U, err), -1LL);
    EXPECT_EQ(err, 32);
    bool sawKill = false;
    for (const auto& c : transport.calls) {
        if (c.num == static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid)
            && c.a1 == victorios::libc::kSigPipeNumber) {
            sawKill = true;
        }
    }
    EXPECT_TRUE(sawKill);
}

TEST(LibcPhase1Test, ExitsProcessAndShutsDownOnPidOne)
{
    MockTransport transport;
    victorios::libc::IpcClient client(transport);

    transport.getPidReply = 9LL;
    client.exitProcess(3);
    EXPECT_EQ(transport.ipcOps.back(), static_cast<uint64_t>(victorios::ipc::PosixOp::ExitProc));
    EXPECT_EQ(transport.calls.back().num, static_cast<uint64_t>(victorios::abi::SyscallNumber::Exit));
    EXPECT_EQ(transport.calls.back().a0, 3ULL);

    transport.ipcOps.clear();
    transport.getPidReply = 1LL;
    client.exitProcess(0);
    ASSERT_GE(transport.ipcOps.size(), 2U);
    EXPECT_EQ(transport.ipcOps[transport.ipcOps.size() - 1U],
        static_cast<uint64_t>(victorios::ipc::PosixOp::Shutdown));
}
