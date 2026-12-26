// REQ-007, REQ-008, REQ-010, REQ-011 / COMP-005.
#include "x86_64/generic/ThreadPool.hpp"

#include <algorithm>

#if defined(__x86_64__) || defined(_M_X64)
#include <emmintrin.h> // _mm_pause()
#endif

namespace x86_64::generic {

namespace {

/// @brief Emits a CPU pause hint inside short spin loops (`COMP-005`).
/// @throws None (noexcept).
/// @satisfies COMP-005-06
inline void cpuPause() noexcept
{
#if defined(__x86_64__) || defined(_M_X64)
    _mm_pause();
#else
    std::this_thread::yield();
#endif
}

/// @brief Spin iterations before workers fall back to sleeping on `m_workCv`.
inline constexpr int maxSpinIters = 400;

} // namespace

void ThreadPool::init(std::size_t numThreads)
{
    if (numThreads == 0) {
        const unsigned hw = std::thread::hardware_concurrency();
        numThreads        = hw > 0 ? static_cast<std::size_t>(hw) : 1;
    }
    m_totalThreads = numThreads;
    if (numThreads <= 1) {
        return;
    }

    m_workers.reserve(numThreads - 1);
    for (std::size_t i = 0; i < numThreads - 1; ++i) {
        m_workers.emplace_back([this, i]() noexcept { workerLoop(i); });
    }
}

void ThreadPool::shutdown() noexcept
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stop.store(true, std::memory_order_seq_cst);
    }
    m_workCv.notify_all();
    for (std::thread& w : m_workers) {
        if (w.joinable()) {
            w.join();
        }
    }
}

void ThreadPool::parallelFor(std::size_t count, std::size_t minParallel, RangeFn fn, const void* context) noexcept
{
    if ((count == 0) || (fn == nullptr)) {
        return;
    }

    const std::size_t totalThreads = threadCount();
    if ((totalThreads <= 1) || (count < minParallel)) {
        fn(0, count, context);
        return;
    }

    const std::size_t workerCount = m_workers.size();
    const std::size_t chunk       = (count + totalThreads - 1) / totalThreads;

    // ISO/IEC 14882:2024 [atomics.order]: publish task parameters and bump m_generation with
    // seq_cst so the Dekker pair with workerLoop's m_sleeping increment cannot lose a wakeup.
    m_count   = count;
    m_fn      = fn;
    m_context = context;
    m_remaining.store(workerCount, std::memory_order_relaxed);
    m_generation.fetch_add(1, std::memory_order_seq_cst);

    if (m_sleeping.load(std::memory_order_seq_cst) > 0) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_workCv.notify_all();
    }

    // Calling thread executes the final slice so zero CPU cores sit idle.
    const std::size_t callerBegin = std::min(count, workerCount * chunk);
    if (callerBegin < count) {
        fn(callerBegin, count, context);
    }

    while (m_remaining.load(std::memory_order_acquire) != 0) {
        cpuPause();
    }
}

void ThreadPool::workerLoop(std::size_t workerIndex) noexcept
{
    std::size_t seenGen            = 0;
    const std::size_t totalThreads = m_totalThreads;
    for (;;) {
        bool gotWork = false;
        for (int spin = 0; spin < maxSpinIters; ++spin) {
            if (m_generation.load(std::memory_order_acquire) != seenGen) {
                gotWork = true;
                break;
            }
            if (m_stop.load(std::memory_order_acquire)) {
                return;
            }
            cpuPause();
        }

        if (!gotWork) {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_sleeping.fetch_add(1, std::memory_order_seq_cst);
            m_workCv.wait(lock, [this, seenGen]() noexcept {
                return m_stop.load(std::memory_order_acquire)
                    || (m_generation.load(std::memory_order_seq_cst) != seenGen);
            });
            m_sleeping.fetch_sub(1, std::memory_order_seq_cst);
            if (m_stop.load(std::memory_order_acquire) && (m_generation.load(std::memory_order_acquire) == seenGen)) {
                return;
            }
        }

        seenGen                 = m_generation.load(std::memory_order_acquire);
        const std::size_t count = m_count;
        const RangeFn fn        = m_fn;
        const void* context     = m_context;

        const std::size_t chunk = (count + totalThreads - 1) / totalThreads;
        const std::size_t begin = std::min(count, workerIndex * chunk);
        const std::size_t end   = std::min(count, begin + chunk);
        if ((begin < end) && (fn != nullptr)) {
            fn(begin, end, context);
        }

        m_remaining.fetch_sub(1, std::memory_order_release);
    }
}

} // namespace x86_64::generic
