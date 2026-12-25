#include "victorios/sys/FileLockTable.hpp"

#include <gtest/gtest.h>

using victorios::sys::FileLock;
using victorios::sys::FileLockTable;
using victorios::sys::FileLockType;

namespace {

constexpr int16_t kRd = static_cast<int16_t>(FileLockType::Read);
constexpr int16_t kWr = static_cast<int16_t>(FileLockType::Write);
constexpr int16_t kUn = static_cast<int16_t>(FileLockType::Unlock);

} // namespace

TEST(FileLockTableTest, SetAndGetLockWithoutConflicts)
{
    FileLockTable locks;
    FileLock conflict { };
    EXPECT_EQ(locks.setLock({ 1ULL, 100ULL, 10, kWr, 0LL, 0LL }, false, conflict), 0LL);
    EXPECT_EQ(locks.activeCount(), 1U);

    FileLock found { };
    EXPECT_EQ(locks.getLock({ 1ULL, 100ULL, 20, kWr, 0LL, 0LL }, found), 0LL);
    EXPECT_TRUE(found.used);
    EXPECT_EQ(found.pid, 10);
    EXPECT_EQ(found.type, kWr);

    // Same process re-locking its own range succeeds and merges.
    EXPECT_EQ(locks.setLock({ 1ULL, 100ULL, 10, kWr, 0LL, 0LL }, false, conflict), 0LL);
    EXPECT_EQ(locks.activeCount(), 1U);

    // Read locks from another process conflict with the write lock.
    EXPECT_EQ(locks.setLock({ 1ULL, 100ULL, 20, kRd, 5LL, 0LL }, false, conflict), victorios::abi::kErrAgain);
    EXPECT_TRUE(conflict.used);
    EXPECT_EQ(conflict.pid, 10);
}

TEST(FileLockTableTest, ReadLocksAreCompatibleWithEachOther)
{
    FileLockTable locks;
    FileLock conflict { };
    EXPECT_EQ(locks.setLock({ 2ULL, 7ULL, 1, kRd, 0LL, 100LL }, false, conflict), 0LL);
    EXPECT_EQ(locks.setLock({ 2ULL, 7ULL, 2, kRd, 50LL, 100LL }, false, conflict), 0LL);
    EXPECT_EQ(locks.activeCount(), 2U);
    // A write lock conflicts with both readers.
    EXPECT_EQ(locks.setLock({ 2ULL, 7ULL, 3, kWr, 60LL, 10LL }, false, conflict), victorios::abi::kErrAgain);
    EXPECT_EQ(conflict.pid, 1);
}

TEST(FileLockTableTest, UnlockSplitsMergesAndClearsRanges)
{
    FileLockTable locks;
    FileLock conflict { };
    ASSERT_EQ(locks.setLock({ 1ULL, 1ULL, 5, kWr, 0LL, 100LL }, false, conflict), 0LL);
    // Unlock the middle [40, 60): left [0,40) and right [60,100) remain.
    EXPECT_EQ(locks.setLock({ 1ULL, 1ULL, 5, kUn, 40LL, 20LL }, false, conflict), 0LL);
    EXPECT_EQ(locks.activeCount(), 2U);
    // Another process can now lock the freed middle range.
    EXPECT_EQ(locks.setLock({ 1ULL, 1ULL, 6, kWr, 40LL, 20LL }, false, conflict), 0LL);
    // But not the still-locked edges.
    EXPECT_EQ(locks.setLock({ 1ULL, 1ULL, 6, kWr, 10LL, 10LL }, false, conflict), victorios::abi::kErrAgain);
    EXPECT_EQ(conflict.pid, 5);
    // Open-ended unlock from 60 removes the right remainder.
    EXPECT_EQ(locks.setLock({ 1ULL, 1ULL, 5, kUn, 60LL, 0LL }, false, conflict), 0LL);
    EXPECT_EQ(locks.setLock({ 1ULL, 1ULL, 6, kWr, 70LL, 0LL }, false, conflict), 0LL);
    // Unlock the left part entirely; the other process keeps two locks.
    EXPECT_EQ(locks.setLock({ 1ULL, 1ULL, 5, kUn, 0LL, 0LL }, false, conflict), 0LL);
    EXPECT_EQ(locks.activeCount(), 2U);
}

TEST(FileLockTableTest, BlockingConflictReportsAgainAndSelfRelockSucceeds)
{
    FileLockTable locks;
    FileLock conflict { };
    ASSERT_EQ(locks.setLock({ 9ULL, 9ULL, 42, kWr, 0LL, 0LL }, false, conflict), 0LL);
    // A blocking request from the same process merges with its own lock.
    EXPECT_EQ(locks.setLock({ 9ULL, 9ULL, 42, kWr, 0LL, 10LL }, true, conflict), 0LL);
    // A blocking request from another process sees EAGAIN (client retries for F_SETLKW).
    EXPECT_EQ(locks.setLock({ 9ULL, 9ULL, 43, kWr, 0LL, 10LL }, true, conflict), victorios::abi::kErrAgain);
    EXPECT_TRUE(conflict.used);
    EXPECT_EQ(conflict.pid, 42);
}

TEST(FileLockTableTest, ReleaseFileAndReleaseProcessDropLocks)
{
    FileLockTable locks;
    FileLock conflict { };
    EXPECT_FALSE(locks.hasLocksForProcess(7));
    ASSERT_EQ(locks.setLock({ 1ULL, 1ULL, 7, kWr, 0LL, 10LL }, false, conflict), 0LL);
    ASSERT_EQ(locks.setLock({ 1ULL, 2ULL, 7, kRd, 0LL, 0LL }, false, conflict), 0LL);
    ASSERT_EQ(locks.setLock({ 2ULL, 2ULL, 8, kWr, 0LL, 10LL }, false, conflict), 0LL);
    EXPECT_EQ(locks.activeCount(), 3U);
    EXPECT_TRUE(locks.hasLocksForProcess(7));
    EXPECT_TRUE(locks.hasLocksForProcess(8));
    EXPECT_FALSE(locks.hasLocksForProcess(9));
    // Splitting a lock keeps activeCount() and hasLocksForProcess() accurate.
    ASSERT_EQ(locks.unlock(1ULL, 1ULL, 7, 3LL, 2LL), 0LL);
    EXPECT_EQ(locks.activeCount(), 4U);
    locks.releaseFile(1ULL, 1ULL, 7);
    EXPECT_EQ(locks.activeCount(), 2U);
    EXPECT_TRUE(locks.hasLocksForProcess(7));
    EXPECT_EQ(locks.setLock({ 1ULL, 1ULL, 9, kWr, 0LL, 10LL }, false, conflict), 0LL);
    EXPECT_TRUE(locks.hasLocksForProcess(9));
    EXPECT_EQ(locks.setLock({ 1ULL, 2ULL, 9, kWr, 0LL, 0LL }, false, conflict), victorios::abi::kErrAgain);
    locks.releaseProcess(7);
    EXPECT_FALSE(locks.hasLocksForProcess(7));
    locks.releaseProcess(8);
    EXPECT_EQ(locks.activeCount(), 1U);
    locks.releaseProcess(9);
    EXPECT_EQ(locks.activeCount(), 0U);
    EXPECT_FALSE(locks.hasLocksForProcess(9));
}

TEST(FileLockTableTest, RangeOverlapHandlesOpenEndedAndInvalidInput)
{
    EXPECT_TRUE(FileLockTable::rangesOverlap(0LL, 0LL, 5LL, 0LL));
    EXPECT_FALSE(FileLockTable::rangesOverlap(0LL, 10LL, 10LL, 5LL));
    EXPECT_FALSE(FileLockTable::rangesOverlap(0LL, 10LL, 10LL, 0LL));
    EXPECT_TRUE(FileLockTable::rangesOverlap(0LL, 10LL, 9LL, 0LL));
    FileLockTable locks;
    FileLock conflict { };
    EXPECT_EQ(locks.setLock({ 1ULL, 1ULL, 1, kWr, -1LL, 0LL }, false, conflict), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(locks.setLock({ 1ULL, 1ULL, 1, kWr, 0LL, -5LL }, false, conflict), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(locks.getLock({ 1ULL, 1ULL, 1, kWr, -1LL, 0LL }, conflict), victorios::abi::kErrInvalidArg);
}
