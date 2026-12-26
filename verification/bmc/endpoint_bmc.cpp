#include "victorios/ipc/Capability.hpp"
#include "victorios/ipc/CNode.hpp"
#include "victorios/ipc/Endpoint.hpp"
#include "victorios/ipc/ObjectTable.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic unsigned 32-bit integer supplied by the model checker.
/// @return Nondeterministic 32-bit value.
uint32_t __VERIFIER_nondet_uint(void);

/// @brief Symbolic unsigned 64-bit integer supplied by the model checker.
/// @return Nondeterministic 64-bit value.
uint64_t __VERIFIER_nondet_ulong(void);
}

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Verify Endpoint synchronous send/receive and call/receive/reply rendezvous.
static void verifyEndpoint()
{
    victorios::sched::Scheduler sched;
    victorios::sched::ThreadControlBlock idle;
    idle.tid = 1ULL;
    victorios::sched::ThreadControlBlock server;
    server.tid = 2ULL;
    victorios::sched::ThreadControlBlock client;
    client.tid = 3ULL;
    VICTORIOS_VERIFY_ASSERT(sched.initialize(&idle));
    VICTORIOS_VERIFY_ASSERT(sched.addThread(&server));
    VICTORIOS_VERIFY_ASSERT(sched.addThread(&client));
    VICTORIOS_VERIFY_ASSERT(sched.scheduleNext() == &server);

    victorios::ipc::Endpoint ep(10ULL);
    const victorios::ipc::IpcMessage invalidGrant {
        .label           = 1ULL,
        .badge           = 0ULL,
        .regs            = { 0ULL, 0ULL, 0ULL, 0ULL },
        .transferCapSlot = 1U,
        .recvCapSlot     = 1U,
    };
    VICTORIOS_VERIFY_ASSERT(ep.send(nullptr, invalidGrant, victorios::ipc::IpcSendOptions {}, sched)
        == victorios::ipc::IpcResult::InvalidArg);
    VICTORIOS_VERIFY_ASSERT(ep.send(&client, invalidGrant, victorios::ipc::IpcSendOptions {}, sched)
        == victorios::ipc::IpcResult::InvalidArg);

    // Server receives first and blocks, then client sends and delivers immediately.
    victorios::ipc::IpcMessage recvMsg {};
    VICTORIOS_VERIFY_ASSERT(ep.receive(&server, recvMsg, sched) == victorios::ipc::IpcResult::Blocked);
    VICTORIOS_VERIFY_ASSERT(ep.receiveWaiterCount() == 1U);
    VICTORIOS_VERIFY_ASSERT(sched.scheduleNext() == &client);
    VICTORIOS_VERIFY_ASSERT(ep.send(&client, invalidGrant, victorios::ipc::IpcSendOptions {}, sched)
        == victorios::ipc::IpcResult::PermissionDenied);

    const uint64_t label = __VERIFIER_nondet_ulong();
    const uint64_t arg0  = __VERIFIER_nondet_ulong();
    const uint64_t badge = __VERIFIER_nondet_ulong();
    const victorios::ipc::IpcMessage sendMsg {
        .label           = label,
        .badge           = 0ULL,
        .regs            = { arg0, 2ULL, 3ULL, 4ULL },
        .transferCapSlot = victorios::ipc::kInvalidCapSlot,
        .recvCapSlot     = victorios::ipc::kInvalidCapSlot,
    };
    VICTORIOS_VERIFY_ASSERT(ep.send(&client, sendMsg, victorios::ipc::IpcSendOptions { .senderBadge = badge }, sched)
        == victorios::ipc::IpcResult::Delivered);
    VICTORIOS_VERIFY_ASSERT(ep.receiveWaiterCount() == 0U);
    VICTORIOS_VERIFY_ASSERT(recvMsg.label == label);
    VICTORIOS_VERIFY_ASSERT(recvMsg.badge == badge);
    VICTORIOS_VERIFY_ASSERT(recvMsg.regs[0] == arg0);
    VICTORIOS_VERIFY_ASSERT(recvMsg.senderTid == client.tid);
    VICTORIOS_VERIFY_ASSERT(recvMsg.senderTgid == client.tid);

    // Call -> Receive -> Reply rendezvous.
    victorios::ipc::IpcMessage replyBuf {};
    VICTORIOS_VERIFY_ASSERT(
        ep.call(&client, sendMsg, replyBuf, victorios::ipc::IpcCallOptions { .senderBadge = badge }, sched)
        == victorios::ipc::IpcResult::Blocked);
    VICTORIOS_VERIFY_ASSERT(ep.sendWaiterCount() == 1U);
    VICTORIOS_VERIFY_ASSERT(sched.scheduleNext() == &server);

    victorios::ipc::IpcMessage serverReq {};
    VICTORIOS_VERIFY_ASSERT(ep.receive(&server, serverReq, sched) == victorios::ipc::IpcResult::Delivered);
    VICTORIOS_VERIFY_ASSERT(server.replyTargetTid == client.tid);
    VICTORIOS_VERIFY_ASSERT(server.replyTargetPtr == &client);

    const victorios::ipc::IpcMessage replyMsg {
        .label           = 0x99ULL,
        .badge           = 0ULL,
        .regs            = { 42ULL, 0ULL, 0ULL, 0ULL },
        .transferCapSlot = victorios::ipc::kInvalidCapSlot,
        .recvCapSlot     = victorios::ipc::kInvalidCapSlot,
    };
    VICTORIOS_VERIFY_ASSERT(ep.reply(&server, replyMsg, sched) == victorios::ipc::IpcResult::Delivered);
    VICTORIOS_VERIFY_ASSERT(replyBuf.label == 0x99ULL);
    VICTORIOS_VERIFY_ASSERT(replyBuf.regs[0] == 42ULL);
    VICTORIOS_VERIFY_ASSERT(replyBuf.senderTid == 0ULL);
    VICTORIOS_VERIFY_ASSERT(replyBuf.senderTgid == 0ULL);
    VICTORIOS_VERIFY_ASSERT(server.replyTargetTid == victorios::sched::kInvalidTid);
    VICTORIOS_VERIFY_ASSERT(server.replyTargetPtr == nullptr);

    // Queue capacity constant and stale replyTargetPtr fallback check.
    VICTORIOS_VERIFY_ASSERT(victorios::ipc::kEndpointQueueCapacity == 128U);
    server.replyTargetTid  = client.tid;
    server.replyTargetPtr  = &idle; // stale pointer with mismatched tid
    client.waitingForReply = true;
    client.pendingIpc      = &replyBuf;
    client.state           = victorios::sched::ThreadState::Blocked;
    VICTORIOS_VERIFY_ASSERT(victorios::ipc::Endpoint::reply(&server, replyMsg, sched, nullptr, true)
        == victorios::ipc::IpcResult::Delivered);
    VICTORIOS_VERIFY_ASSERT(server.replyTargetPtr == nullptr);
    VICTORIOS_VERIFY_ASSERT(client.state == victorios::sched::ThreadState::Blocked);
    VICTORIOS_VERIFY_ASSERT(sched.wakeThreadDirect(&client));

    // Unlink blocked caller through ObjectTable and verify O(1) lookup plus Exited rejection.
    victorios::ipc::ObjectTable table;
    uint64_t objId                  = 0ULL;
    victorios::ipc::Endpoint* tblEp = table.createEndpoint(objId);
    VICTORIOS_VERIFY_ASSERT(tblEp != nullptr);
    VICTORIOS_VERIFY_ASSERT(table.findEndpoint(objId) == tblEp);
    VICTORIOS_VERIFY_ASSERT(table.findEndpointIndex(objId) == 0U);
    VICTORIOS_VERIFY_ASSERT(table.findEndpointIndex(objId + 1ULL) == victorios::ipc::kMaxEndpoints);
    VICTORIOS_VERIFY_ASSERT(sched.scheduleNext() == &client);
    VICTORIOS_VERIFY_ASSERT(
        tblEp->call(&client, sendMsg, replyBuf, victorios::ipc::IpcCallOptions { .senderBadge = badge }, sched)
        == victorios::ipc::IpcResult::Blocked);
    VICTORIOS_VERIFY_ASSERT(tblEp->sendWaiterCount() == 1U);
    VICTORIOS_VERIFY_ASSERT(table.unlinkThreadFromAllEndpoints(&client) == 1U);
    VICTORIOS_VERIFY_ASSERT(tblEp->sendWaiterCount() == 0U);
    VICTORIOS_VERIFY_ASSERT(client.pendingSend == nullptr && !client.waitingForReply);

    server.replyTargetTid  = client.tid;
    server.replyTargetPtr  = &client;
    client.waitingForReply = true;
    client.pendingIpc      = &replyBuf;
    client.state           = victorios::sched::ThreadState::Exited;
    VICTORIOS_VERIFY_ASSERT(
        victorios::ipc::Endpoint::reply(&server, replyMsg, sched) == victorios::ipc::IpcResult::NoWaiter);
    VICTORIOS_VERIFY_ASSERT(server.replyTargetTid == victorios::sched::kInvalidTid);
    VICTORIOS_VERIFY_ASSERT(server.replyTargetPtr == nullptr);

    // CPU-local worker selection picks waiting receiver on caller CPU ahead of FIFO head.
    victorios::sched::ThreadControlBlock srvCpu1;
    srvCpu1.tid         = 4ULL;
    srvCpu1.affinityCpu = 1U;
    victorios::sched::ThreadControlBlock client2;
    client2.tid         = 5ULL;
    client2.affinityCpu = 1U;
    VICTORIOS_VERIFY_ASSERT(sched.addThread(&srvCpu1));
    VICTORIOS_VERIFY_ASSERT(sched.addThread(&client2));
    VICTORIOS_VERIFY_ASSERT(sched.scheduleNext(false, &server) == &server);
    server.affinityCpu = 0U;
    VICTORIOS_VERIFY_ASSERT(ep.receive(&server, serverReq, sched) == victorios::ipc::IpcResult::Blocked);
    VICTORIOS_VERIFY_ASSERT(sched.scheduleNext(false, &srvCpu1) == &srvCpu1);
    VICTORIOS_VERIFY_ASSERT(ep.receive(&srvCpu1, serverReq, sched) == victorios::ipc::IpcResult::Blocked);
    VICTORIOS_VERIFY_ASSERT(ep.receiveWaiterCount() == 2U);
    VICTORIOS_VERIFY_ASSERT(sched.scheduleNext(false, &client2) == &client2);
    VICTORIOS_VERIFY_ASSERT(ep.call(&client2, sendMsg, replyBuf,
                                victorios::ipc::IpcCallOptions { .senderBadge = badge, .callerCpuId = 1U }, sched)
        == victorios::ipc::IpcResult::Blocked);
    VICTORIOS_VERIFY_ASSERT(srvCpu1.replyTargetTid == client2.tid);
    VICTORIOS_VERIFY_ASSERT(ep.reply(&srvCpu1, replyMsg, sched) == victorios::ipc::IpcResult::Delivered);
    VICTORIOS_VERIFY_ASSERT(ep.unlinkThread(&server));
    VICTORIOS_VERIFY_ASSERT(sched.wakeThreadDirect(&server));
}

/// @brief Bounded model checking entry point for Endpoint.hpp and CNode.hpp.
/// @return Zero when every assertion holds.
int main()
{
    verifyEndpoint();
    const victorios::ipc::Capability cap {
        .kind     = victorios::ipc::CapabilityKind::Endpoint,
        .rights   = victorios::ipc::CapabilityRights { victorios::ipc::kRightRead | victorios::ipc::kRightWrite },
        .objectId = 10ULL,
        .badge    = 1ULL,
    };
    VICTORIOS_VERIFY_ASSERT(cap.hasRights(victorios::ipc::kRightWrite));
    VICTORIOS_VERIFY_ASSERT(sizeof(victorios::ipc::SharedIpcBuffer) >= victorios::ipc::kIpcDataMax);
    VICTORIOS_VERIFY_ASSERT(victorios::ipc::kIpcPathMax > 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
