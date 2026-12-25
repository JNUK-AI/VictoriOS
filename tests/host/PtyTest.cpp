#include "victorios/sys/Pty.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <memory>
#include <string>

using namespace victorios::abi;
using namespace victorios::sys;

TEST(PtyTest, ManagesOpenUnlockRefcountsPathHelpersAndCapacity)
{
    auto ptysPtr   = std::make_unique<PtyTable>();
    PtyTable& ptys = *ptysPtr;

    int32_t ids[kMaxPtys] { };
    for (size_t i = 0U; i < kMaxPtys; ++i) {
        ASSERT_EQ(ptys.openMaster(ids[i]), 0LL);
        EXPECT_EQ(ids[i], static_cast<int32_t>(i));
        EXPECT_TRUE(ptys.isActive(ids[i]));
        EXPECT_TRUE(ptys.isLocked(ids[i]));
    }

    int32_t overflow = -1;
    EXPECT_EQ(ptys.openMaster(overflow), kErrNoMem);

    // Slave remains inaccessible until unlockpt clears lock bit.
    EXPECT_EQ(ptys.openSlave(0), kErrIo);
    EXPECT_EQ(ptys.openSlave(-1), kErrNoEnt);
    EXPECT_EQ(ptys.unlock(-1), kErrBadCap);
    ASSERT_EQ(ptys.unlock(0), 0LL);
    EXPECT_FALSE(ptys.isLocked(0));
    ASSERT_EQ(ptys.openSlave(0), 0LL);

    // Refcounting keeps slot alive until both master and slave drop to zero.
    ptys.addRef(0, true);
    ptys.addRef(0, false);
    ptys.addRef(-1, true);
    ptys.closeMaster(-1);
    ptys.closeSlave(-1);
    ptys.closeMaster(0);
    EXPECT_TRUE(ptys.isActive(0));
    ptys.closeMaster(0);
    EXPECT_TRUE(ptys.isActive(0));
    ptys.closeSlave(0);
    EXPECT_TRUE(ptys.isActive(0));
    ptys.closeSlave(0);
    EXPECT_FALSE(ptys.isActive(0));

    // Reallocated slot reuses lowest index 0.
    int32_t reused = -1;
    ASSERT_EQ(ptys.openMaster(reused), 0LL);
    EXPECT_EQ(reused, 0);

    // Path formatting and parsing cover single and two-digit minors plus rejections.
    char pathBuf[32] { };
    EXPECT_EQ(PtyTable::formatPtsPath(0, pathBuf, sizeof(pathBuf)), 10U);
    EXPECT_STREQ(pathBuf, "/dev/pts/0");
    EXPECT_EQ(PtyTable::formatPtsPath(15, pathBuf, sizeof(pathBuf)), 11U);
    EXPECT_STREQ(pathBuf, "/dev/pts/15");
    EXPECT_EQ(PtyTable::formatPtsPath(16, pathBuf, sizeof(pathBuf)), 0U);
    EXPECT_EQ(PtyTable::formatPtsPath(0, nullptr, sizeof(pathBuf)), 0U);
    EXPECT_EQ(PtyTable::formatPtsPath(0, pathBuf, 5U), 0U);

    int32_t parsed = -1;
    EXPECT_TRUE(PtyTable::parsePtsPath("/dev/pts/0", parsed));
    EXPECT_EQ(parsed, 0);
    EXPECT_TRUE(PtyTable::parsePtsPath("/dev/pts/15", parsed));
    EXPECT_EQ(parsed, 15);
    EXPECT_FALSE(PtyTable::parsePtsPath("/dev/pts/", parsed));
    EXPECT_FALSE(PtyTable::parsePtsPath("/dev/ptmx", parsed));
    EXPECT_FALSE(PtyTable::parsePtsPath("/dev/pts/1a", parsed));
    EXPECT_FALSE(PtyTable::parsePtsPath("/dev/pts/16", parsed));
}

TEST(PtyTest, ExecutesCanonicalEditingEchoOutputTranslationAndPollStates)
{
    auto ptysPtr   = std::make_unique<PtyTable>();
    PtyTable& ptys = *ptysPtr;

    int32_t id = -1;
    ASSERT_EQ(ptys.openMaster(id), 0LL);
    ASSERT_EQ(ptys.unlock(id), 0LL);
    ASSERT_EQ(ptys.openSlave(id), 0LL);

    // Initial poll states: writable on both sides, nothing to read.
    uint32_t mEvents = 0U;
    uint32_t sEvents = 0U;
    ASSERT_EQ(ptys.pollMaster(id, mEvents), 0LL);
    ASSERT_EQ(ptys.pollSlave(id, sEvents), 0LL);
    EXPECT_EQ(mEvents, kPtyPollOut);
    EXPECT_EQ(sEvents, kPtyPollOut);

    // Canonical erase (DEL + \b) and ICRNL line commit with echo.
    uint32_t sig          = 0U;
    const uint8_t typed[] = { 'a', 'b', 'x', 127U, '\r' };
    ASSERT_EQ(ptys.writeMaster(id, typed, sig), 5LL);
    EXPECT_EQ(sig, 0U);

    uint8_t sBuf[32] { };
    const int64_t sRead = ptys.readSlave(id, sBuf);
    ASSERT_EQ(sRead, 3LL);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(sBuf), 3U), "ab\n");
    EXPECT_EQ(ptys.readSlave(id, sBuf), kErrAgain);

    uint8_t mBuf[64] { };
    const int64_t mEcho = ptys.readMaster(id, mBuf);
    ASSERT_EQ(mEcho, 8LL);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(mBuf), 8U), "abx\b \b\r\n");
    EXPECT_EQ(ptys.readMaster(id, mBuf), kErrAgain);

    // Kill (^U) clears staged line, VEOF (^D) flushes partial buffer, then empty VEOF signals EOF.
    const uint8_t killSeq[] = { 'z', 21U, 'h', 'i', 4U, 4U };
    ASSERT_EQ(ptys.writeMaster(id, killSeq, sig), 6LL);
    ASSERT_EQ(ptys.readSlave(id, sBuf), 2LL);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(sBuf), 2U), "hi");
    EXPECT_EQ(ptys.readSlave(id, sBuf), 0LL); // Pending EOF consumed as 0-byte read

    // Output post-processing OPOST + ONLCR on slave writes.
    const uint8_t sOut[] = { 'o', 'k', '\n' };
    ASSERT_EQ(ptys.writeSlave(id, sOut), 3LL);
    const int64_t mOut = ptys.readMaster(id, mBuf);
    ASSERT_GT(mOut, 0LL);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(mBuf), static_cast<size_t>(mOut)).substr(mOut - 4), "ok\r\n");

    // ECHONL, INLCR, IGNCR, OCRNL variants.
    PtyTermios t { };
    ASSERT_EQ(ptys.getTermios(id, t), 0LL);
    t.c_iflag     = kInlCr;
    t.c_oflag     = kOPost | kOCrNl;
    t.c_lflag     = kICanon | kEchoNl;
    t.c_cc[kVEol] = '!';
    ASSERT_EQ(ptys.setTermios(id, t, true), 0LL);
    const uint8_t nlAndEol[] = { 'x', '!' };
    ASSERT_EQ(ptys.writeMaster(id, nlAndEol, sig), 2LL);
    ASSERT_EQ(ptys.readSlave(id, sBuf), 2LL);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(sBuf), 2U), "x!");
    const uint8_t crIn[] = { '\r' };
    ASSERT_EQ(ptys.writeSlave(id, crIn), 1LL);
    ASSERT_EQ(ptys.readMaster(id, mBuf), 1LL);
    EXPECT_EQ(mBuf[0], '\n');

    t.c_iflag = kIgnCr;
    t.c_lflag = kICanon | kEcho | kEchoNl;
    ASSERT_EQ(ptys.setTermios(id, t, true), 0LL);
    const uint8_t ign[] = { '\r', 'y', '\n' };
    ASSERT_EQ(ptys.writeMaster(id, ign, sig), 3LL);
    ASSERT_EQ(ptys.readSlave(id, sBuf), 2LL);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(sBuf), 2U), "y\n");
}

TEST(PtyTest, HandlesSignalsRawModeWinsizeAndHangupSemantics)
{
    auto ptysPtr   = std::make_unique<PtyTable>();
    PtyTable& ptys = *ptysPtr;

    int32_t id = -1;
    ASSERT_EQ(ptys.openMaster(id), 0LL);
    ASSERT_EQ(ptys.unlock(id), 0LL);
    ASSERT_EQ(ptys.openSlave(id), 0LL);

    // Session, foreground process group, and window size updates.
    EXPECT_EQ(ptys.setControllingSession(-1, 10, 10), kErrBadCap);
    ASSERT_EQ(ptys.setControllingSession(id, 42, 42), 0LL);
    EXPECT_EQ(ptys.fgPgid(id), 42);
    EXPECT_EQ(ptys.setFgPgid(id, -5), kErrInvalidArg);
    ASSERT_EQ(ptys.setFgPgid(id, 77), 0LL);
    EXPECT_EQ(ptys.fgPgid(id), 77);

    PtyWinsize ws { 40U, 120U, 800U, 600U };
    ASSERT_EQ(ptys.setWinsize(id, ws), 0LL);
    PtyWinsize gotWs { };
    ASSERT_EQ(ptys.getWinsize(id, gotWs), 0LL);
    EXPECT_EQ(gotWs.ws_row, 40U);
    EXPECT_EQ(gotWs.ws_col, 120U);

    // ISIG triggers SIGINT (2), SIGQUIT (3), SIGTSTP (20) and echoes ^C.
    uint32_t sig        = 0U;
    const uint8_t pre[] = { 'p', 'r' };
    EXPECT_EQ(ptys.writeMaster(id, pre, sig), 2LL);
    const uint8_t sigChars[] = { 3U };
    EXPECT_EQ(ptys.writeMaster(id, sigChars, sig), 1LL);
    EXPECT_EQ(sig, 2U);
    uint8_t sBuf[16] { };
    EXPECT_EQ(ptys.readSlave(id, sBuf), kErrAgain); // NOFLSH clear flushed canon

    const uint8_t quitChar[] = { 28U };
    EXPECT_EQ(ptys.writeMaster(id, quitChar, sig), 1LL);
    EXPECT_EQ(sig, 3U);
    const uint8_t suspChar[] = { 26U };
    EXPECT_EQ(ptys.writeMaster(id, suspChar, sig), 1LL);
    EXPECT_EQ(sig, 20U);

    // Switching from canonical to raw flushes staged canon without flushInput, and VMIN=0 returns 0 immediately.
    const uint8_t staged[] = { 'r', 'a' };
    ASSERT_EQ(ptys.writeMaster(id, staged, sig), 2LL);
    PtyTermios t { };
    ASSERT_EQ(ptys.getTermios(id, t), 0LL);
    t.c_lflag     = 0U;
    t.c_cc[kVMin] = 0U;
    ASSERT_EQ(ptys.setTermios(id, t, false), 0LL);
    ASSERT_EQ(ptys.readSlave(id, sBuf), 2LL);
    EXPECT_EQ(sBuf[0], 'r');
    EXPECT_EQ(sBuf[1], 'a');
    EXPECT_EQ(ptys.readSlave(id, sBuf), 0LL); // VMIN=0 returns 0 immediately

    const uint8_t rawIn[] = { 'Z' };
    ASSERT_EQ(ptys.writeMaster(id, rawIn, sig), 1LL);
    ASSERT_EQ(ptys.readSlave(id, sBuf), 1LL);
    EXPECT_EQ(sBuf[0], 'Z');

    // Drain echo then close slave -> pollMaster shows POLLHUP and readMaster returns kErrIo.
    uint8_t mDrain[64] { };
    while (ptys.readMaster(id, mDrain) > 0LL) { }
    ptys.closeSlave(id);
    uint32_t mEvents = 0U;
    ASSERT_EQ(ptys.pollMaster(id, mEvents), 0LL);
    EXPECT_NE((mEvents & kPtyPollHup), 0U);
    EXPECT_EQ(ptys.readMaster(id, mDrain), kErrIo);

    // Invalid slot error paths.
    EXPECT_EQ(ptys.pollMaster(-1, mEvents), kErrBadCap);
    EXPECT_EQ(ptys.pollSlave(-1, mEvents), kErrBadCap);
    EXPECT_EQ(ptys.getTermios(-1, t), kErrBadCap);
    EXPECT_EQ(ptys.setTermios(-1, t), kErrBadCap);
    EXPECT_EQ(ptys.getWinsize(-1, gotWs), kErrBadCap);
    EXPECT_EQ(ptys.setWinsize(-1, ws), kErrBadCap);
    EXPECT_EQ(ptys.setFgPgid(-1, 1), kErrBadCap);
    EXPECT_EQ(ptys.writeMaster(-1, rawIn, sig), kErrBadCap);
    EXPECT_EQ(ptys.writeSlave(-1, rawIn), kErrBadCap);
    EXPECT_EQ(ptys.readMaster(-1, mDrain), kErrBadCap);
    EXPECT_EQ(ptys.readSlave(-1, sBuf), kErrBadCap);

    // Master close yields 0 EOF on slave read, POLLHUP on slave poll, and kErrIo on slave write.
    ASSERT_EQ(ptys.openSlave(id), 0LL);
    ptys.closeMaster(id);
    uint32_t sEvents = 0U;
    ASSERT_EQ(ptys.pollSlave(id, sEvents), 0LL);
    EXPECT_NE((sEvents & kPtyPollHup), 0U);
    EXPECT_EQ(ptys.readSlave(id, sBuf), 0LL);
    EXPECT_EQ(ptys.writeSlave(id, rawIn), kErrIo);
    ptys.closeSlave(id);
    EXPECT_FALSE(ptys.isActive(id));
}

TEST(PtyTest, EnforcesOwnerCredentialsAndDacOnSlaveOpen)
{
    auto ptysPtr   = std::make_unique<PtyTable>();
    PtyTable& ptys = *ptysPtr;
    victorios::sys::ProcessCredentials owner { };
    owner.uid  = 1000U;
    owner.euid = 1000U;
    owner.gid  = 1000U;
    owner.egid = 1000U;
    victorios::sys::ProcessCredentials other { };
    other.uid  = 2000U;
    other.euid = 2000U;
    other.gid  = 2000U;
    other.egid = 2000U;

    int32_t id = -1;
    ASSERT_EQ(ptys.openMaster(id, owner.euid, owner.egid), 0LL);
    ASSERT_EQ(ptys.unlock(id), 0LL);
    uint32_t uid  = 0U;
    uint32_t gid  = 0U;
    uint32_t mode = 0U;
    ASSERT_TRUE(ptys.statSlot(id, uid, gid, mode));
    EXPECT_EQ(uid, 1000U);
    EXPECT_EQ(gid, 1000U);
    EXPECT_EQ(mode, 0620U);

    EXPECT_EQ(ptys.openSlave(id, &other, victorios::sys::kAccessRead | victorios::sys::kAccessWrite),
        victorios::abi::kErrPermission);
    EXPECT_EQ(ptys.openSlave(id, &owner, victorios::sys::kAccessRead | victorios::sys::kAccessWrite), 0LL);
    ptys.closeSlave(id);
    const victorios::sys::ProcessCredentials root = victorios::sys::ProcessCredentials::root();
    EXPECT_EQ(ptys.openSlave(id, &root, victorios::sys::kAccessRead | victorios::sys::kAccessWrite), 0LL);
    ptys.closeSlave(id);
    ptys.closeMaster(id);
    EXPECT_FALSE(ptys.statSlot(id, uid, gid, mode));
}
