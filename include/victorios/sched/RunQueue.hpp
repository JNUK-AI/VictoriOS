#pragma once

#include "victorios/sched/Thread.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Thread control structures and preemptive scheduling primitives.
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
/// @satisfies VICTORIOS-SMP-007-02
constexpr int32_t effectivePriority(const ThreadControlBlock& t) noexcept
{
    if ((t.schedPolicy != kSchedFifo) && (t.schedPolicy != kSchedRr) && (t.schedPolicy != kSchedSporadic))
        return 0;
    if (t.schedPriority < 1)
        return 1;
    return t.schedPriority > kSchedPriorityMax ? kSchedPriorityMax : t.schedPriority;
}

/// @brief Maximum runnable threads stored in one per-CPU run queue.
inline constexpr size_t kMaxPerCpuRunQueue = kMaxThreads;

/// @brief Maximum logical CPU run queues supported by `Scheduler`.
inline constexpr size_t kMaxSchedulerCpus = 16U;

/// @brief Fixed-capacity per-CPU ready queue supporting priority selection and work stealing.
/// @satisfies VICTORIOS-SMP-007-02
struct PerCpuRunQueue {
    /// @brief Runnable thread pointers queued for this logical CPU.
    ThreadControlBlock* items[kMaxPerCpuRunQueue] {};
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

} // namespace victorios::sched
