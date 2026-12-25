#pragma once

#include "victorios/sched/Thread.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sched {

/// @brief POSIX `SCHED_OTHER` cooperative policy constant.
inline constexpr int32_t kSchedOther = 0;
/// @brief POSIX `SCHED_FIFO` first-in-first-out real-time policy constant.
inline constexpr int32_t kSchedFifo = 1;
/// @brief POSIX `SCHED_RR` round-robin real-time policy constant.
inline constexpr int32_t kSchedRr = 2;
/// @brief POSIX `SCHED_SPORADIC` sporadic-server policy constant (mapped to round-robin here).
inline constexpr int32_t kSchedSporadic = 4;
/// @brief Maximum POSIX scheduling priority value.
inline constexpr int32_t kSchedPriorityMax = 99;

/// @brief Compute the effective scheduling priority of a thread.
/// @param t Thread control block to inspect.
/// @return `schedPriority` clamped to `[1, 99]` for real-time policies, or `0` for `SCHED_OTHER`.
constexpr int32_t effectivePriority(const ThreadControlBlock& t) noexcept
{
    if ((t.schedPolicy != kSchedFifo) && (t.schedPolicy != kSchedRr) && (t.schedPolicy != kSchedSporadic))
        return 0;
    if (t.schedPriority < 1)
        return 1;
    return t.schedPriority > kSchedPriorityMax ? kSchedPriorityMax : t.schedPriority;
}

/// @brief Maximum runnable threads stored in one per-CPU run queue.
inline constexpr size_t kMaxPerCpuRunQueue = 32U;

/// @brief Maximum logical CPU run queues supported by `Scheduler`.
inline constexpr size_t kMaxSchedulerCpus = 16U;

/// @brief Fixed-capacity per-CPU ready queue supporting priority selection and work stealing.
struct PerCpuRunQueue {
    /// @brief Runnable thread pointers queued for this logical CPU.
    ThreadControlBlock* items[kMaxPerCpuRunQueue] { };
    /// @brief Active entry count inside `items`.
    size_t count { 0U };

    /// @brief Append `thread` to this queue when absent and within capacity.
    /// @param thread Ready non-null thread control block pointer.
    /// @return True when queued or already present, or false when full or null.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores or mutates non-const thread handle
    bool enqueue(ThreadControlBlock* thread) noexcept
    {
        if (thread == nullptr)
            return false;
        for (size_t i = 0U; i < count; ++i) {
            if (items[i] == thread)
                return true;
        }
        if (count >= kMaxPerCpuRunQueue)
            return false;
        items[count++] = thread;
        return true;
    }

    /// @brief Remove `thread` from this queue preserving remaining order.
    /// @param thread Thread control block pointer to remove.
    /// @return True when found and removed, or false when absent.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores or mutates non-const thread handle
    bool remove(ThreadControlBlock* thread) noexcept
    {
        if (thread == nullptr)
            return false;
        for (size_t i = 0U; i < count; ++i) {
            if (items[i] == thread) {
                for (size_t j = i; j + 1U < count; ++j)
                    items[j] = items[j + 1U];
                items[--count] = nullptr;
                return true;
            }
        }
        return false;
    }

    /// @brief Check whether a queued thread can run on `targetCpu`.
    /// @param c Candidate thread control block.
    /// @param selfPrev Outgoing thread on the calling CPU permitted while `onCpu` is set.
    /// @param allowServers False on AP cores to keep Ring-3 system servers on CPU 0.
    /// @param targetCpu Logical CPU index used to enforce `fpuOwnerCpu` pinning.
    /// @return True when `c` is ready and eligible to run on `targetCpu`.
    static bool isRunnableOnCpu(
        const ThreadControlBlock* c, const ThreadControlBlock* selfPrev, bool allowServers, uint32_t targetCpu) noexcept
    {
        if ((c == nullptr) || (c->state != ThreadState::Ready) || c->stoppedBySignal || c->isCpuIdle)
            return false;
        if (!allowServers && c->pinToBsp)
            return false;
        if ((c->fpuOwnerCpu >= 0) && (static_cast<uint32_t>(c->fpuOwnerCpu) != targetCpu))
            return false;
        return (__atomic_load_n(&c->onCpu, __ATOMIC_ACQUIRE) == 0U) || (c == selfPrev);
    }

    /// @brief Pop the highest-priority runnable thread matching optional `preferred`.
    /// @param preferred Optional preferred handoff target.
    /// @param selfPrev Outgoing thread on the calling CPU permitted even while `onCpu` is set.
    /// @param allowServers False on `AP` cores to keep Ring-3 system servers pinned to CPU `0`.
    /// @param targetCpu Logical `CPU` index used to enforce `fpuOwnerCpu` pinning.
    /// @return Selected ready thread pointer, or `nullptr` when none runnable.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - returns mutable preferred thread ptr
    ThreadControlBlock* dequeueHighest(ThreadControlBlock* preferred = nullptr, ThreadControlBlock* selfPrev = nullptr,
        bool allowServers = true, uint32_t targetCpu = 0U) noexcept
    {
        if (count == 0U)
            return nullptr;
        int32_t bestPrio = -1;
        size_t bestIdx   = count;
        for (size_t i = 0U; i < count; ++i) {
            ThreadControlBlock* c = items[i];
            if (!isRunnableOnCpu(c, selfPrev, allowServers, targetCpu))
                continue;
            const int32_t p = effectivePriority(*c);
            if ((p > bestPrio) || ((p == bestPrio) && (c == preferred))) {
                bestPrio = p;
                bestIdx  = i;
            }
        }
        if (bestIdx >= count)
            return nullptr;
        ThreadControlBlock* chosen = items[bestIdx];
        for (size_t j = bestIdx; j + 1U < count; ++j)
            items[j] = items[j + 1U];
        items[--count] = nullptr;
        return chosen;
    }

    /// @brief Steal one non-server ready thread from the tail of this queue.
    /// @return Stolen thread pointer, or `nullptr` when no stealable thread exists.
    ThreadControlBlock* stealOne() noexcept
    {
        for (size_t step = 0U; step < count; ++step) {
            const size_t i        = count - 1U - step;
            ThreadControlBlock* c = items[i];
            if ((c == nullptr) || (c->state != ThreadState::Ready) || c->stoppedBySignal || c->pinToBsp || c->isCpuIdle
                || (c->fpuOwnerCpu >= 0) || (__atomic_load_n(&c->onCpu, __ATOMIC_ACQUIRE) != 0U)) {
                continue;
            }
            for (size_t j = i; j + 1U < count; ++j)
                items[j] = items[j + 1U];
            items[--count] = nullptr;
            return c;
        }
        return nullptr;
    }
};

/// @brief Fixed-capacity round-robin thread scheduler without heap allocations.
class Scheduler {
public:
    /// @brief Construct an uninitialized Scheduler with zero registered threads.
    constexpr Scheduler() noexcept = default;

    /// @brief Initialise the scheduler with an active bootstrap or idle thread.
    /// @param idleThread Valid ThreadControlBlock that runs when no worker thread is ready.
    /// @return True when idleThread is valid, or false on invalid input.
    bool initialize(ThreadControlBlock* idleThread) noexcept
    {
        if ((idleThread == nullptr) || (idleThread->tid == kInvalidTid))
            return false;

        for (size_t i = 0U; i < kMaxThreads; ++i)
            m_threads[i] = nullptr;
        for (size_t c = 0U; c < kMaxSchedulerCpus; ++c) {
            m_runQueues[c].count = 0U;
            for (size_t j = 0U; j < kMaxPerCpuRunQueue; ++j)
                m_runQueues[c].items[j] = nullptr;
        }

        idleThread->state      = ThreadState::Running;
        idleThread->isCpuIdle  = true;
        idleThread->schedIndex = 0U;
        __atomic_store_n(&idleThread->onCpu, 1U, __ATOMIC_RELEASE);
        m_threads[0]        = idleThread;
        m_idleThread        = idleThread;
        m_cpuIdleThreads[0] = idleThread;
        m_cpuCurrent[0]     = idleThread;
        for (size_t c = 1U; c < kMaxSchedulerCpus; ++c)
            m_cpuCurrent[c] = m_cpuIdleThreads[c];
        m_count        = 1U;
        m_currentIndex = 0U;
        m_switchCount  = 0ULL;
        return true;
    }

    /// @brief Register a ready thread inside the round-robin run queue.
    /// @param thread ThreadControlBlock pointer with unique non-zero tid.
    /// @return True when added cleanly, or false on invalid, duplicate, or full table.
    bool addThread(ThreadControlBlock* thread) noexcept
    {
        if ((m_idleThread == nullptr) || (thread == nullptr) || (thread->tid == kInvalidTid))
            return false;
        if (m_count >= kMaxThreads)
            return false;
        for (size_t i = 0U; i < m_count; ++i) {
            if ((m_threads[i] == thread) || (m_threads[i]->tid == thread->tid))
                return false;
        }
        thread->state        = ThreadState::Ready;
        thread->schedIndex   = m_count;
        m_threads[m_count++] = thread;
        (void)m_runQueues[thread->affinityCpu % m_cpuCount].enqueue(thread);
        return true;
    }

    /// @brief Select the next runnable thread using round-robin order.
    /// @param voluntaryYield True when the caller yields voluntarily.
    /// @param preferred Optional ready thread favoured for direct `IPC` handoff.
    /// @return Pointer to the selected Running thread, or nullptr when uninitialized.
    ThreadControlBlock* scheduleNext(bool voluntaryYield = false, ThreadControlBlock* preferred = nullptr) noexcept
    {
        if ((m_idleThread == nullptr) || (m_count == 0U))
            return nullptr;

        ThreadControlBlock* prev = m_threads[m_currentIndex];
        if ((prev->state == ThreadState::Running) && (prev != m_idleThread))
            prev->state = ThreadState::Ready;

        const int32_t bestPrio = findHighestReadyPriority();
        if (bestPrio < 0)
            return dispatchOnBsp(m_idleThread, prev, 0U);

        if (shouldRetainFifo(prev, voluntaryYield, bestPrio))
            return dispatchOnBsp(prev, prev, m_currentIndex);

        const size_t prefIdx = findPreferredReadyIndex(preferred, bestPrio);
        if (prefIdx < m_count)
            return dispatchOnBsp(m_threads[prefIdx], prev, prefIdx);

        const size_t rrIdx = findRoundRobinReadyIndex(bestPrio);
        if (rrIdx < m_count)
            return dispatchOnBsp(m_threads[rrIdx], prev, rrIdx);

        return dispatchOnBsp(m_idleThread, prev, 0U);
    }

    /// @brief Transition a specific running non-idle thread to Blocked.
    /// @param thread Running thread control block to block.
    /// @return True when `thread` moved to Blocked, or false for idle or invalid threads.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool blockThread(ThreadControlBlock* thread) noexcept
    {
        if ((m_idleThread == nullptr) || (thread == nullptr) || thread->isCpuIdle || (thread == m_idleThread)
            || (thread->state != ThreadState::Running))
            return false;
        thread->state = ThreadState::Blocked;
        return true;
    }

    /// @brief Transition the current non-idle thread to Blocked.
    /// @return True when the current thread moved to Blocked, or false for the idle thread.
    bool blockCurrent() noexcept
    {
        return blockThread(currentThread());
    }

    /// @brief Move a Blocked thread pointer back to Ready in `O(1)` without scanning `m_threads`.
    /// @param candidate Blocked thread control block pointer.
    /// @return True when `candidate` transitioned to Ready and was enqueued.
    bool wakeThreadDirect(ThreadControlBlock* candidate) noexcept
    {
        if ((m_idleThread == nullptr) || (candidate == nullptr) || (candidate->tid == kInvalidTid)
            || (candidate->state != ThreadState::Blocked))
            return false;
        candidate->state         = ThreadState::Ready;
        const uint32_t targetCpu = candidate->pinToBsp
            ? 0U
            : (candidate->fpuOwnerCpu >= 0 ? static_cast<uint32_t>(candidate->fpuOwnerCpu) : candidate->affinityCpu);
        candidate->affinityCpu   = targetCpu % m_cpuCount;
        (void)m_runQueues[candidate->affinityCpu].enqueue(candidate);
        return true;
    }

    /// @brief Move a Blocked thread matching tid back to Ready.
    /// @param tid Thread identifier of the blocked thread.
    /// @return True when a blocked thread was found and marked Ready.
    bool wakeThread(uint64_t tid) noexcept
    {
        if ((m_idleThread == nullptr) || (tid == kInvalidTid))
            return false;
        for (size_t i = 0U; i < m_count; ++i) {
            if (m_threads[i]->tid == tid)
                return wakeThreadDirect(m_threads[i]);
        }
        return false;
    }

    /// @brief Perform an `O(1)` direct-switch `IPC` handoff from `prev` to blocked `next` on `cpuId`.
    /// @param cpuId Logical `CPU` index performing the handoff.
    /// @param prev Outgoing Running thread blocking in `IPC`.
    /// @param next Blocked peer thread ready to receive the CPU directly.
    /// @return True when handoff completed, or false when caller must fall back to run queues.
    bool directHandoff(uint32_t cpuId, ThreadControlBlock* prev, ThreadControlBlock* next) noexcept
    {
        const uint32_t target = cpuId % m_cpuCount;
        if (!isHandoffEligible(target, prev, next))
            return false;
        if (hasHigherPriorityQueued(target, prev, next, effectivePriority(*next)))
            return false;

        if ((prev->state == ThreadState::Running) && !prev->isCpuIdle)
            prev->state = ThreadState::Blocked;
        next->state       = ThreadState::Running;
        next->affinityCpu = next->pinToBsp ? 0U : target;
        __atomic_store_n(&next->onCpu, 1U, __ATOMIC_RELEASE);
        ++next->ticksRun;
        m_cpuCurrent[target] = next;
        if ((target == 0U) && (next->schedIndex < m_count) && (m_threads[next->schedIndex] == next))
            m_currentIndex = next->schedIndex;
        ++m_switchCount;
        return true;
    }

    /// @brief Mark a specific non-idle thread as Exited and store its exit code.
    /// @param thread Thread control block to stop.
    /// @param exitCode Numeric exit status returned by the thread.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void exitThread(ThreadControlBlock* thread, int64_t exitCode) noexcept
    {
        if ((m_idleThread == nullptr) || (thread == nullptr) || thread->isCpuIdle || (thread == m_idleThread))
            return;
        thread->exitCode        = exitCode;
        thread->replyTargetTid  = kInvalidTid;
        thread->replyTargetPtr  = nullptr;
        thread->waitingForChild = false;
        thread->state           = ThreadState::Exited;
    }

    /// @brief Mark the current non-idle thread as Exited and store its exit code.
    /// @param exitCode Numeric exit status returned by the thread.
    void exitCurrent(int64_t exitCode) noexcept
    {
        exitThread(currentThread(), exitCode);
    }

    /// @brief Look up a registered thread by its thread identifier.
    /// @param tid Non-zero thread identifier to search.
    /// @return Pointer to matching ThreadControlBlock, or nullptr when absent.
    ThreadControlBlock* findThread(uint64_t tid) const noexcept
    {
        if ((m_idleThread == nullptr) || (tid == kInvalidTid))
            return nullptr;
        for (size_t i = 0U; i < m_count; ++i) {
            if (m_threads[i]->tid == tid)
                return m_threads[i];
        }
        return nullptr;
    }

    /// @brief Remove a non-idle Exited thread matching tid to free its scheduler slot.
    /// @param tid Non-zero thread identifier of an exited thread.
    /// @param allowCurrent True to also remove the currently running (exiting) thread.
    /// @return True when removed cleanly, or false when absent, active, or idle.
    bool removeExitedThread(uint64_t tid, bool allowCurrent = false) noexcept
    {
        if ((m_idleThread == nullptr) || (tid == kInvalidTid) || (tid == m_idleThread->tid))
            return false;
        for (size_t i = 0U; i < m_count; ++i) {
            if (m_threads[i]->tid != tid)
                continue;
            if (m_threads[i]->state != ThreadState::Exited)
                return false;
            if (!allowCurrent
                && ((i == m_currentIndex) || (__atomic_load_n(&m_threads[i]->onCpu, __ATOMIC_ACQUIRE) != 0U)))
                return false;
            compactRemovedSlot(i, allowCurrent);
            return true;
        }
        return false;
    }

    /// @brief Find the first Exited or Blocked/Ready child belonging to parentTid.
    /// @param parentTid Calling parent thread identifier.
    /// @param targetTid Specific child thread identifier, or kInvalidTid to match any child.
    /// @param outHasRunning Output set to true when at least one matching child still runs or blocks.
    /// @return Pointer to an un-reaped Exited child thread block, or nullptr when none exited yet.
    ThreadControlBlock* findChildStatus(uint64_t parentTid, uint64_t targetTid, bool& outHasRunning) const noexcept
    {
        outHasRunning = false;
        if ((m_idleThread == nullptr) || (parentTid == kInvalidTid))
            return nullptr;
        for (size_t i = 0U; i < m_count; ++i) {
            ThreadControlBlock* t = m_threads[i];
            if ((t->parentTid != parentTid) || t->reaped)
                continue;
            if ((targetTid != kInvalidTid) && (t->tid != targetTid))
                continue;
            if (t->state == ThreadState::Exited)
                return t;
            if (t->state != ThreadState::Unused)
                outHasRunning = true;
        }
        return nullptr;
    }

    /// @brief Return the currently scheduled ThreadControlBlock.
    /// @return Current thread pointer, or nullptr when uninitialized.
    ThreadControlBlock* currentThread() const noexcept
    {
        if (m_idleThread == nullptr)
            return nullptr;
        return m_threads[m_currentIndex];
    }

    /// @brief Count how many non-idle threads are currently Ready.
    /// @return Number of runnable Ready worker threads.
    size_t readyCount() const noexcept
    {
        size_t count = 0U;
        for (size_t i = 0U; i < m_count; ++i) {
            if ((m_threads[i] != m_idleThread) && (m_threads[i]->state == ThreadState::Ready))
                ++count;
        }
        return count;
    }

    /// @brief Return total threads registered in the scheduler including the idle thread.
    /// @return Registered thread count.
    size_t threadCount() const noexcept
    {
        return m_count;
    }

    /// @brief Return a registered thread pointer by internal slot index.
    /// @param idx Zero-based index smaller than threadCount().
    /// @return Pointer to ThreadControlBlock, or nullptr when out of bounds.
    ThreadControlBlock* threadAt(size_t idx) const noexcept
    {
        return idx < m_count ? m_threads[idx] : nullptr;
    }

    /// @brief Return total context switches performed between distinct threads.
    /// @return Switch count across scheduleNext() calls.
    uint64_t contextSwitchCount() const noexcept
    {
        return m_switchCount;
    }

    /// @brief Configure the active logical CPU count for per-CPU run-queue routing.
    /// @param cpuCount Logical CPU count clamped to `[1, kMaxSchedulerCpus]`.
    void setCpuCount(uint32_t cpuCount) noexcept
    {
        if (cpuCount == 0U)
            m_cpuCount = 1U;
        else
            m_cpuCount = cpuCount > kMaxSchedulerCpus ? static_cast<uint32_t>(kMaxSchedulerCpus) : cpuCount;
    }

    /// @brief Register the dedicated idle thread for logical CPU `cpuId`.
    /// @param cpuId Target logical CPU index smaller than `kMaxSchedulerCpus`.
    /// @param idleThread Valid ThreadControlBlock used when `cpuId` has no runnable work.
    /// @return True when registered cleanly, or false on invalid input.
    bool setCpuIdleThread(uint32_t cpuId, ThreadControlBlock* idleThread) noexcept
    {
        if ((cpuId >= kMaxSchedulerCpus) || (idleThread == nullptr) || (idleThread->tid == kInvalidTid))
            return false;
        idleThread->isCpuIdle = true;
        idleThread->state     = ThreadState::Running;
        __atomic_store_n(&idleThread->onCpu, 1U, __ATOMIC_RELEASE);
        m_cpuIdleThreads[cpuId] = idleThread;
        m_cpuCurrent[cpuId]     = idleThread;
        return true;
    }

    /// @brief Return the thread currently executing on logical CPU `cpuId`.
    /// @param cpuId Logical CPU index to inspect.
    /// @return Active thread pointer for `cpuId`, or `nullptr` when uninitialized.
    ThreadControlBlock* currentThreadForCpu(uint32_t cpuId) const noexcept
    {
        if (m_idleThread == nullptr)
            return nullptr;
        const uint32_t target = cpuId % m_cpuCount;
        if (m_cpuCurrent[target] != nullptr)
            return m_cpuCurrent[target];
        return m_cpuIdleThreads[target] != nullptr ? m_cpuIdleThreads[target] : m_idleThread;
    }

    /// @brief Enqueue a ready thread onto the run queue of logical CPU `cpuId`.
    /// @param cpuId Target logical CPU index.
    /// @param thread Ready thread control block pointer.
    /// @return True when queued cleanly, or false on invalid input or full queue.
    bool enqueueReadyOnCpu(uint32_t cpuId, ThreadControlBlock* thread) noexcept
    {
        if ((thread == nullptr) || (thread == m_idleThread) || thread->isCpuIdle)
            return false;
        const uint32_t target = thread->pinToBsp ? 0U : (cpuId % m_cpuCount);
        thread->affinityCpu   = target;
        return m_runQueues[target].enqueue(thread);
    }

    /// @brief Steal one ready non-server thread from `srcCpu` to `dstCpu`.
    /// @param dstCpu Destination logical CPU index.
    /// @param srcCpu Source logical CPU index.
    /// @return Stolen thread pointer now queued on `dstCpu`, or `nullptr`.
    ThreadControlBlock* stealReadyThread(uint32_t dstCpu, uint32_t srcCpu) noexcept
    {
        const uint32_t dst = dstCpu % m_cpuCount;
        const uint32_t src = srcCpu % m_cpuCount;
        if (dst == src)
            return nullptr;
        ThreadControlBlock* stolen = m_runQueues[src].stealOne();
        if (stolen == nullptr)
            return nullptr;
        if (!m_runQueues[dst].enqueue(stolen)) {
            (void)m_runQueues[src].enqueue(stolen);
            return nullptr;
        }
        stolen->affinityCpu = dst;
        return stolen;
    }

    /// @brief Select the next runnable thread for `cpuId`, stealing work when empty.
    /// @param cpuId Logical CPU index selecting the next thread.
    /// @param voluntaryYield True when the outgoing thread yields voluntarily.
    /// @param preferred Optional preferred handoff target.
    /// @return Selected runnable thread, or the CPU idle thread when none ready.
    ThreadControlBlock* scheduleNextForCpu(
        uint32_t cpuId, bool voluntaryYield = false, ThreadControlBlock* preferred = nullptr) noexcept
    {
        if ((m_idleThread == nullptr) || (m_count == 0U))
            return nullptr;

        const uint32_t target       = cpuId % m_cpuCount;
        ThreadControlBlock* cpuIdle = m_cpuIdleThreads[target] != nullptr ? m_cpuIdleThreads[target] : m_idleThread;
        ThreadControlBlock* prev    = m_cpuCurrent[target] != nullptr ? m_cpuCurrent[target] : cpuIdle;
        requeueOutgoingThread(target, cpuIdle, prev);

        if (canRetainFifoOnCpu(target, cpuIdle, prev, voluntaryYield)) {
            (void)m_runQueues[target].remove(prev);
            return activateOnCpu(target, prev, prev);
        }

        ThreadControlBlock* chosen = m_runQueues[target].dequeueHighest(preferred, prev, target == 0U, target);
        if (voluntaryYield && (chosen == prev)) {
            ThreadControlBlock* stolen = stealFromPeerCpu(target);
            if (stolen != nullptr) {
                (void)m_runQueues[target].enqueue(prev);
                chosen = stolen;
            }
        }
        if (chosen == nullptr)
            chosen = stealFromPeerCpu(target);
        if (chosen == nullptr)
            chosen = scanFallbackReady(target, prev, preferred);
        if (chosen != nullptr)
            return activateOnCpu(target, chosen, prev);
        return activateIdleOnCpu(target, cpuIdle, prev);
    }

    /// @brief Return the queued entry count on logical CPU `cpuId`.
    /// @param cpuId Logical CPU index.
    /// @return Active queued entry count.
    size_t cpuQueueCount(uint32_t cpuId) const noexcept
    {
        return m_runQueues[cpuId % m_cpuCount].count;
    }

private:
    /// @brief Find the highest effective priority among ready non-idle threads.
    /// @return Maximum priority, or `-1` when no worker thread is ready.
    int32_t findHighestReadyPriority() const noexcept
    {
        int32_t bestPrio = -1;
        for (size_t i = 0U; i < m_count; ++i) {
            const ThreadControlBlock* c = m_threads[i];
            if ((c == m_idleThread) || (c->state != ThreadState::Ready) || c->stoppedBySignal)
                continue;
            const int32_t p = effectivePriority(*c);
            if (p > bestPrio)
                bestPrio = p;
        }
        return bestPrio;
    }

    /// @brief Check whether a `SCHED_FIFO` thread retains execution on CPU 0.
    /// @param prev Outgoing thread control block.
    /// @param voluntaryYield True when the thread yielded voluntarily.
    /// @param bestPrio Highest ready priority in the scheduler.
    /// @return True when `prev` remains selected.
    bool shouldRetainFifo(const ThreadControlBlock* prev, bool voluntaryYield, int32_t bestPrio) const noexcept
    {
        return !voluntaryYield && (prev != m_idleThread) && (prev->state == ThreadState::Ready)
            && !prev->stoppedBySignal && (prev->schedPolicy == kSchedFifo) && (effectivePriority(*prev) == bestPrio);
    }

    /// @brief Locate the table slot of a preferred handoff thread when runnable at `bestPrio`.
    /// @param preferred Optional handoff target pointer.
    /// @param bestPrio Required effective priority.
    /// @return Slot index below `m_count`, or `m_count` when ineligible.
    size_t findPreferredReadyIndex(const ThreadControlBlock* preferred, int32_t bestPrio) const noexcept
    {
        if ((preferred == nullptr) || (preferred == m_idleThread) || (preferred->state != ThreadState::Ready)
            || preferred->stoppedBySignal || (effectivePriority(*preferred) != bestPrio))
            return m_count;
        for (size_t i = 0U; i < m_count; ++i) {
            if (m_threads[i] == preferred)
                return i;
        }
        return m_count;
    }

    /// @brief Locate the next round-robin ready thread at `bestPrio`.
    /// @param bestPrio Required effective priority.
    /// @return Slot index below `m_count`, or `m_count` when none found.
    size_t findRoundRobinReadyIndex(int32_t bestPrio) const noexcept
    {
        for (size_t step = 1U; step <= m_count; ++step) {
            const size_t idx                    = (m_currentIndex + step) % m_count;
            const ThreadControlBlock* candidate = m_threads[idx];
            if ((candidate != m_idleThread) && (candidate->state == ThreadState::Ready) && !candidate->stoppedBySignal
                && (effectivePriority(*candidate) == bestPrio))
                return idx;
        }
        return m_count;
    }

    /// @brief Commit a chosen thread as Running on CPU 0.
    /// @param chosen Selected thread control block.
    /// @param prev Previously active thread control block.
    /// @param idx Slot index of `chosen` in `m_threads`.
    /// @return Pointer to `chosen`.
    ThreadControlBlock* dispatchOnBsp(ThreadControlBlock* chosen, const ThreadControlBlock* prev, size_t idx) noexcept
    {
        chosen->state = ThreadState::Running;
        ++chosen->ticksRun;
        m_currentIndex  = idx;
        m_cpuCurrent[0] = chosen;
        if (chosen != prev)
            ++m_switchCount;
        return chosen;
    }

    /// @brief Check basic eligibility of `next` for direct IPC handoff on `target`.
    /// @param target Logical CPU index performing the handoff.
    /// @param prev Outgoing thread control block.
    /// @param next Candidate blocked peer thread.
    /// @return True when `next` satisfies state, affinity, and FPU constraints.
    bool isHandoffEligible(
        uint32_t target, const ThreadControlBlock* prev, const ThreadControlBlock* next) const noexcept
    {
        if ((m_idleThread == nullptr) || (prev == nullptr) || (next == nullptr) || (next == prev) || next->isCpuIdle)
            return false;
        if ((next->state != ThreadState::Blocked) || next->stoppedBySignal)
            return false;
        if (__atomic_load_n(&next->onCpu, __ATOMIC_ACQUIRE) != 0U)
            return false;
        if ((target != 0U) && next->pinToBsp)
            return false;
        return (next->fpuOwnerCpu < 0) || (static_cast<uint32_t>(next->fpuOwnerCpu) == target);
    }

    /// @brief Check whether any queued thread on `target` strictly outranks `minPrio`.
    /// @param target Logical CPU index whose run queue is inspected.
    /// @param excludeA First thread pointer to ignore.
    /// @param excludeB Second thread pointer to ignore.
    /// @param minPrio Priority threshold that must be strictly exceeded.
    /// @return True when a strictly higher-priority runnable thread is queued.
    bool hasHigherPriorityQueued(uint32_t target, const ThreadControlBlock* excludeA,
        const ThreadControlBlock* excludeB, int32_t minPrio) const noexcept
    {
        const bool allowServers = (target == 0U);
        for (size_t i = 0U; i < m_runQueues[target].count; ++i) {
            const ThreadControlBlock* c = m_runQueues[target].items[i];
            if ((c == excludeA) || (c == excludeB))
                continue;
            if (!PerCpuRunQueue::isRunnableOnCpu(c, nullptr, allowServers, target))
                continue;
            if (effectivePriority(*c) > minPrio)
                return true;
        }
        return false;
    }

    /// @brief Remove a validated exited thread slot and compact `m_threads`.
    /// @param index Slot index inside `m_threads` to remove.
    /// @param allowCurrent True when removing the active thread on CPU 0.
    void compactRemovedSlot(size_t index, bool allowCurrent) noexcept
    {
        ThreadControlBlock* removed = m_threads[index];
        removed->replyTargetTid     = kInvalidTid;
        removed->replyTargetPtr     = nullptr;
        for (uint32_t c = 0U; c < m_cpuCount; ++c)
            (void)m_runQueues[c].remove(removed);
        for (size_t j = index; j + 1U < m_count; ++j) {
            m_threads[j] = m_threads[j + 1U];
            if (m_threads[j] != nullptr)
                m_threads[j]->schedIndex = j;
        }
        m_threads[--m_count] = nullptr;
        if (m_currentIndex > index)
            --m_currentIndex;
        else if ((index == m_currentIndex) && allowCurrent) {
            m_currentIndex  = 0U;
            m_cpuCurrent[0] = m_idleThread;
        }
        // else: intentionally unhandled
    }

    /// @brief Move a running non-idle outgoing thread back to Ready and enqueue it.
    /// @param target Logical CPU index.
    /// @param cpuIdle Dedicated idle thread for `target`.
    /// @param prev Outgoing thread on `target`.
    void requeueOutgoingThread(uint32_t target, const ThreadControlBlock* cpuIdle, ThreadControlBlock* prev) noexcept
    {
        if ((prev != cpuIdle) && !prev->isCpuIdle && (prev->state == ThreadState::Running)) {
            prev->state       = ThreadState::Ready;
            prev->affinityCpu = prev->pinToBsp ? 0U : target;
            (void)m_runQueues[prev->affinityCpu % m_cpuCount].enqueue(prev);
        }
    }

    /// @brief Check whether a `SCHED_FIFO` outgoing thread retains execution on `target`.
    /// @param target Logical CPU index.
    /// @param cpuIdle Dedicated idle thread for `target`.
    /// @param prev Outgoing thread on `target`.
    /// @param voluntaryYield True when `prev` yielded voluntarily.
    /// @return True when `prev` keeps running on `target`.
    bool canRetainFifoOnCpu(uint32_t target, const ThreadControlBlock* cpuIdle, const ThreadControlBlock* prev,
        bool voluntaryYield) const noexcept
    {
        if (voluntaryYield || (prev == cpuIdle) || prev->isCpuIdle || (prev->state != ThreadState::Ready))
            return false;
        if (prev->stoppedBySignal || ((target != 0U) && prev->pinToBsp) || (prev->schedPolicy != kSchedFifo))
            return false;
        return !hasHigherPriorityQueued(target, prev, nullptr, effectivePriority(*prev));
    }

    /// @brief Attempt to steal one runnable thread from another CPU run queue.
    /// @param target Destination logical CPU index.
    /// @return Stolen thread pointer assigned to `target`, or `nullptr`.
    ThreadControlBlock* stealFromPeerCpu(uint32_t target) noexcept
    {
        for (uint32_t offset = 1U; offset < m_cpuCount; ++offset) {
            const uint32_t peer        = (target + offset) % m_cpuCount;
            ThreadControlBlock* stolen = m_runQueues[peer].stealOne();
            if (stolen != nullptr) {
                stolen->affinityCpu = target;
                return stolen;
            }
        }
        return nullptr;
    }

    /// @brief Scan `m_threads` as a fallback when per-CPU queues miss a ready thread.
    /// @param target Logical CPU index.
    /// @param prev Outgoing thread on `target`.
    /// @param preferred Optional preferred handoff target.
    /// @return Selected ready thread pointer, or `nullptr`.
    ThreadControlBlock* scanFallbackReady(
        uint32_t target, const ThreadControlBlock* prev, const ThreadControlBlock* preferred) noexcept
    {
        const bool allowServers    = (target == 0U);
        int32_t bestPrio           = -1;
        ThreadControlBlock* chosen = nullptr;
        for (size_t i = 0U; i < m_count; ++i) {
            ThreadControlBlock* c = m_threads[i];
            if ((c == m_idleThread) || !PerCpuRunQueue::isRunnableOnCpu(c, prev, allowServers, target))
                continue;
            const int32_t p = effectivePriority(*c);
            if ((p > bestPrio) || ((p == bestPrio) && (c == preferred))) {
                bestPrio = p;
                chosen   = c;
            }
        }
        if (chosen != nullptr)
            (void)m_runQueues[chosen->affinityCpu % m_cpuCount].remove(chosen);
        return chosen;
    }

    /// @brief Sync `m_currentIndex` on CPU 0 to match `thread`.
    /// @param thread Thread control block now running on CPU 0.
    void syncBspCurrentIndex(const ThreadControlBlock* thread) noexcept
    {
        for (size_t i = 0U; i < m_count; ++i) {
            if (m_threads[i] == thread) {
                m_currentIndex = i;
                return;
            }
        }
    }

    /// @brief Transition a chosen worker thread to Running on `target`.
    /// @param target Logical CPU index.
    /// @param chosen Selected runnable worker thread.
    /// @param prev Outgoing thread on `target`.
    /// @return Pointer to `chosen`.
    ThreadControlBlock* activateOnCpu(
        uint32_t target, ThreadControlBlock* chosen, const ThreadControlBlock* prev) noexcept
    {
        chosen->state       = ThreadState::Running;
        chosen->affinityCpu = chosen->pinToBsp ? 0U : target;
        ++chosen->ticksRun;
        __atomic_store_n(&chosen->onCpu, 1U, __ATOMIC_RELEASE);
        m_cpuCurrent[target] = chosen;
        if (target == 0U)
            syncBspCurrentIndex(chosen);
        if (chosen != prev)
            ++m_switchCount;
        return chosen;
    }

    /// @brief Transition the dedicated idle thread to Running on `target`.
    /// @param target Logical CPU index.
    /// @param cpuIdle Dedicated idle thread for `target`.
    /// @param prev Outgoing thread on `target`.
    /// @return Pointer to `cpuIdle`.
    ThreadControlBlock* activateIdleOnCpu(
        uint32_t target, ThreadControlBlock* cpuIdle, const ThreadControlBlock* prev) noexcept
    {
        cpuIdle->state = ThreadState::Running;
        ++cpuIdle->ticksRun;
        __atomic_store_n(&cpuIdle->onCpu, 1U, __ATOMIC_RELEASE);
        m_cpuCurrent[target] = cpuIdle;
        if (target == 0U)
            m_currentIndex = 0U;
        if (cpuIdle != prev)
            ++m_switchCount;
        return cpuIdle;
    }
    /// @brief Fixed array of registered ThreadControlBlock pointers.
    ThreadControlBlock* m_threads[kMaxThreads] { };
    /// @brief Bootstrap or idle fallback thread at slot 0.
    ThreadControlBlock* m_idleThread { nullptr };
    /// @brief Number of populated slots in m_threads.
    size_t m_count { 0U };
    /// @brief Slot index of the currently running thread.
    size_t m_currentIndex { 0U };
    /// @brief Counter of switches between distinct threads.
    uint64_t m_switchCount { 0ULL };
    /// @brief Active logical CPU count for per-CPU run-queue routing.
    uint32_t m_cpuCount { 1U };
    /// @brief Dedicated idle threads registered per logical CPU.
    ThreadControlBlock* m_cpuIdleThreads[kMaxSchedulerCpus] { };
    /// @brief Currently running thread tracked per logical CPU.
    ThreadControlBlock* m_cpuCurrent[kMaxSchedulerCpus] { };
    /// @brief Per-CPU ready queues supporting work stealing.
    PerCpuRunQueue m_runQueues[kMaxSchedulerCpus] { };
};

} // namespace victorios::sched
