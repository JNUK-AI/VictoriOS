#include "victorios/libc/LocaleOps.hpp"
#include "victorios/libc/SyncOps.hpp"

#include <gtest/gtest.h>

namespace {

/// @brief Deterministic mock futex backend for host unit tests.
struct MockFutexOps {
    /// @brief Number of wait invocations observed.
    int waitCalls { 0 };
    /// @brief Number of wake invocations observed.
    int wakeCalls { 0 };
    /// @brief Simulated return code for `wait` (`0` or `kSyncErrTimedOut`).
    int nextWaitResult { 0 };
    /// @brief Optional callback invoked during `wait` to simulate another thread mutating state.
    void (*onWait)(int* addr) { nullptr };

    /// @brief Simulate waiting on `addr`.
    /// @param addr Futex word address.
    /// @param expected Expected value.
    /// @param timeoutTicks Timeout ticks.
    /// @return Simulated wait result.
    int wait(int* addr, int expected, uint64_t timeoutTicks) noexcept
    {
        (void)expected;
        (void)timeoutTicks;
        ++waitCalls;
        if (onWait != nullptr)
            onWait(addr);
        return nextWaitResult;
    }

    /// @brief Simulate waking `count` waiters on `addr`.
    /// @param addr Futex word address.
    /// @param count Maximum threads to wake.
    /// @return `count`.
    int wake(int* addr, int count) noexcept
    {
        (void)addr;
        ++wakeCalls;
        return count;
    }
};

/// @brief Helper counter incremented by `OnceState::callOnce` test.
int g_onceCounter = 0;

/// @brief Callback invoked by `OnceState::callOnce` test.
void incrementOnceCounter()
{
    ++g_onceCounter;
}

} // namespace

TEST(LibcPhase5Test, MutexSupportsNormalRecursiveErrorCheckAndContention)
{
    MockFutexOps ops;
    victorios::libc::MutexState mtx { };

    EXPECT_EQ(mtx.init(99), victorios::libc::kSyncErrInval);
    EXPECT_EQ(mtx.init(victorios::libc::kMutexErrorCheck), 0);
    EXPECT_EQ(mtx.lock(10ULL, ops), 0);
    EXPECT_EQ(mtx.lock(10ULL, ops), victorios::libc::kSyncErrDeadLk);
    EXPECT_EQ(mtx.tryLock(10ULL), victorios::libc::kSyncErrBusy);
    EXPECT_EQ(mtx.tryLock(20ULL), victorios::libc::kSyncErrBusy);
    EXPECT_EQ(mtx.unlock(20ULL, ops), victorios::libc::kSyncErrPerm);
    EXPECT_EQ(mtx.unlock(10ULL, ops), 0);
    EXPECT_EQ(mtx.unlock(10ULL, ops), victorios::libc::kSyncErrPerm);

    EXPECT_EQ(mtx.init(victorios::libc::kMutexRecursive), 0);
    EXPECT_EQ(mtx.lock(7ULL, ops), 0);
    EXPECT_EQ(mtx.tryLock(7ULL), 0);
    EXPECT_EQ(mtx.lock(7ULL, ops), 0);
    EXPECT_EQ(mtx.unlock(7ULL, ops), 0);
    EXPECT_EQ(mtx.unlock(7ULL, ops), 0);
    EXPECT_EQ(mtx.unlock(7ULL, ops), 0);
    EXPECT_EQ(mtx.unlock(7ULL, ops), victorios::libc::kSyncErrPerm);

    // Timeout path when contended.
    EXPECT_EQ(mtx.init(victorios::libc::kMutexNormal), 0);
    EXPECT_EQ(mtx.lock(1ULL, ops), 0);
    ops.nextWaitResult = victorios::libc::kSyncErrTimedOut;
    EXPECT_EQ(mtx.timedLock(2ULL, 5ULL, ops), victorios::libc::kSyncErrTimedOut);
    EXPECT_EQ(mtx.unlock(1ULL, ops), 0);
    EXPECT_GE(ops.wakeCalls, 1);
}

TEST(LibcPhase5Test, RobustMutexReportsOwnerDeadAndRecovers)
{
    MockFutexOps ops;
    victorios::libc::MutexState mtx { };

    EXPECT_EQ(mtx.init(victorios::libc::kMutexNormal, 99), victorios::libc::kSyncErrInval);
    EXPECT_EQ(mtx.init(victorios::libc::kMutexNormal, victorios::libc::kMutexRobust), 0);
    EXPECT_EQ(mtx.lock(10ULL, ops), 0);

    // Owner dies while holding: the next lock reports EOWNERDEAD and takes over.
    const int prevWakes = ops.wakeCalls;
    mtx.markOwnerDead(ops);
    EXPECT_EQ(ops.wakeCalls, prevWakes + 1);
    EXPECT_EQ(mtx.tryLock(20ULL), victorios::libc::kSyncErrOwnerDead);
    EXPECT_EQ(mtx.consistent(10ULL), victorios::libc::kSyncErrPerm);
    EXPECT_EQ(mtx.consistent(20ULL), 0);
    EXPECT_EQ(mtx.unlock(20ULL, ops), 0);
    // After consistent recovery the mutex locks cleanly again.
    EXPECT_EQ(mtx.tryLock(30ULL), 0);
    EXPECT_EQ(mtx.unlock(30ULL, ops), 0);

    // Unlocking an owner-dead robust mutex without consistent() makes it unrecoverable.
    EXPECT_EQ(mtx.init(victorios::libc::kMutexNormal, victorios::libc::kMutexRobust), 0);
    EXPECT_EQ(mtx.lock(10ULL, ops), 0);
    mtx.markOwnerDead(ops);
    EXPECT_EQ(mtx.lock(20ULL, ops), victorios::libc::kSyncErrOwnerDead);
    const int wakesBeforeUnlock = ops.wakeCalls;
    EXPECT_EQ(mtx.unlock(20ULL, ops), 0);
    EXPECT_EQ(ops.wakeCalls, wakesBeforeUnlock + 1);
    EXPECT_EQ(mtx.tryLock(30ULL), victorios::libc::kSyncErrNotRecoverable);
    EXPECT_EQ(mtx.lock(30ULL, ops), victorios::libc::kSyncErrNotRecoverable);
    EXPECT_EQ(mtx.consistent(30ULL), victorios::libc::kSyncErrPerm);

    // Stalled mutexes never report EOWNERDEAD.
    EXPECT_EQ(mtx.init(victorios::libc::kMutexNormal), 0);
    EXPECT_EQ(mtx.lock(10ULL, ops), 0);
    mtx.markOwnerDead(ops);
    EXPECT_EQ(mtx.unlock(10ULL, ops), 0);
    EXPECT_EQ(mtx.tryLock(20ULL), 0);
    EXPECT_EQ(mtx.unlock(20ULL, ops), 0);
}

TEST(LibcPhase5Test, CondOnceRwLockBarrierSemaphoreAndSpinWork)
{
    MockFutexOps ops;
    victorios::libc::MutexState mtx { };
    victorios::libc::CondState cond { };
    mtx.init(victorios::libc::kMutexNormal);
    cond.init();

    EXPECT_EQ(mtx.lock(1ULL, ops), 0);
    ops.nextWaitResult = 0;
    EXPECT_EQ(cond.wait(mtx, 1ULL, ops, 0ULL), 0);
    ops.nextWaitResult = victorios::libc::kSyncErrTimedOut;
    EXPECT_EQ(cond.wait(mtx, 1ULL, ops, 3ULL), victorios::libc::kSyncErrTimedOut);
    cond.signal(ops);
    cond.broadcast(ops);
    EXPECT_EQ(mtx.unlock(1ULL, ops), 0);

    victorios::libc::OnceState once { };
    g_onceCounter = 0;
    EXPECT_EQ(once.callOnce(nullptr, ops), victorios::libc::kSyncErrInval);
    EXPECT_EQ(once.callOnce(incrementOnceCounter, ops), 0);
    EXPECT_EQ(once.callOnce(incrementOnceCounter, ops), 0);
    EXPECT_EQ(g_onceCounter, 1);

    victorios::libc::RwLockState rw { };
    rw.init();
    EXPECT_EQ(rw.tryRdLock(), 0);
    EXPECT_EQ(rw.tryRdLock(), 0);
    EXPECT_EQ(rw.tryWrLock(1ULL), victorios::libc::kSyncErrBusy);
    EXPECT_EQ(rw.unlock(1ULL, ops), 0);
    EXPECT_EQ(rw.unlock(1ULL, ops), 0);
    EXPECT_EQ(rw.wrLock(5ULL, ops), 0);
    EXPECT_EQ(rw.wrLock(5ULL, ops), victorios::libc::kSyncErrDeadLk);
    EXPECT_EQ(rw.tryRdLock(), victorios::libc::kSyncErrBusy);
    EXPECT_EQ(rw.unlock(5ULL, ops), 0);
    EXPECT_EQ(rw.unlock(5ULL, ops), victorios::libc::kSyncErrPerm);

    victorios::libc::BarrierState bar { };
    EXPECT_EQ(bar.init(0U), victorios::libc::kSyncErrInval);
    EXPECT_EQ(bar.init(1U), 0);
    EXPECT_EQ(bar.wait(ops), victorios::libc::kBarrierSerialThread);

    victorios::libc::SemState sem { };
    EXPECT_EQ(sem.init(-1), victorios::libc::kSyncErrInval);
    EXPECT_EQ(sem.init(1), 0);
    int semVal = -1;
    EXPECT_EQ(sem.getValue(&semVal), 0);
    EXPECT_EQ(semVal, 1);
    EXPECT_EQ(sem.tryWait(), 0);
    EXPECT_EQ(sem.tryWait(), victorios::libc::kSyncErrAgain);
    ops.nextWaitResult = victorios::libc::kSyncErrTimedOut;
    EXPECT_EQ(sem.wait(ops, 2ULL), victorios::libc::kSyncErrTimedOut);
    EXPECT_EQ(sem.post(ops), 0);
    EXPECT_EQ(sem.wait(ops, 0ULL), 0);

    victorios::libc::SpinState spin { };
    spin.init();
    EXPECT_EQ(spin.tryLock(), 0);
    EXPECT_EQ(spin.tryLock(), victorios::libc::kSyncErrBusy);
    spin.unlock();
    spin.lock();
    spin.unlock();
}

TEST(LibcPhase5Test, LocaleOpsDecodesEncodesAndClassifiesUtf8AndPosixC)
{
    victorios::libc::LocaleMode mode = victorios::libc::LocaleMode::PosixC;
    EXPECT_STREQ(victorios::libc::parseLocaleName("C", mode), "C");
    EXPECT_EQ(mode, victorios::libc::LocaleMode::PosixC);
    EXPECT_STREQ(victorios::libc::parseLocaleName("POSIX", mode), "POSIX");
    EXPECT_EQ(mode, victorios::libc::LocaleMode::PosixC);
    EXPECT_STREQ(victorios::libc::parseLocaleName("C.UTF-8", mode), "C.utf8");
    EXPECT_EQ(mode, victorios::libc::LocaleMode::Utf8);
    EXPECT_STREQ(victorios::libc::parseLocaleName("en_US.utf8", mode), "en_US.utf8");
    EXPECT_EQ(mode, victorios::libc::LocaleMode::Utf8);
    EXPECT_EQ(victorios::libc::parseLocaleName("xx_INVALID", mode), nullptr);

    // 1, 2, 3, and 4-byte UTF-8 round-trip.
    victorios::libc::Utf8State st { };
    uint32_t cp         = 0U;
    const char sample[] = "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";
    EXPECT_EQ(victorios::libc::utf8DecodeStep(cp, sample, 10U, st, true), 1U);
    EXPECT_EQ(cp, static_cast<uint32_t>('A'));
    EXPECT_EQ(victorios::libc::utf8DecodeStep(cp, sample + 1, 9U, st, true), 2U);
    EXPECT_EQ(cp, 0xE9U);
    EXPECT_EQ(victorios::libc::utf8DecodeStep(cp, sample + 3, 7U, st, true), 3U);
    EXPECT_EQ(cp, 0x20ACU);
    EXPECT_EQ(victorios::libc::utf8DecodeStep(cp, sample + 6, 4U, st, true), 4U);
    EXPECT_EQ(cp, 0x1F600U);

    // Split 4-byte sequence across calls.
    EXPECT_EQ(victorios::libc::utf8DecodeStep(cp, sample + 6, 2U, st, true), static_cast<size_t>(-2));
    EXPECT_EQ(victorios::libc::utf8DecodeStep(cp, sample + 8, 2U, st, true), 2U);
    EXPECT_EQ(cp, 0x1F600U);

    // Invalid overlong, surrogate, and bad continuation.
    EXPECT_EQ(victorios::libc::utf8DecodeStep(cp, "\xC0\xAF", 2U, st, true), static_cast<size_t>(-1));
    EXPECT_EQ(victorios::libc::utf8DecodeStep(cp, "\xED\xA0\x80", 3U, st, true), static_cast<size_t>(-1));
    EXPECT_EQ(victorios::libc::utf8DecodeStep(cp, "\x80", 1U, st, true), static_cast<size_t>(-1));
    EXPECT_EQ(victorios::libc::utf8DecodeStep(cp, "", 1U, st, true), 0U);
    EXPECT_EQ(cp, 0U);

    // Single-byte PosixC mode.
    EXPECT_EQ(victorios::libc::utf8DecodeStep(cp, "\xE9", 1U, st, false), 1U);
    EXPECT_EQ(cp, 0xE9U);

    // Encode round-trip.
    char out[8] { };
    EXPECT_EQ(victorios::libc::utf8Encode(out, 0x1F600U, true), 4U);
    EXPECT_EQ(static_cast<uint8_t>(out[0]), 0xF0U);
    EXPECT_EQ(static_cast<uint8_t>(out[3]), 0x80U);
    EXPECT_EQ(victorios::libc::utf8Encode(out, 0xD800U, true), static_cast<size_t>(-1));
    EXPECT_EQ(victorios::libc::utf8Encode(out, 0x100U, false), static_cast<size_t>(-1));

    // Wide classification and wcWidth: the C locale classifies ASCII only.
    EXPECT_TRUE(victorios::libc::isWUpper(U'Z'));
    EXPECT_TRUE(victorios::libc::isWLower(U'z'));
    EXPECT_TRUE(victorios::libc::isWAlpha(U'a'));
    EXPECT_FALSE(victorios::libc::isWLower(0xE9U));
    EXPECT_FALSE(victorios::libc::isWAlpha(0xE9U));
    EXPECT_FALSE(victorios::libc::isWBlank(0xA0U));
    EXPECT_FALSE(victorios::libc::isWSpace(0xA0U));
    EXPECT_TRUE(victorios::libc::isWDigit(U'5'));
    EXPECT_TRUE(victorios::libc::isWXDigit(U'f'));
    EXPECT_TRUE(victorios::libc::isWSpace(U'\n'));
    EXPECT_TRUE(victorios::libc::isWBlank(U'\t'));
    EXPECT_TRUE(victorios::libc::isWPunct(U'!'));
    EXPECT_TRUE(victorios::libc::isWCntrl(0x07U));
    EXPECT_EQ(victorios::libc::toWLower(U'G'), static_cast<uint32_t>('g'));
    EXPECT_EQ(victorios::libc::toWUpper(0xE9U), 0xC9U);
    EXPECT_EQ(victorios::libc::wcWidth(0U), 0);
    EXPECT_EQ(victorios::libc::wcWidth(0x0301U), 0);
    EXPECT_EQ(victorios::libc::wcWidth(U'A'), 1);
    EXPECT_EQ(victorios::libc::wcWidth(0x4E2DU), 2);
    EXPECT_EQ(victorios::libc::wcWidth(0x1F600U), 2);
    EXPECT_EQ(victorios::libc::wcWidth(0x07U), -1);
}

TEST(LibcPhase5Test, WideStringAndMemoryHelpersWork)
{
    wchar_t buf[16] { };
    EXPECT_EQ(victorios::libc::wcsCpy(buf, L"hello"), buf);
    EXPECT_EQ(victorios::libc::wcsLen(buf), 5U);
    EXPECT_EQ(victorios::libc::wcsNLen(buf, 3U), 3U);
    EXPECT_EQ(victorios::libc::wcsCmp(buf, L"hello"), 0);
    EXPECT_LT(victorios::libc::wcsNCmp(buf, L"hellz", 5U), 0);
    EXPECT_EQ(*victorios::libc::wcsChr(buf, L'l'), L'l');
    EXPECT_EQ(victorios::libc::wcsRChr(buf, L'l'), buf + 3);
    EXPECT_EQ(victorios::libc::wcsChr(buf, L'x'), nullptr);

    wchar_t copy[8] { };
    EXPECT_EQ(victorios::libc::wcsNCpy(copy, L"abc", 6U), copy);
    EXPECT_EQ(victorios::libc::wMemCmp(copy, L"abc\0\0", 5U), 0);
    EXPECT_EQ(victorios::libc::wMemSet(copy, L'z', 3U), copy);
    EXPECT_EQ(victorios::libc::wMemMove(copy + 1, copy, 3U), copy + 1);
    EXPECT_EQ(victorios::libc::wMemCpy(copy, L"xy", 2U), copy);
    EXPECT_EQ(victorios::libc::wMemChr(copy, L'y', 4U), copy + 1);
}
