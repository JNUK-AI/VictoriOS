#pragma once

#include "victorios/ipc/CNode.hpp"
#include "victorios/sched/Scheduler.hpp"
#include "victorios/sched/Thread.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::ipc {

/// @brief Maximum concurrent blocked senders or receivers queued on one Endpoint.
inline constexpr size_t kEndpointQueueCapacity = 128U;

static_assert(sizeof(IpcMessage) == 72U, "IpcMessage ABI size mismatch");

/// @brief Status code returned by kernel Endpoint rendezvous operations.
/// @satisfies VICTORIOS-IPC-001-01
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

/// @brief Delivery metadata for Endpoint::send() operations.
/// @satisfies VICTORIOS-IPC-001-01
struct IpcSendOptions {
    /// @brief Kernel badge stamped onto the delivered message.
    uint64_t senderBadge { 0ULL };
    /// @brief True when the sender capability includes kRightGrant.
    bool canGrant { false };
    /// @brief Logical `CPU` index preferring a co-located waiting server worker.
    uint32_t callerCpuId { 0U };
};

/// @brief Delivery and handoff options for Endpoint::call() operations.
/// @satisfies VICTORIOS-IPC-001-01
struct IpcCallOptions {
    /// @brief Kernel badge stamped onto the request message.
    uint64_t senderBadge { 0ULL };
    /// @brief True when the caller capability includes kRightGrant.
    bool canGrant { false };
    /// @brief Logical `CPU` index preferring a co-located waiting server worker.
    uint32_t callerCpuId { 0U };
    /// @brief True to leave a matched receiver Blocked for direct kernel handoff.
    bool deferWake { false };
    /// @brief Optional output receiving the woken server thread for handoff.
    victorios::sched::ThreadControlBlock** outWokenReceiver { nullptr };
};

/// @brief Synchronous IPC rendezvous channel coordinating threads and CNode capability grants.
/// @satisfies VICTORIOS-IPC-001-01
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
    constexpr uint64_t id() const noexcept
    {
        return m_id;
    }

    /// @brief Return the count of blocked threads waiting in the send queue.
    /// @return Active sender waiter count.
    constexpr size_t sendWaiterCount() const noexcept
    {
        return m_sendQueue.count;
    }

    /// @brief Return the count of blocked threads waiting in the receive queue.
    /// @return Active receiver waiter count.
    constexpr size_t receiveWaiterCount() const noexcept
    {
        return m_recvQueue.count;
    }

    /// @brief Return true when the head queued sender requests a capability grant transfer.
    /// @return True when a waiting sender exists and specifies a valid `transferCapSlot`.
    constexpr bool frontSenderHasCapGrant() const noexcept
    {
        const victorios::sched::ThreadControlBlock* headSender = m_sendQueue.peekHead();
        return (headSender != nullptr) && (headSender->pendingSend != nullptr)
            && (headSender->pendingSend->transferCapSlot != kInvalidCapSlot);
    }

    /// @brief Send a message synchronously to a waiting receiver or block the sender.
    /// @param sender Calling ThreadControlBlock sending msg.
    /// @param msg Outgoing payload buffered or copied directly to a peer.
    /// @param opts Delivery badge, grant permission, and caller CPU affinity options.
    /// @param scheduler Active scheduler updated on block or wake transitions.
    /// @return Delivered, Blocked, or an error IpcResult code.
    IpcResult send(victorios::sched::ThreadControlBlock* sender, const IpcMessage& msg, IpcSendOptions opts,
        victorios::sched::Scheduler& scheduler) noexcept
    {
        const IpcResult preCheck = validateSendRequest(sender, msg, opts.canGrant);
        if (preCheck != IpcResult::Delivered)
            return preCheck;

        if (!m_recvQueue.empty()) {
            if (msg.transferCapSlot != kInvalidCapSlot) {
                const victorios::sched::ThreadControlBlock* peekRecv = m_recvQueue.peekMatchingCpu(opts.callerCpuId);
                const IpcResult grantCheck                           = canAcceptCapGrant(sender, msg, peekRecv);
                if (grantCheck != IpcResult::Delivered)
                    return grantCheck;
            }
            victorios::sched::ThreadControlBlock* receiver = m_recvQueue.popMatchingCpu(opts.callerCpuId);
            const IpcResult xfer = deliverMessage(sender, msg, opts, receiver, *receiver->pendingIpc);
            receiver->pendingIpc = nullptr;
            scheduler.wakeThread(receiver->tid);
            return xfer;
        }

        if (m_sendQueue.full())
            return IpcResult::QueueFull;

        sender->pendingSend         = &msg;
        sender->pendingSendBadge    = opts.senderBadge;
        sender->pendingSendCanGrant = opts.canGrant;
        sender->waitingForReply     = false;
        sender->awaitedServerTid    = victorios::sched::kInvalidTid;
        sender->ipcPeerExited       = false;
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
        if ((receiver == nullptr) || (receiver->tid == victorios::sched::kInvalidTid)
            || (receiver->state != victorios::sched::ThreadState::Running))
            return IpcResult::InvalidArg;

        if (!m_sendQueue.empty()) {
            victorios::sched::ThreadControlBlock* sender = m_sendQueue.pop();
            const IpcMessage& queuedMsg                  = *sender->pendingSend;
            const IpcSendOptions sendOpts {
                .senderBadge = sender->pendingSendBadge,
                .canGrant    = sender->pendingSendCanGrant,
            };
            const IpcResult xfer = deliverMessage(sender, queuedMsg, sendOpts, receiver, outMsg);
            sender->pendingSend  = nullptr;
            if ((xfer == IpcResult::Delivered) && sender->waitingForReply) {
                __atomic_store_n(&receiver->inflightSeq, receiver->inflightSeq + 1ULL, __ATOMIC_RELEASE);
                __atomic_store_n(&receiver->replyTargetTid, sender->tid, __ATOMIC_RELEASE);
                receiver->replyTargetPtr = sender;
                sender->awaitedServerTid = receiver->tid;
                sender->ipcPeerExited    = false;
            } else {
                if (sender->waitingForReply) {
                    sender->ipcPeerExited = true;
                }
                sender->waitingForReply  = false;
                sender->awaitedServerTid = victorios::sched::kInvalidTid;
                sender->pendingIpc       = nullptr;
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
    /// @param opts Delivery badge, grant permission, CPU affinity, and handoff options.
    /// @param scheduler Active scheduler updated on block or wake transitions.
    /// @return Blocked when queued or delivered, or an error IpcResult code.
    IpcResult call(victorios::sched::ThreadControlBlock* caller, const IpcMessage& reqMsg, IpcMessage& replyOut,
        IpcCallOptions opts, victorios::sched::Scheduler& scheduler) noexcept
    {
        if (opts.outWokenReceiver != nullptr)
            *opts.outWokenReceiver = nullptr;
        const IpcResult preCheck = validateSendRequest(caller, reqMsg, opts.canGrant);
        if (preCheck != IpcResult::Delivered)
            return preCheck;

        if (!m_recvQueue.empty())
            return deliverCallToReceiver(caller, reqMsg, replyOut, opts, scheduler);

        if (m_sendQueue.full())
            return IpcResult::QueueFull;

        caller->pendingSend         = &reqMsg;
        caller->pendingIpc          = &replyOut;
        caller->pendingSendBadge    = opts.senderBadge;
        caller->pendingSendCanGrant = opts.canGrant;
        caller->waitingForReply     = true;
        caller->awaitedServerTid    = victorios::sched::kInvalidTid;
        caller->ipcPeerExited       = false;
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
        victorios::sched::Scheduler& scheduler, victorios::sched::ThreadControlBlock** outWokenCaller = nullptr,
        bool deferWake = false) noexcept
    {
        if (outWokenCaller != nullptr)
            *outWokenCaller = nullptr;
        victorios::sched::ThreadControlBlock* caller = resolveReplyCaller(responder, scheduler);
        if (caller == nullptr)
            return IpcResult::NoWaiter;

        const IpcResult capStatus = transferReplyCapability(responder, caller, replyMsg);
        if (capStatus != IpcResult::Delivered)
            return capStatus;

        __atomic_store_n(&responder->replyTargetTid, victorios::sched::kInvalidTid, __ATOMIC_RELEASE);
        responder->replyTargetPtr = nullptr;
        IpcMessage* replyBuf      = caller->pendingIpc;
        *replyBuf                 = replyMsg;
        replyBuf->senderTid       = 0ULL;
        replyBuf->senderTgid      = 0ULL;
        caller->waitingForReply   = false;
        caller->awaitedServerTid  = victorios::sched::kInvalidTid;
        caller->pendingIpc        = nullptr;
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
            thread->pendingSend      = nullptr;
            thread->pendingIpc       = nullptr;
            thread->waitingForReply  = false;
            thread->awaitedServerTid = victorios::sched::kInvalidTid;
            return true;
        }
        return false;
    }

private:
    /// @brief Bounded First-In, First-Out (FIFO) wait queue of blocked ThreadControlBlock pointers.
    /// @satisfies VICTORIOS-IPC-001-01
    struct ThreadQueue {
        /// @brief Circular array storing queued waiter pointers.
        victorios::sched::ThreadControlBlock* slots[kEndpointQueueCapacity] {};
        /// @brief Index of the next waiter returned by pop().
        size_t head { 0U };
        /// @brief Current count of queued waiter pointers.
        size_t count { 0U };

        /// @brief Check whether zero waiters are queued.
        /// @return True when count is zero.
        constexpr bool empty() const noexcept
        {
            return count == 0U;
        }

        /// @brief Check whether this queue reached kEndpointQueueCapacity.
        /// @return True when count is greater than or equal to kEndpointQueueCapacity.
        constexpr bool full() const noexcept
        {
            return count >= kEndpointQueueCapacity;
        }

        /// @brief Append a waiter pointer at the tail of the FIFO queue.
        /// @param thread Non-null ThreadControlBlock to enqueue.
        // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores or mutates non-const thread handle
        constexpr void push(victorios::sched::ThreadControlBlock* thread) noexcept
        {
            const size_t tail = (head + count) % kEndpointQueueCapacity;
            slots[tail]       = thread;
            ++count;
        }

        /// @brief Remove and return the oldest waiter pointer at head.
        /// @return Front ThreadControlBlock pointer.
        constexpr victorios::sched::ThreadControlBlock* pop() noexcept
        {
            victorios::sched::ThreadControlBlock* front = slots[head];
            slots[head]                                 = nullptr;
            head                                        = (head + 1U) % kEndpointQueueCapacity;
            --count;
            return front;
        }

        /// @brief Inspect the oldest waiter at `head` without removing it.
        /// @return Head waiter pointer, or `nullptr` when empty.
        constexpr const victorios::sched::ThreadControlBlock* peekHead() const noexcept
        {
            return count > 0U ? slots[head] : nullptr;
        }

        /// @brief Inspect the waiter that `popMatchingCpu(cpuId)` would select without removing it.
        /// @param cpuId Logical `CPU` index of the calling client thread.
        /// @return Selected waiting receiver pointer, or nullptr when empty.
        victorios::sched::ThreadControlBlock* peekMatchingCpu(uint32_t cpuId) const noexcept
        {
            if (count == 0U)
                return nullptr;
            if (count > 1U) {
                for (size_t i = 0U; i < count; ++i) {
                    const size_t idx                            = (head + i) % kEndpointQueueCapacity;
                    victorios::sched::ThreadControlBlock* entry = slots[idx];
                    if ((entry != nullptr) && (entry->affinityCpu == cpuId)
                        && (__atomic_load_n(&entry->onCpu, __ATOMIC_ACQUIRE) == 0U))
                        return entry;
                }
            }
            return slots[head];
        }

        /// @brief Pop the first waiter pinned to `cpuId` and idle off-CPU, else FIFO head.
        /// @param cpuId Logical `CPU` index of the calling client thread.
        /// @return Selected waiting receiver pointer.
        victorios::sched::ThreadControlBlock* popMatchingCpu(uint32_t cpuId) noexcept
        {
            if (count <= 1U)
                return pop();
            for (size_t i = 0U; i < count; ++i) {
                const size_t idx                            = (head + i) % kEndpointQueueCapacity;
                victorios::sched::ThreadControlBlock* entry = slots[idx];
                if ((entry != nullptr) && (entry->affinityCpu == cpuId)
                    && (__atomic_load_n(&entry->onCpu, __ATOMIC_ACQUIRE) == 0U)) {
                    for (size_t j = i; j + 1U < count; ++j) {
                        const size_t curIdx  = (head + j) % kEndpointQueueCapacity;
                        const size_t nextIdx = (head + j + 1U) % kEndpointQueueCapacity;
                        slots[curIdx]        = slots[nextIdx];
                    }
                    const size_t tailIdx = (head + count - 1U) % kEndpointQueueCapacity;
                    slots[tailIdx]       = nullptr;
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
            if ((thread == nullptr) || (count == 0U))
                return false;
            victorios::sched::ThreadControlBlock* kept[kEndpointQueueCapacity] {};
            size_t keptCount = 0U;
            bool removed     = false;
            for (size_t i = 0U; i < count; ++i) {
                const size_t idx                            = (head + i) % kEndpointQueueCapacity;
                victorios::sched::ThreadControlBlock* entry = slots[idx];
                slots[idx]                                  = nullptr;
                if (entry == thread) {
                    removed = true;
                } else {
                    kept[keptCount++] = entry;
                }
            }
            for (size_t i = 0U; i < keptCount; ++i)
                slots[i] = kept[i];
            head  = 0U;
            count = keptCount;
            return removed;
        }
    };

    /// @brief Validate sender pointer and any requested capability grant before queuing or delivery.
    /// @param sender Calling ThreadControlBlock.
    /// @param msg Outgoing message checked for transferCapSlot validity.
    /// @param canGrant True when sender capability includes kRightGrant.
    /// @return Delivered when valid, or an error IpcResult code.
    static IpcResult validateSendRequest(
        const victorios::sched::ThreadControlBlock* sender, const IpcMessage& msg, bool canGrant) noexcept
    {
        if ((sender == nullptr) || (sender->tid == victorios::sched::kInvalidTid)
            || (sender->state != victorios::sched::ThreadState::Running))
            return IpcResult::InvalidArg;
        if (msg.transferCapSlot == kInvalidCapSlot)
            return IpcResult::Delivered;
        if (!canGrant)
            return IpcResult::PermissionDenied;
        if ((sender->rootCNode == nullptr) || (msg.transferCapSlot >= kCNodeSlots)
            || (msg.recvCapSlot == kInvalidCapSlot) || (msg.recvCapSlot >= kCNodeSlots))
            return IpcResult::InvalidArg;
        const Capability* const srcCap = asCNode(sender->rootCNode)->lookup(msg.transferCapSlot);
        if (srcCap == nullptr)
            return IpcResult::InvalidArg;
        if (!srcCap->hasRights(kRightGrant))
            return IpcResult::PermissionDenied;
        return IpcResult::Delivered;
    }

    /// @brief Verify that `receiver` can accept any requested capability grant before popping it.
    /// @param sender Sending ThreadControlBlock.
    /// @param msg Outgoing message containing optional transfer/receive slots.
    /// @param receiver Candidate waiting receiver thread.
    /// @return Delivered when eligible, or InvalidArg when destination slot cannot accept the grant.
    static IpcResult canAcceptCapGrant(const victorios::sched::ThreadControlBlock* sender, const IpcMessage& msg,
        const victorios::sched::ThreadControlBlock* receiver) noexcept
    {
        if (msg.transferCapSlot == kInvalidCapSlot)
            return IpcResult::Delivered;
        if ((sender == nullptr) || (receiver == nullptr) || (sender->rootCNode == nullptr)
            || (receiver->rootCNode == nullptr) || (msg.recvCapSlot >= kCNodeSlots)
            || (asCNode(receiver->rootCNode)->lookup(msg.recvCapSlot) != nullptr))
            return IpcResult::InvalidArg;
        return IpcResult::Delivered;
    }

    /// @brief Deliver a call request directly to a waiting receiver and block the caller.
    /// @param caller Calling ThreadControlBlock awaiting reply.
    /// @param reqMsg Request payload sent to the receiver.
    /// @param replyOut Destination buffer for the future reply.
    /// @param opts Delivery badge, grant permission, CPU affinity, and handoff options.
    /// @param scheduler Active scheduler updated on wake and block transitions.
    /// @return Blocked on success, or a capability delivery error.
    IpcResult deliverCallToReceiver(victorios::sched::ThreadControlBlock* caller, const IpcMessage& reqMsg,
        // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores reply into replyOut
        IpcMessage& replyOut, IpcCallOptions opts, victorios::sched::Scheduler& scheduler) noexcept
    {
        if (reqMsg.transferCapSlot != kInvalidCapSlot) {
            const victorios::sched::ThreadControlBlock* peekRecv = m_recvQueue.peekMatchingCpu(opts.callerCpuId);
            const IpcResult grantCheck                           = canAcceptCapGrant(caller, reqMsg, peekRecv);
            if (grantCheck != IpcResult::Delivered)
                return grantCheck;
        }
        victorios::sched::ThreadControlBlock* receiver = m_recvQueue.popMatchingCpu(opts.callerCpuId);
        const IpcSendOptions sendOpts {
            .senderBadge = opts.senderBadge,
            .canGrant    = opts.canGrant,
            .callerCpuId = opts.callerCpuId,
        };
        const IpcResult xfer = deliverMessage(caller, reqMsg, sendOpts, receiver, *receiver->pendingIpc);
        receiver->pendingIpc = nullptr;
        if (xfer != IpcResult::Delivered) {
            (void)scheduler.wakeThreadDirect(receiver);
            return xfer;
        }
        __atomic_store_n(&receiver->inflightSeq, receiver->inflightSeq + 1ULL, __ATOMIC_RELEASE);
        __atomic_store_n(&receiver->replyTargetTid, caller->tid, __ATOMIC_RELEASE);
        receiver->replyTargetPtr = caller;
        caller->pendingIpc       = &replyOut;
        caller->waitingForReply  = true;
        caller->awaitedServerTid = receiver->tid;
        caller->ipcPeerExited    = false;
        if (!opts.deferWake)
            (void)scheduler.wakeThreadDirect(receiver);
        scheduler.blockThread(caller);
        if (opts.outWokenReceiver != nullptr)
            *opts.outWokenReceiver = receiver;
        return IpcResult::Blocked;
    }

    /// @brief Resolve and validate the blocked caller waiting for a server reply.
    /// @param responder Server ThreadControlBlock holding reply target metadata.
    /// @param scheduler Active scheduler used as fallback lookup.
    /// @return Blocked caller pointer, or nullptr when no valid waiter exists.
    static victorios::sched::ThreadControlBlock* resolveReplyCaller(
        victorios::sched::ThreadControlBlock* responder, victorios::sched::Scheduler& scheduler) noexcept
    {
        if ((responder == nullptr) || (responder->replyTargetTid == victorios::sched::kInvalidTid))
            return nullptr;

        victorios::sched::ThreadControlBlock* caller = responder->replyTargetPtr;
        if ((caller == nullptr) || (caller->tid != responder->replyTargetTid))
            caller = scheduler.findThread(responder->replyTargetTid);
        if ((caller == nullptr) || (caller->state != victorios::sched::ThreadState::Blocked) || !caller->waitingForReply
            || (caller->pendingIpc == nullptr)) {
            responder->replyTargetTid = victorios::sched::kInvalidTid;
            responder->replyTargetPtr = nullptr;
            return nullptr;
        }
        return caller;
    }

    /// @brief Validate and clear an existing reply destination slot when safe to overwrite.
    /// @param dstCNode Receiving thread's root capability node.
    /// @param recvSlot Destination capability slot index.
    /// @param isProtectedServer True when the receiver is a privileged system server relay.
    /// @return True when `recvSlot` is empty or cleared for overwrite.
    static bool prepareReplySlot(CNode& dstCNode, uint32_t recvSlot, bool isProtectedServer) noexcept
    {
        const Capability* existing = dstCNode.lookup(recvSlot);
        if (existing == nullptr)
            return true;
        if ((existing->kind != CapabilityKind::MemoryFrame) || (!isProtectedServer && existing->hasRights(kRightGrant)))
            return false;
        (void)dstCNode.revoke(recvSlot);
        return true;
    }

    /// @brief Compute attenuated reply capability rights honouring `pledge` ceilings.
    /// @param responder Server thread granting the capability.
    /// @param caller Receiving caller thread.
    /// @param src Source capability descriptor.
    /// @param outRights Output attenuated rights mask.
    /// @return True when non-zero rights remain permitted.
    static bool computeReplyTargetRights(const victorios::sched::ThreadControlBlock* responder,
        const victorios::sched::ThreadControlBlock* caller, const Capability& src, uint32_t& outRights) noexcept
    {
        uint32_t rights = caller->isProtectedServer ? src.rights.mask : (src.rights.mask & ~kRightGrant);
        if (responder->pledgeLocked) {
            rights &= responder->pledgeCapRightsCeiling;
            if ((responder->pledgeCapRightsCeiling == 0U) || (rights == 0U))
                return false;
        }
        outRights = rights;
        return true;
    }

    /// @brief Delegate an optional attenuated capability during Endpoint::reply().
    /// @param responder Server ThreadControlBlock granting the capability.
    /// @param caller Blocked caller ThreadControlBlock receiving the capability.
    /// @param replyMsg Reply payload specifying source and destination capability slots.
    /// @return Delivered when valid or unneeded, or an error IpcResult code.
    static IpcResult transferReplyCapability(const victorios::sched::ThreadControlBlock* responder,
        const victorios::sched::ThreadControlBlock* caller, const IpcMessage& replyMsg) noexcept
    {
        if (replyMsg.transferCapSlot == kInvalidCapSlot)
            return IpcResult::Delivered;
        if ((responder->rootCNode == nullptr) || (caller->rootCNode == nullptr)
            || (replyMsg.recvCapSlot == kInvalidCapSlot))
            return IpcResult::InvalidArg;
        const Capability* src = asCNode(responder->rootCNode)->lookup(replyMsg.transferCapSlot);
        if (src == nullptr)
            return IpcResult::InvalidArg;
        uint32_t targetRights = 0U;
        if (!src->hasRights(kRightGrant) || !computeReplyTargetRights(responder, caller, *src, targetRights))
            return IpcResult::PermissionDenied;
        const Capability delegated = src->mint(targetRights, 0ULL);
        if (!delegated.isValid())
            return IpcResult::PermissionDenied;
        CNode* dstCNode = asCNode(caller->rootCNode);
        if (!prepareReplySlot(*dstCNode, replyMsg.recvCapSlot, caller->isProtectedServer))
            return IpcResult::InvalidArg;
        return dstCNode->mint(
                   replyMsg.recvCapSlot, *asCNode(responder->rootCNode), replyMsg.transferCapSlot, targetRights, 0ULL)
            ? IpcResult::Delivered
            : IpcResult::InvalidArg;
    }

    /// @brief Transfer one capability slot honouring grant rights and sender `pledge` ceiling.
    /// @param sender Sending ThreadControlBlock.
    /// @param receiver Receiving ThreadControlBlock.
    /// @param src Source message carrying slot indices.
    /// @param canGrant True when the endpoint capability allows granting.
    /// @return Delivered on success, or PermissionDenied/InvalidArg on failure.
    static IpcResult deliverCapSlot(const victorios::sched::ThreadControlBlock* sender,
        const victorios::sched::ThreadControlBlock* receiver, const IpcMessage& src, bool canGrant) noexcept
    {
        if (!canGrant)
            return IpcResult::PermissionDenied;
        if ((sender->rootCNode == nullptr) || (receiver->rootCNode == nullptr) || (src.recvCapSlot == kInvalidCapSlot))
            return IpcResult::InvalidArg;
        CNode* const srcNode           = asCNode(sender->rootCNode);
        CNode* const dstNode           = asCNode(receiver->rootCNode);
        const Capability* const srcCap = srcNode->lookup(src.transferCapSlot);
        if (srcCap == nullptr)
            return IpcResult::InvalidArg;
        uint32_t targetRights = 0U;
        if (!srcCap->hasRights(kRightGrant) || !computeReplyTargetRights(sender, receiver, *srcCap, targetRights))
            return IpcResult::PermissionDenied;
        return dstNode->mint(src.recvCapSlot, *srcNode, src.transferCapSlot, targetRights, 0ULL)
            ? IpcResult::Delivered
            : IpcResult::InvalidArg;
    }

    /// @brief Copy message registers, stamp senderBadge, and optionally grant one capability slot.
    /// @param sender Sending ThreadControlBlock.
    /// @param src Source message buffer.
    /// @param opts Delivery badge and grant permission metadata.
    /// @param receiver Receiving ThreadControlBlock.
    /// @param dst Destination message buffer.
    /// @return Delivered on success, or PermissionDenied/InvalidArg on capability transfer failure.
    static IpcResult deliverMessage(const victorios::sched::ThreadControlBlock* sender, const IpcMessage& src,
        IpcSendOptions opts, const victorios::sched::ThreadControlBlock* receiver, IpcMessage& dst) noexcept
    {
        dst            = src;
        dst.badge      = opts.senderBadge;
        dst.senderTid  = sender->tid;
        dst.senderTgid = sender->tgid != victorios::sched::kInvalidTid ? sender->tgid : sender->tid;
        if (src.transferCapSlot != kInvalidCapSlot)
            return deliverCapSlot(sender, receiver, src, opts.canGrant);
        return IpcResult::Delivered;
    }

    /// @brief Kernel object identifier of this Endpoint.
    uint64_t m_id { 0ULL };
    /// @brief FIFO queue of threads blocked in send() or call().
    ThreadQueue m_sendQueue {};
    /// @brief FIFO queue of threads blocked in receive().
    ThreadQueue m_recvQueue {};
};

} // namespace victorios::ipc
