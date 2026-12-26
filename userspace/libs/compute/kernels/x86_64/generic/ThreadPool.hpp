#pragma once

// REQ-007, REQ-008, REQ-010, REQ-011 / COMP-005.
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <thread>
#include <vector>

namespace x86_64::generic {

/// @brief Low-latency RAII worker pool using ISO C++23 `std::thread` and hybrid spin/sleep (`COMP-005`).
/// @details Executes contiguous `[0, count)` index ranges across `numThreads` workers without heap
///          allocation per dispatch. Workers spin briefly on an atomic generation counter for
///          back-to-back layer calls and fall back to `std::condition_variable::wait` when idle
///          so resting CPU usage remains 0%.
/// @satisfies COMP-005-05
class ThreadPool {
public:
    /// @brief Spawns `numThreads - 1` background workers (calling thread participates).
    /// @param[in] numThreads Requested total thread count (`0` uses `std::thread::hardware_concurrency()`).
    /// @throws std::system_error when thread creation fails; std::bad_alloc when vector allocation fails.
    explicit ThreadPool(std::size_t numThreads = 0)
    {
        init(numThreads);
    }

    /// @brief Joins all worker threads deterministically.
    /// @throws None (noexcept).
    ~ThreadPool() noexcept
    {
        shutdown();
    }

    /// @brief Deleted copy constructor.
    ThreadPool(const ThreadPool&) = delete;
    /// @brief Deleted copy assignment operator.
    ThreadPool& operator=(const ThreadPool&) = delete;
    /// @brief Deleted move constructor.
    ThreadPool(ThreadPool&&) = delete;
    /// @brief Deleted move assignment operator.
    ThreadPool& operator=(ThreadPool&&) = delete;

    /// @brief Returns the total number of participating threads (workers + caller).
    /// @return Positive thread count.
    /// @throws None (noexcept).
    [[nodiscard]] std::size_t threadCount() const noexcept
    {
        return m_totalThreads;
    }

    /// @brief Function pointer signature for a range task `(begin, end, context)`.
    using RangeFn = void (*)(std::size_t begin, std::size_t end, const void* context) noexcept;

    /// @brief Runs `fn(begin, end, context)` in parallel over `[0, count)`.
    /// @details Falls back to inline execution on the calling thread when `count < minParallel`
    ///          or only 1 thread is configured.
    /// @param[in] count Total number of iterations.
    /// @param[in] minParallel Minimum iterations required to wake worker threads.
    /// @param[in] fn Non-throwing range callback.
    /// @param[in] context Opaque caller context pointer passed through to `fn`.
    /// @throws None (noexcept).
    void parallelFor(std::size_t count, std::size_t minParallel, RangeFn fn, const void* context) noexcept;

private:
    /// @brief Spawns worker threads according to `numThreads`.
    /// @param[in] numThreads Requested total thread count.
    void init(std::size_t numThreads);

    /// @brief Signals shutdown and joins all worker threads.
    /// @throws None (noexcept).
    void shutdown() noexcept;
    /// @brief Background worker loop waiting for dispatched generations via hybrid spin/sleep.
    /// @param[in] workerIndex Zero-based worker index (`[0, m_workers.size())`).
    /// @throws None (noexcept).
    void workerLoop(std::size_t workerIndex) noexcept;

    /// @brief Immutable total thread count (workers + caller), initialised before spawning workers.
    std::size_t m_totalThreads { 1 };
    std::vector<std::thread> m_workers; ///< Background worker threads.
    std::mutex m_mutex; ///< Protects sleep/wake transitions.
    std::condition_variable m_workCv; ///< Wakes sleeping workers on new generation or stop.
    std::atomic<bool> m_stop { false }; ///< Shutdown flag.
    std::atomic<std::size_t> m_generation { 0 }; ///< Monotonic dispatch counter.
    std::atomic<std::size_t> m_remaining { 0 }; ///< Unfinished workers for current generation.
    std::atomic<std::size_t> m_sleeping { 0 }; ///< Number of workers currently blocked in `m_workCv`.
    std::size_t m_count { 0 }; ///< Active iteration count.
    RangeFn m_fn { nullptr }; ///< Active callback pointer.
    const void* m_context { nullptr }; ///< Active opaque callback context.
};

} // namespace x86_64::generic
