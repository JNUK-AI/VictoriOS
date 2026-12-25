#include "victorios/sys/ServerLock.hpp"

#include <atomic>
#include <gtest/gtest.h>
#include <thread>
#include <vector>

namespace {

struct MockFutexPolicy {
    static inline std::atomic<uint32_t> waitCalls { 0U };
    static inline std::atomic<uint32_t> wakeCalls { 0U };

    static void reset() noexcept
    {
        waitCalls.store(0U, std::memory_order_relaxed);
        wakeCalls.store(0U, std::memory_order_relaxed);
    }

    static void wait(volatile uint32_t* word, uint32_t expected) noexcept
    {
        waitCalls.fetch_add(1U, std::memory_order_relaxed);
        if (__atomic_load_n(word, __ATOMIC_RELAXED) == expected)
            std::this_thread::yield();
    }

    static void wake(volatile uint32_t* word, uint32_t count) noexcept
    {
        (void)word;
        (void)count;
        wakeCalls.fetch_add(1U, std::memory_order_relaxed);
    }
};

} // namespace

TEST(ServerLockTest, SpinMutexEnforcesMutualExclusionAndContendedWake)
{
    MockFutexPolicy::reset();
    victorios::sys::UserSpinMutex<MockFutexPolicy> mtx;
    EXPECT_EQ(mtx.state(), 0U);
    EXPECT_TRUE(mtx.tryLock());
    EXPECT_EQ(mtx.state(), 1U);
    EXPECT_FALSE(mtx.tryLock());
    mtx.unlock();
    EXPECT_EQ(mtx.state(), 0U);

    {
        victorios::sys::ScopedSpinLock<MockFutexPolicy> guard(mtx);
        EXPECT_EQ(mtx.state(), 1U);
    }
    EXPECT_EQ(mtx.state(), 0U);

    // Multi-threaded stress check across 4 threads.
    constexpr int kThreads = 4;
    constexpr int kIters   = 1000;
    int sharedCounter      = 0;
    std::vector<std::thread> workers;
    for (int t = 0; t < kThreads; ++t) {
        workers.emplace_back([&]() {
            for (int i = 0; i < kIters; ++i) {
                victorios::sys::ScopedSpinLock<MockFutexPolicy> g(mtx);
                ++sharedCounter;
            }
        });
    }
    for (auto& w : workers)
        w.join();
    EXPECT_EQ(sharedCounter, kThreads * kIters);
    EXPECT_EQ(mtx.state(), 0U);
}

TEST(ServerLockTest, RwLockSupportsConcurrentReadersAndExclusiveWriters)
{
    MockFutexPolicy::reset();
    victorios::sys::UserRwLock<MockFutexPolicy> rw;
    EXPECT_EQ(rw.state(), 0U);

    EXPECT_TRUE(rw.tryLockRead());
    EXPECT_TRUE(rw.tryLockRead());
    EXPECT_EQ(rw.state() & victorios::sys::kRwReaderMask, 2U);
    EXPECT_FALSE(rw.tryLockWrite());
    rw.unlockRead();
    rw.unlockRead();
    EXPECT_EQ(rw.state(), 0U);

    {
        victorios::sys::ScopedReadLock<MockFutexPolicy> rguard(rw);
        EXPECT_EQ(rw.state() & victorios::sys::kRwReaderMask, 1U);
        EXPECT_FALSE(rw.tryLockWrite());
    }
    EXPECT_EQ(rw.state(), 0U);

    {
        victorios::sys::ScopedWriteLock<MockFutexPolicy> wguard(rw);
        EXPECT_NE(rw.state() & victorios::sys::kRwWriterBit, 0U);
        EXPECT_FALSE(rw.tryLockRead());
        EXPECT_FALSE(rw.tryLockWrite());
    }
    EXPECT_EQ(rw.state(), 0U);

    // Multi-threaded reader/writer stress check.
    int value = 0;
    std::atomic<int> readerErrors { 0 };
    std::thread writer([&]() {
        for (int i = 1; i <= 200; ++i) {
            victorios::sys::ScopedWriteLock<MockFutexPolicy> wg(rw);
            value = i;
        }
    });
    std::thread reader1([&]() {
        int last = 0;
        for (int i = 0; i < 400; ++i) {
            victorios::sys::ScopedReadLock<MockFutexPolicy> rg(rw);
            if (value < last)
                readerErrors.fetch_add(1);
            last = value;
        }
    });
    std::thread reader2([&]() {
        int last = 0;
        for (int i = 0; i < 400; ++i) {
            victorios::sys::ScopedReadLock<MockFutexPolicy> rg(rw);
            if (value < last)
                readerErrors.fetch_add(1);
            last = value;
        }
    });
    writer.join();
    reader1.join();
    reader2.join();
    EXPECT_EQ(readerErrors.load(), 0);
    EXPECT_EQ(value, 200);
    EXPECT_EQ(rw.state(), 0U);

    // Also cover NullFutexPolicy defaults directly.
    victorios::sys::NullFutexPolicy::wait(nullptr, 0U);
    victorios::sys::NullFutexPolicy::wake(nullptr, 1U);
}

namespace {

/// @brief Deterministic futex policy releasing a held lock to exercise contended paths.
struct ContentionMockPolicy {
    static inline uint32_t waitCount { 0U };
    static inline uint32_t wakeCount { 0U };
    static inline int mode { 0 }; // 0=spinMutex, 1=rwRead, 2=rwWrite, 3=rwWaiterAlreadySet

    static void reset(int newMode) noexcept
    {
        waitCount = 0U;
        wakeCount = 0U;
        mode      = newMode;
    }

    static void wait(volatile uint32_t* word, uint32_t expected) noexcept
    {
        (void)expected;
        ++waitCount;
        if (mode == 0) {
            // Release contended mutex so next exchange acquires it.
            __atomic_store_n(word, 0U, __ATOMIC_RELEASE);
        } else if (mode == 1) {
            // On first wait, leave waiter bit set to hit the already-set branch; then unlock.
            if (waitCount == 1U)
                return;
            __atomic_store_n(word, 0U, __ATOMIC_RELEASE);
        } else if (mode == 2) {
            // On first wait, clear writer bit while keeping waiter bit to hit wait branch.
            if (waitCount == 1U) {
                __atomic_store_n(word, victorios::sys::kRwWaiterBit, __ATOMIC_RELEASE);
                return;
            }
            __atomic_store_n(word, 0U, __ATOMIC_RELEASE);
        } else if (mode == 3) {
            __atomic_store_n(word, 0U, __ATOMIC_RELEASE);
        }
    }

    static void wake(volatile uint32_t* word, uint32_t count) noexcept
    {
        (void)word;
        (void)count;
        ++wakeCount;
    }
};

} // namespace

TEST(ServerLockTest, ExercisesContendedFutexFallbackAndWakePaths)
{
    // 1. Contended UserSpinMutex::lock() spins, sets state=2, waits, and wakes on unlock.
    ContentionMockPolicy::reset(0);
    victorios::sys::UserSpinMutex<ContentionMockPolicy> mtx;
    ASSERT_TRUE(mtx.tryLock());
    mtx.lock(); // spins 64x, sets state=2, calls wait() which resets to 0, re-acquires as 2
    EXPECT_EQ(ContentionMockPolicy::waitCount, 1U);
    EXPECT_EQ(mtx.state(), 2U);
    mtx.unlock();
    EXPECT_EQ(ContentionMockPolicy::wakeCount, 1U);
    EXPECT_EQ(mtx.state(), 0U);

    // 2. Contended UserRwLock::lockRead() while writer holds lock hits waiter-set and wake paths.
    ContentionMockPolicy::reset(1);
    victorios::sys::UserRwLock<ContentionMockPolicy> rw;
    ASSERT_TRUE(rw.tryLockWrite());
    rw.lockRead();
    EXPECT_GE(ContentionMockPolicy::waitCount, 2U);
    rw.unlockRead();
    EXPECT_EQ(rw.state(), 0U);

    // 3. Contended UserRwLock::lockRead() with waiter bit set and no writer hits wait-then-clear path.
    ContentionMockPolicy::reset(2);
    ASSERT_TRUE(rw.tryLockWrite());
    rw.lockRead();
    EXPECT_GE(ContentionMockPolicy::waitCount, 2U);
    rw.unlockRead();
    EXPECT_EQ(rw.state(), 0U);

    // 4. Contended UserRwLock::lockWrite() while reader holds lock hits waiter-set and unlockWrite wake.
    ContentionMockPolicy::reset(1);
    ASSERT_TRUE(rw.tryLockRead());
    rw.lockWrite();
    EXPECT_GE(ContentionMockPolicy::waitCount, 2U);
    EXPECT_NE(rw.state() & victorios::sys::kRwWriterBit, 0U);
    // Simulate waiter bit present on unlockWrite so wake() executes.
    ContentionMockPolicy::reset(3);
    ASSERT_TRUE(rw.state() != 0U);
    rw.unlockWrite();
    EXPECT_EQ(rw.state(), 0U);

    // 5. Exercise unlockRead waking waiters when last reader leaves with kRwWaiterBit set,
    // and unlockWrite waking waiters when kRwWaiterBit is set.
    ContentionMockPolicy::reset(3);
    ASSERT_TRUE(rw.tryLockRead());
    // Inject waiter bit via a contended lockWrite helper scenario is emulated by atomic OR.
    volatile uint32_t* raw = reinterpret_cast<volatile uint32_t*>(&rw);
    __atomic_fetch_or(raw, victorios::sys::kRwWaiterBit, __ATOMIC_RELEASE);
    EXPECT_FALSE(rw.tryLockRead());
    rw.unlockRead();
    EXPECT_EQ(ContentionMockPolicy::wakeCount, 1U);
    EXPECT_EQ(rw.state(), 0U);

    ASSERT_TRUE(rw.tryLockWrite());
    __atomic_fetch_or(raw, victorios::sys::kRwWaiterBit, __ATOMIC_RELEASE);
    rw.unlockWrite();
    EXPECT_EQ(ContentionMockPolicy::wakeCount, 2U);
    EXPECT_EQ(rw.state(), 0U);
}

TEST(ServerLockTest, RwLockConcurrentReadersAndWritersNoDeadlock)
{
    MockFutexPolicy::reset();
    victorios::sys::UserRwLock<MockFutexPolicy> rw;
    std::atomic<bool> sawOrphanWaiter { false };
    std::atomic<int> sharedVal { 0 };
    std::vector<std::thread> threads;

    for (int r = 0; r < 4; ++r) {
        threads.emplace_back([&]() {
            int last = 0;
            for (int i = 0; i < 5000; ++i) {
                victorios::sys::ScopedReadLock<MockFutexPolicy> guard(rw);
                const int cur = sharedVal.load(std::memory_order_relaxed);
                if (cur < last)
                    sawOrphanWaiter.store(true, std::memory_order_relaxed);
                last = cur;
            }
        });
    }
    for (int w = 0; w < 2; ++w) {
        threads.emplace_back([&]() {
            for (int i = 0; i < 5000; ++i) {
                victorios::sys::ScopedWriteLock<MockFutexPolicy> guard(rw);
                const int next = sharedVal.load(std::memory_order_relaxed) + 1;
                sharedVal.store(next, std::memory_order_relaxed);
            }
        });
    }
    for (auto& t : threads)
        t.join();

    EXPECT_FALSE(sawOrphanWaiter.load());
    EXPECT_EQ(sharedVal.load(), 10000);
    EXPECT_EQ(rw.state(), 0U);
}
