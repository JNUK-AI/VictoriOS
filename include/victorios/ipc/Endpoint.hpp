#pragma once

#include "victorios/ipc/CNode.hpp"
#include "victorios/sched/Scheduler.hpp"
#include "victorios/sched/Thread.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::ipc {

/// @brief Number of inline 64-bit payload registers carried inside one IpcMessage.
inline constexpr size_t kIpcRegisterCount = 4U;

/// @brief Maximum concurrent blocked senders or receivers queued on one Endpoint.
inline constexpr size_t kEndpointQueueCapacity = 128U;

/// @brief Register-carried synchronous Inter-Process Communication (IPC) payload.
struct IpcMessage {
    /// @brief Operation tag or protocol opcode defined by user servers.
    uint64_t label { 0ULL };
    /// @brief Kernel-stamped capability badge identifying the sending client.
    uint64_t badge { 0ULL };
    /// @brief Inline 64-bit message argument or return registers.
    uint64_t regs[kIpcRegisterCount] { };
    /// @brief Kernel-stamped thread identifier of the sending thread.
    uint64_t senderTid { 0ULL };
    /// @brief Kernel-stamped thread-group identifier of the sending process.
    uint64_t senderTgid { 0ULL };
    /// @brief Optional source capability slot in the sender CNode to delegate.
    uint32_t transferCapSlot { kInvalidCapSlot };
    /// @brief Destination capability slot in the receiver CNode when delegating a handle.
    uint32_t recvCapSlot { kInvalidCapSlot };
};

static_assert(sizeof(IpcMessage) == 72U, "IpcMessage ABI size mismatch");

/// @brief Status code returned by kernel Endpoint rendezvous operations.
enum class IpcResult : uint8_t {
    /// @brief Message transfer succeeded immediately without blocking the caller.
    Delivered = 0U,
    /// @brief Calling thread blocked in a wait queue until a peer rendezvous occurs.
    Blocked = 1U,
    /// @brief Null pointer or malformed capability slot parameter was rejected.
    InvalidArg = 2U,
    /// @brief Capability lacked required permission bits such as Grant.
    PermissionDenied = 3U,
    /// @brief Endpoint sender or receiver queue reached kEndpointQueueCapacity.
    QueueFull = 4U,
    /// @brief Responder attempted a reply with no active blocked caller.
    NoWaiter = 5U
};

/// @brief Synchronous IPC rendezvous channel coordinating threads and CNode capability grants.
class Endpoint {
public:
    /// @brief Construct an unassigned Endpoint with object identifier zero.
    constexpr Endpoint() noexcept = default;

    /// @brief Construct an empty Endpoint assigned to a unique kernel object identifier.
    /// @param objectId Non-zero kernel object identifier matching Capability::objectId.
    explicit constexpr Endpoint(uint64_t objectId) noexcept
        : m_id(objectId)
    {
    }

    /// @brief Return the kernel object identifier bound to this Endpoint.
    /// @return Endpoint object identifier.
    constexpr uint64_t id() const noexcept { return m_id; }

    /// @brief Return the count of blocked threads waiting in the send queue.
    /// @return Active sender waiter count.
    constexpr size_t sendWaiterCount() const noexcept { return m_sendQueue.count; }

    /// @brief Return the count of blocked threads waiting in the receive queue.
    /// @return Active receiver waiter count.
    constexpr size_t receiveWaiterCount() const noexcept { return m_recvQueue.count; }

    /// @brief Send a message synchronously to a waiting receiver or block the sender.
    /// @param sender Calling ThreadControlBlock sending msg.
    /// @param msg Outgoing payload buffered or copied directly to a peer.
    /// @param senderBadge Kernel badge stamped onto the delivered message.
    /// @param canGrant True when the sender capability includes kRightGrant.
    /// @param scheduler Active scheduler updated on block or wake transitions.
    /// @param callerCpuId Logical `CPU` index preferring a co-located waiting server worker.
    /// @return Delivered, Blocked, or an error IpcResult code.
    IpcResult send(victorios::sched::ThreadControlBlock* sender, const IpcMessage& msg,
        uint64_t senderBadge, bool canGrant, victorios::sched::Scheduler& scheduler,
        uint32_t callerCpuId = 0U) noexcept
    {
        const IpcResult preCheck = validateSendRequest(sender, msg, canGrant);
        if (preCheck != IpcResult::Delivered)
            return preCheck;

        if (!m_recvQueue.empty()) {
            victorios::sched::ThreadControlBlock* receiver = m_recvQueue.popMatchingCpu(callerCpuId);
            const IpcResult xfer = deliverMessage(sender, msg, senderBadge, canGrant,
                receiver, *receiver->pendingIpc);
            receiver->pendingIpc = nullptr;
            scheduler.wakeThread(receiver->tid);
            return xfer;
        }

        if (m_sendQueue.full())
            return IpcResult::QueueFull;

        sender->pendingSend = &msg;
        sender->pendingSendBadge = senderBadge;
        sender->pendingSendCanGrant = canGrant;
        sender->waitingForReply = false;
        m_sendQueue.push(sender);
        scheduler.blockThread(sender);
        return IpcResult::Blocked;
    }

    /// @brief Receive a message synchronously from a queued sender or block until one arrives.
    /// @param receiver Calling ThreadControlBlock receiving into outMsg.
    /// @param outMsg Destination buffer filled when a sender delivers a payload.
    /// @param scheduler Active scheduler updated on block or wake transitions.
    /// @return Delivered, Blocked, or an error IpcResult code.
    IpcResult receive(victorios::sched::ThreadControlBlock* receiver, IpcMessage& outMsg,
        victorios::sched::Scheduler& scheduler) noexcept
    {
        if (receiver == nullptr || receiver->tid == victorios::sched::kInvalidTid)
            return IpcResult::InvalidArg;

        if (!m_sendQueue.empty()) {
            victorios::sched::ThreadControlBlock* sender = m_sendQueue.pop();
            const IpcMessage& queuedMsg = *sender->pendingSend;
            const IpcResult xfer = deliverMessage(sender, queuedMsg, sender->pendingSendBadge,
                sender->pendingSendCanGrant, receiver, outMsg);
            sender->pendingSend = nullptr;
            if (xfer == IpcResult::Delivered && sender->waitingForReply) {
                receiver->replyTargetTid = sender->tid;
                receiver->replyTargetPtr = sender;
            } else {
                sender->waitingForReply = false;
                sender->pendingIpc = nullptr;
                scheduler.wakeThread(sender->tid);
            }
            return xfer;
        }

        if (m_recvQueue.full())
            return IpcResult::QueueFull;

        receiver->pendingIpc = &outMsg;
        m_recvQueue.push(receiver);
        scheduler.blockThread(receiver);
        return IpcResult::Blocked;
    }

    /// @brief Perform an atomic send-and-wait-for-reply request over this Endpoint.
    /// @param caller Calling ThreadControlBlock blocked until reply() completes.
    /// @param reqMsg Request payload sent to the receiving server thread.
    /// @param replyOut Destination buffer populated when the server calls reply().
    /// @param senderBadge Kernel badge stamped onto reqMsg for server verification.
    /// @param canGrant True when the caller capability includes kRightGrant.
    /// @param scheduler Active scheduler updated on block or wake transitions.
    /// @param outWokenReceiver Optional output receiving the woken server thread for handoff.
    /// @param deferWake True to leave a matched receiver Blocked so the kernel can direct-handoff.
    /// @param callerCpuId Logical `CPU` index preferring a co-located waiting server worker.
    /// @return Blocked when queued or delivered, or an error IpcResult code.
    IpcResult call(victorios::sched::ThreadControlBlock* caller, const IpcMessage& reqMsg,
        IpcMessage& replyOut, uint64_t senderBadge, bool canGrant,
        victorios::sched::Scheduler& scheduler,
        victorios::sched::ThreadControlBlock** outWokenReceiver = nullptr,
        bool deferWake = false, uint32_t callerCpuId = 0U) noexcept
    {
        if (outWokenReceiver != nullptr)
            *outWokenReceiver = nullptr;
        const IpcResult preCheck = validateSendRequest(caller, reqMsg, canGrant);
        if (preCheck != IpcResult::Delivered)
            return preCheck;

        if (!m_recvQueue.empty()) {
            victorios::sched::ThreadControlBlock* receiver = m_recvQueue.popMatchingCpu(callerCpuId);
            const IpcResult xfer = deliverMessage(caller, reqMsg, senderBadge, canGrant,
                receiver, *receiver->pendingIpc);
            receiver->pendingIpc = nullptr;
            if (xfer != IpcResult::Delivered) {
                (void)scheduler.wakeThreadDirect(receiver);
                return xfer;
            }
            receiver->replyTargetTid = caller->tid;
            receiver->replyTargetPtr = caller;
            caller->pendingIpc = &replyOut;
            caller->waitingForReply = true;
            if (!deferWake)
                (void)scheduler.wakeThreadDirect(receiver);
            scheduler.blockThread(caller);
            if (outWokenReceiver != nullptr)
                *outWokenReceiver = receiver;
            return IpcResult::Blocked;
        }

        if (m_sendQueue.full())
            return IpcResult::QueueFull;

        caller->pendingSend = &reqMsg;
        caller->pendingIpc = &replyOut;
        caller->pendingSendBadge = senderBadge;
        caller->pendingSendCanGrant = canGrant;
        caller->waitingForReply = true;
        m_sendQueue.push(caller);
        scheduler.blockThread(caller);
        return IpcResult::Blocked;
    }

    /// @brief Complete a blocked caller request by writing replyMsg and waking the caller thread.
    /// @param responder Server ThreadControlBlock holding an active replyTargetTid.
    /// @param replyMsg Reply payload copied into the caller reply buffer, with optional capability transfer.
    /// @param scheduler Active scheduler used to look up and wake the caller thread.
    /// @param outWokenCaller Optional output receiving the woken caller thread for handoff.
    /// @param deferWake True to leave the matched caller Blocked so the kernel can direct-handoff.
    /// @return Delivered on success, NoWaiter when no caller waits, or an error IpcResult on bad transfer.
    static IpcResult reply(victorios::sched::ThreadControlBlock* responder, const IpcMessage& replyMsg,
        victorios::sched::Scheduler& scheduler,
        victorios::sched::ThreadControlBlock** outWokenCaller = nullptr,
        bool deferWake = false) noexcept
    {
        if (outWokenCaller != nullptr)
            *outWokenCaller = nullptr;
        if (responder == nullptr || responder->replyTargetTid == victorios::sched::kInvalidTid)
            return IpcResult::NoWaiter;

        victorios::sched::ThreadControlBlock* caller = responder->replyTargetPtr;
        if (caller == nullptr || caller->tid != responder->replyTargetTid)
            caller = scheduler.findThread(responder->replyTargetTid);
        if (caller == nullptr || caller->state != victorios::sched::ThreadState::Blocked
            || !caller->waitingForReply || caller->pendingIpc == nullptr) {
            responder->replyTargetTid = victorios::sched::kInvalidTid;
            responder->replyTargetPtr = nullptr;
            return IpcResult::NoWaiter;
        }

        if (replyMsg.transferCapSlot != kInvalidCapSlot) {
            if (responder->rootCNode == nullptr || caller->rootCNode == nullptr
                || replyMsg.recvCapSlot == kInvalidCapSlot)
                return IpcResult::InvalidArg;
            const Capability* src = responder->rootCNode->lookup(replyMsg.transferCapSlot);
            if (src == nullptr)
                return IpcResult::InvalidArg;
            if (!src->hasRights(kRightGrant))
                return IpcResult::PermissionDenied;
            const Capability delegated = src->mint(src->rights.mask & ~kRightGrant, 0ULL);
            if (!delegated.isValid())
                return IpcResult::PermissionDenied;
            const Capability* existing = caller->rootCNode->lookup(replyMsg.recvCapSlot);
            if (existing != nullptr) {
                if (existing->kind != CapabilityKind::MemoryFrame || existing->hasRights(kRightGrant))
                    return IpcResult::InvalidArg;
                (void)caller->rootCNode->revoke(replyMsg.recvCapSlot);
            }
            if (!caller->rootCNode->insert(replyMsg.recvCapSlot, delegated))
                return IpcResult::InvalidArg;
        }

        responder->replyTargetTid = victorios::sched::kInvalidTid;
        responder->replyTargetPtr = nullptr;
        *caller->pendingIpc = replyMsg;
        caller->pendingIpc->senderTid = 0ULL;
        caller->pendingIpc->senderTgid = 0ULL;
        caller->waitingForReply = false;
        caller->pendingIpc = nullptr;
        if (!deferWake)
            (void)scheduler.wakeThreadDirect(caller);
        if (outWokenCaller != nullptr)
            *outWokenCaller = caller;
        return IpcResult::Delivered;
    }

    /// @brief Remove one thread from both wait queues and clear its pending IPC pointers.
    /// @param thread Thread control block leaving the endpoint queues.
    /// @return True when either queue contained `thread`.
    constexpr bool unlinkThread(victorios::sched::ThreadControlBlock* thread) noexcept
    {
        if (thread == nullptr)
            return false;
        const bool removedSend = m_sendQueue.remove(thread);
        const bool removedRecv = m_recvQueue.remove(thread);
        if (removedSend || removedRecv) {
            thread->pendingSend = nullptr;
            thread->pendingIpc = nullptr;
            thread->waitingForReply = false;
            return true;
        }
        return false;
    }

private:
    /// @brief Bounded First-In, First-Out (FIFO) wait queue of blocked ThreadControlBlock pointers.
    struct ThreadQueue {
        /// @brief Circular array storing queued waiter pointers.
        victorios::sched::ThreadControlBlock* slots[kEndpointQueueCapacity] { };
        /// @brief Index of the next waiter returned by pop().
        size_t head { 0U };
        /// @brief Current count of queued waiter pointers.
        size_t count { 0U };

        /// @brief Check whether zero waiters are queued.
        /// @return True when count is zero.
        constexpr bool empty() const noexcept { return count == 0U; }

        /// @brief Check whether this queue reached kEndpointQueueCapacity.
        /// @return True when count is greater than or equal to kEndpointQueueCapacity.
        constexpr bool full() const noexcept { return count >= kEndpointQueueCapacity; }

        /// @brief Append a waiter pointer at the tail of the FIFO queue.
        /// @param thread Non-null ThreadControlBlock to enqueue.
        constexpr void push(victorios::sched::ThreadControlBlock* thread) noexcept
        {
            const size_t tail = (head + count) % kEndpointQueueCapacity;
            slots[tail] = thread;
            ++count;
        }

        /// @brief Remove and return the oldest waiter pointer at head.
        /// @return Front ThreadControlBlock pointer.
        constexpr victorios::sched::ThreadControlBlock* pop() noexcept
        {
            victorios::sched::ThreadControlBlock* front = slots[head];
            slots[head] = nullptr;
            head = (head + 1U) % kEndpointQueueCapacity;
            --count;
            return front;
        }

        /// @brief Pop the first waiter pinned to `cpuId` and idle off-CPU, else FIFO head.
        /// @param cpuId Logical `CPU` index of the calling client thread.
        /// @return Selected waiting receiver pointer.
        victorios::sched::ThreadControlBlock* popMatchingCpu(uint32_t cpuId) noexcept
        {
            if (count <= 1U)
                return pop();
            for (size_t i = 0U; i < count; ++i) {
                const size_t idx = (head + i) % kEndpointQueueCapacity;
                victorios::sched::ThreadControlBlock* entry = slots[idx];
                if (entry != nullptr && entry->affinityCpu == cpuId
                    && __atomic_load_n(&entry->onCpu, __ATOMIC_ACQUIRE) == 0U) {
                    for (size_t j = i; j + 1U < count; ++j) {
                        const size_t curIdx = (head + j) % kEndpointQueueCapacity;
                        const size_t nextIdx = (head + j + 1U) % kEndpointQueueCapacity;
                        slots[curIdx] = slots[nextIdx];
                    }
                    const size_t tailIdx = (head + count - 1U) % kEndpointQueueCapacity;
                    slots[tailIdx] = nullptr;
                    --count;
                    return entry;
                }
            }
            return pop();
        }

        /// @brief Remove every entry matching `thread` while preserving FIFO order.
        /// @param thread Waiter pointer to remove from this queue.
        /// @return True when at least one entry matched and was removed.
        constexpr bool remove(const victorios::sched::ThreadControlBlock* thread) noexcept
        {
            if (thread == nullptr || count == 0U)
                return false;
            victorios::sched::ThreadControlBlock* kept[kEndpointQueueCapacity] { };
            size_t keptCount = 0U;
            bool removed = false;
            for (size_t i = 0U; i < count; ++i) {
                const size_t idx = (head + i) % kEndpointQueueCapacity;
                victorios::sched::ThreadControlBlock* entry = slots[idx];
                slots[idx] = nullptr;
                if (entry == thread) {
                    removed = true;
                } else {
                    kept[keptCount++] = entry;
                }
            }
            for (size_t i = 0U; i < keptCount; ++i)
                slots[i] = kept[i];
            head = 0U;
            count = keptCount;
            return removed;
        }
    };

    /// @brief Validate sender pointer and any requested capability grant before queuing or delivery.
    /// @param sender Calling ThreadControlBlock.
    /// @param msg Outgoing message checked for transferCapSlot validity.
    /// @param canGrant True when sender capability includes kRightGrant.
    /// @return Delivered when valid, or an error IpcResult code.
    static IpcResult validateSendRequest(const victorios::sched::ThreadControlBlock* sender,
        const IpcMessage& msg, bool canGrant) noexcept
    {
        if (sender == nullptr || sender->tid == victorios::sched::kInvalidTid)
            return IpcResult::InvalidArg;
        if (msg.transferCapSlot == kInvalidCapSlot)
            return IpcResult::Delivered;
        if (!canGrant)
            return IpcResult::PermissionDenied;
        if (sender->rootCNode == nullptr || sender->rootCNode->lookup(msg.transferCapSlot) == nullptr
            || msg.recvCapSlot == kInvalidCapSlot)
            return IpcResult::InvalidArg;
        return IpcResult::Delivered;
    }

    /// @brief Copy message registers, stamp senderBadge, and optionally grant one capability slot.
    /// @param sender Sending ThreadControlBlock.
    /// @param src Source message buffer.
    /// @param senderBadge Kernel badge stamped onto dst.badge.
    /// @param canGrant True when sender holds kRightGrant.
    /// @param receiver Receiving ThreadControlBlock.
    /// @param dst Destination message buffer.
    /// @return Delivered on success, or PermissionDenied/InvalidArg on capability transfer failure.
    static IpcResult deliverMessage(const victorios::sched::ThreadControlBlock* sender,
        const IpcMessage& src, uint64_t senderBadge, bool canGrant,
        const victorios::sched::ThreadControlBlock* receiver, IpcMessage& dst) noexcept
    {
        dst = src;
        dst.badge = senderBadge;
        dst.senderTid = sender->tid;
        dst.senderTgid = sender->tgid != victorios::sched::kInvalidTid ? sender->tgid : sender->tid;
        if (src.transferCapSlot != kInvalidCapSlot) {
            if (!canGrant)
                return IpcResult::PermissionDenied;
            if (sender->rootCNode == nullptr || receiver->rootCNode == nullptr
                || !receiver->rootCNode->copy(src.recvCapSlot, *sender->rootCNode, src.transferCapSlot))
                return IpcResult::InvalidArg;
        }
        return IpcResult::Delivered;
    }

    /// @brief Kernel object identifier of this Endpoint.
    uint64_t m_id { 0ULL };
    /// @brief FIFO queue of threads blocked in send() or call().
    ThreadQueue m_sendQueue { };
    /// @brief FIFO queue of threads blocked in receive().
    ThreadQueue m_recvQueue { };
};

} // namespace victorios::ipc
