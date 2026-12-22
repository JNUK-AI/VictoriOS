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
    if (t.schedPolicy != kSchedFifo && t.schedPolicy != kSchedRr && t.schedPolicy != kSchedSporadic)
        return 0;
    if (t.schedPriority < 1)
        return 1;
    return t.schedPriority > kSchedPriorityMax ? kSchedPriorityMax : t.schedPriority;
}

/// @brief Fixed-capacity round-robin thread scheduler without heap allocations.
class Scheduler {
public:
    /// @brief Construct an uninitialized Scheduler with zero registered threads.
    constexpr Scheduler() noexcept = default;

    /// @brief Initialize the scheduler with an active bootstrap or idle thread.
    /// @param idleThread Valid ThreadControlBlock that runs when no worker thread is ready.
    /// @return True when idleThread is valid, or false on invalid input.
    bool initialize(ThreadControlBlock* idleThread) noexcept
    {
        if (idleThread == nullptr || idleThread->tid == kInvalidTid)
            return false;

        for (size_t i = 0U; i < kMaxThreads; ++i)
            m_threads[i] = nullptr;

        idleThread->state = ThreadState::Running;
        m_threads[0] = idleThread;
        m_idleThread = idleThread;
        m_count = 1U;
        m_currentIndex = 0U;
        m_switchCount = 0ULL;
        return true;
    }

    /// @brief Register a ready thread inside the round-robin run queue.
    /// @param thread ThreadControlBlock pointer with unique non-zero tid.
    /// @return True when added cleanly, or false on invalid, duplicate, or full table.
    bool addThread(ThreadControlBlock* thread) noexcept
    {
        if (m_idleThread == nullptr || thread == nullptr || thread->tid == kInvalidTid)
            return false;
        if (m_count >= kMaxThreads)
            return false;
        for (size_t i = 0U; i < m_count; ++i) {
            if (m_threads[i] == thread || m_threads[i]->tid == thread->tid)
                return false;
        }
        thread->state = ThreadState::Ready;
        m_threads[m_count++] = thread;
        return true;
    }

    /// @brief Select the next runnable thread using round-robin order.
    /// @param voluntaryYield True when the caller yields voluntarily.
    /// @return Pointer to the selected Running thread, or nullptr when uninitialized.
    ThreadControlBlock* scheduleNext(bool voluntaryYield = false) noexcept
    {
        if (m_idleThread == nullptr || m_count == 0U)
            return nullptr;

        ThreadControlBlock* prev = m_threads[m_currentIndex];
        if (prev->state == ThreadState::Running && prev != m_idleThread)
            prev->state = ThreadState::Ready;

        // Find the highest effective priority among ready non-idle threads.
        int32_t bestPrio = -1;
        for (size_t i = 0U; i < m_count; ++i) {
            ThreadControlBlock* c = m_threads[i];
            if (c == m_idleThread || c->state != ThreadState::Ready || c->stoppedBySignal)
                continue;
            const int32_t p = effectivePriority(*c);
            if (p > bestPrio)
                bestPrio = p;
        }
        if (bestPrio < 0) {
            m_idleThread->state = ThreadState::Running;
            ++m_idleThread->ticksRun;
            m_currentIndex = 0U;
            if (m_idleThread != prev)
                ++m_switchCount;
            return m_idleThread;
        }

        // SCHED_FIFO keeps the previous thread while it still holds the top priority.
        if (!voluntaryYield && prev != m_idleThread && prev->state == ThreadState::Ready
            && !prev->stoppedBySignal && prev->schedPolicy == kSchedFifo
            && effectivePriority(*prev) == bestPrio) {
            prev->state = ThreadState::Running;
            ++prev->ticksRun;
            return prev;
        }

        // Round-robin among ready threads at the best priority.
        for (size_t step = 1U; step <= m_count; ++step) {
            const size_t idx = (m_currentIndex + step) % m_count;
            ThreadControlBlock* candidate = m_threads[idx];
            if (candidate != m_idleThread && candidate->state == ThreadState::Ready
                && !candidate->stoppedBySignal && effectivePriority(*candidate) == bestPrio) {
                candidate->state = ThreadState::Running;
                ++candidate->ticksRun;
                m_currentIndex = idx;
                if (candidate != prev)
                    ++m_switchCount;
                return candidate;
            }
        }

        m_idleThread->state = ThreadState::Running;
        ++m_idleThread->ticksRun;
        m_currentIndex = 0U;
        if (m_idleThread != prev)
            ++m_switchCount;
        return m_idleThread;
    }

    /// @brief Transition the current non-idle thread to Blocked.
    /// @return True when the current thread moved to Blocked, or false for the idle thread.
    bool blockCurrent() noexcept
    {
        if (m_idleThread == nullptr)
            return false;
        ThreadControlBlock* cur = m_threads[m_currentIndex];
        if (cur == m_idleThread || cur->state != ThreadState::Running)
            return false;
        cur->state = ThreadState::Blocked;
        return true;
    }

    /// @brief Move a Blocked thread matching tid back to Ready.
    /// @param tid Thread identifier of the blocked thread.
    /// @return True when a blocked thread was found and marked Ready.
    bool wakeThread(uint64_t tid) noexcept
    {
        if (m_idleThread == nullptr || tid == kInvalidTid)
            return false;
        for (size_t i = 0U; i < m_count; ++i) {
            ThreadControlBlock* candidate = m_threads[i];
            if (candidate->tid == tid && candidate->state == ThreadState::Blocked) {
                candidate->state = ThreadState::Ready;
                return true;
            }
        }
        return false;
    }

    /// @brief Mark the current non-idle thread as Exited and store its exit code.
    /// @param exitCode Numeric exit status returned by the thread.
    void exitCurrent(int64_t exitCode) noexcept
    {
        if (m_idleThread == nullptr)
            return;
        ThreadControlBlock* cur = m_threads[m_currentIndex];
        if (cur == m_idleThread)
            return;
        cur->exitCode = exitCode;
        cur->state = ThreadState::Exited;
    }

    /// @brief Look up a registered thread by its thread identifier.
    /// @param tid Non-zero thread identifier to search.
    /// @return Pointer to matching ThreadControlBlock, or nullptr when absent.
    ThreadControlBlock* findThread(uint64_t tid) const noexcept
    {
        if (m_idleThread == nullptr || tid == kInvalidTid)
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
        if (m_idleThread == nullptr || tid == kInvalidTid || tid == m_idleThread->tid)
            return false;
        for (size_t i = 0U; i < m_count; ++i) {
            if (m_threads[i]->tid == tid) {
                if (m_threads[i]->state != ThreadState::Exited)
                    return false;
                if (i == m_currentIndex && !allowCurrent)
                    return false;
                for (size_t j = i; j + 1U < m_count; ++j)
                    m_threads[j] = m_threads[j + 1U];
                m_threads[--m_count] = nullptr;
                if (m_currentIndex > i)
                    --m_currentIndex;
                else if (i == m_currentIndex && allowCurrent)
                    m_currentIndex = 0U;
                return true;
            }
        }
        return false;
    }

    /// @brief Find the first Exited or Blocked/Ready child belonging to parentTid.
    /// @param parentTid Calling parent thread identifier.
    /// @param targetTid Specific child thread identifier, or kInvalidTid to match any child.
    /// @param outHasRunning Output set to true when at least one matching child still runs or blocks.
    /// @return Pointer to an un-reaped Exited child thread block, or nullptr when none exited yet.
    ThreadControlBlock* findChildStatus(uint64_t parentTid, uint64_t targetTid,
        bool& outHasRunning) const noexcept
    {
        outHasRunning = false;
        if (m_idleThread == nullptr || parentTid == kInvalidTid)
            return nullptr;
        for (size_t i = 0U; i < m_count; ++i) {
            ThreadControlBlock* t = m_threads[i];
            if (t->parentTid != parentTid || t->reaped)
                continue;
            if (targetTid != kInvalidTid && t->tid != targetTid)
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
            if (m_threads[i] != m_idleThread && m_threads[i]->state == ThreadState::Ready)
                ++count;
        }
        return count;
    }

    /// @brief Return total threads registered in the scheduler including the idle thread.
    /// @return Registered thread count.
    size_t threadCount() const noexcept { return m_count; }

    /// @brief Return a registered thread pointer by internal slot index.
    /// @param idx Zero-based index smaller than threadCount().
    /// @return Pointer to ThreadControlBlock, or nullptr when out of bounds.
    ThreadControlBlock* threadAt(size_t idx) const noexcept
    {
        return idx < m_count ? m_threads[idx] : nullptr;
    }

    /// @brief Return total context switches performed between distinct threads.
    /// @return Switch count across scheduleNext() calls.
    uint64_t contextSwitchCount() const noexcept { return m_switchCount; }

private:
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
};

} // namespace victorios::sched
