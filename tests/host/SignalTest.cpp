#include "victorios/libc/SignalOps.hpp"
#include "victorios/sys/SignalState.hpp"

#include <gtest/gtest.h>

using namespace victorios::sys;

TEST(SignalTest, InstallsActionsAppliesMasksAndResetsForExec)
{
    ProcessSignalTable tbl;
    tbl.resetAll();

    KernelSigAction act {
        .handler  = 0x401000ULL,
        .flags    = kSigFlagSigInfo | kSigFlagRestorer,
        .reserved = 0U,
        .restorer = 0x402000ULL,
        .mask     = signalBit(kSigNumUsr2),
    };
    EXPECT_TRUE(tbl.setAction(kSigNumUsr1, act));
    EXPECT_FALSE(tbl.setAction(0, act));
    EXPECT_FALSE(tbl.setAction(kMaxSignalNumber + 1, act));
    EXPECT_FALSE(tbl.setAction(kSigNumKill, act));
    EXPECT_FALSE(tbl.setAction(kSigNumStop, act));
    EXPECT_EQ(tbl.getAction(kSigNumUsr1).handler, 0x401000ULL);
    EXPECT_EQ(tbl.getAction(0).handler, kSigActionDefault);

    KernelSigAction ign { .handler = kSigActionIgnore };
    ASSERT_TRUE(tbl.setAction(kSigNumPipe, ign));
    EXPECT_EQ(tbl.ignoredMask(), signalBit(kSigNumPipe));
    tbl.resetForExec();
    EXPECT_EQ(tbl.getAction(kSigNumUsr1).handler, kSigActionDefault);
    EXPECT_EQ(tbl.getAction(kSigNumPipe).handler, kSigActionIgnore);
    EXPECT_EQ(tbl.ignoredMask(), signalBit(kSigNumPipe));

    bool ok = false;
    uint64_t mask
        = ProcessSignalTable::applyMask(kSigMaskBlock, signalBit(kSigNumUsr1) | signalBit(kSigNumKill), 0ULL, ok);
    EXPECT_TRUE(ok);
    EXPECT_EQ(mask, signalBit(kSigNumUsr1));

    mask = ProcessSignalTable::applyMask(kSigMaskUnblock, signalBit(kSigNumUsr1), mask, ok);
    EXPECT_TRUE(ok);
    EXPECT_EQ(mask, 0ULL);

    mask = ProcessSignalTable::applyMask(kSigMaskSet, ~0ULL, mask, ok);
    EXPECT_TRUE(ok);
    EXPECT_EQ(mask & signalBit(kSigNumKill), 0ULL);
    EXPECT_EQ(mask & signalBit(kSigNumStop), 0ULL);

    (void)ProcessSignalTable::applyMask(99, 0ULL, 0ULL, ok);
    EXPECT_FALSE(ok);

    EXPECT_FALSE(ProcessSignalTable::defaultTerminates(kSigNumChld));
    EXPECT_FALSE(ProcessSignalTable::defaultTerminates(0));
    EXPECT_TRUE(ProcessSignalTable::defaultTerminates(kSigNumTerm));
}

TEST(SignalTest, QueuesPopsSignalsTicksItimerAndComputesAltStackFrame)
{
    ProcessSignalTable tbl;
    tbl.resetAll();

    PendingSigInfo bad { .sig = 0 };
    EXPECT_FALSE(tbl.enqueueSignal(bad));

    // Standard signals coalesce: pending bit only, no queued instances.
    PendingSigInfo std1 { .sig = kSigNumUsr1, .code = -1, .pid = 42, .valueOrAddr = 0x1234ULL };
    PendingSigInfo std2 { .sig = kSigNumUsr1, .code = -1, .pid = 42, .valueOrAddr = 0x5678ULL };
    EXPECT_TRUE(tbl.enqueueSignal(std1));
    EXPECT_TRUE(tbl.enqueueSignal(std2));
    EXPECT_EQ(tbl.processPendingMask(), signalBit(kSigNumUsr1));
    EXPECT_EQ(tbl.processPendingMaskAtomic(), tbl.processPendingMask());

    // Real-time signals queue individually with their payloads.
    PendingSigInfo q1 { .sig = 40, .code = -1, .pid = 42, .valueOrAddr = 0x1234ULL };
    PendingSigInfo q2 { .sig = 40, .code = -1, .pid = 42, .valueOrAddr = 0x5678ULL };
    EXPECT_TRUE(tbl.enqueueSignal(q1));
    EXPECT_TRUE(tbl.enqueueSignal(q2));
    EXPECT_EQ(tbl.processPendingMask(), signalBit(kSigNumUsr1) | signalBit(40));

    uint64_t threadPending = signalBit(kSigNumInt);
    PendingSigInfo popped { };
    EXPECT_FALSE(tbl.popDeliverable(threadPending, 0ULL, popped));

    ASSERT_TRUE(tbl.popDeliverable(threadPending, ~0ULL, popped));
    EXPECT_EQ(popped.sig, kSigNumInt);
    EXPECT_EQ(threadPending, 0ULL);

    ASSERT_TRUE(tbl.popDeliverable(threadPending, ~0ULL, popped));
    EXPECT_EQ(popped.sig, kSigNumUsr1); // coalesced: synthesized info, one delivery
    EXPECT_NE(tbl.processPendingMask(), 0ULL);

    ASSERT_TRUE(tbl.popDeliverable(threadPending, ~0ULL, popped));
    EXPECT_EQ(popped.sig, 40);
    EXPECT_EQ(popped.valueOrAddr, 0x1234ULL);
    EXPECT_NE(tbl.processPendingMask(), 0ULL);

    ASSERT_TRUE(tbl.popDeliverable(threadPending, ~0ULL, popped));
    EXPECT_EQ(popped.sig, 40);
    EXPECT_EQ(popped.valueOrAddr, 0x5678ULL);
    EXPECT_EQ(tbl.processPendingMask(), 0ULL);

    tbl.setItimer({ victorios::sys::kItimerReal, 100ULL, 100ULL, 5ULL, 10ULL });
    EXPECT_FALSE(tbl.tickItimer(104ULL, 0ULL, 0ULL));
    uint64_t rem      = 0ULL;
    uint64_t interval = 0ULL;
    tbl.getItimer(victorios::sys::kItimerReal, 102ULL, 102ULL, rem, interval);
    EXPECT_EQ(rem, 3ULL);
    EXPECT_EQ(interval, 10ULL);

    EXPECT_TRUE(tbl.tickItimer(105ULL, 0ULL, 0ULL));
    EXPECT_NE(tbl.processPendingMask() & signalBit(kSigNumAlrm), 0ULL);
    tbl.getItimer(victorios::sys::kItimerReal, 105ULL, 105ULL, rem, interval);
    EXPECT_EQ(rem, 10ULL);

    tbl.setItimer({ victorios::sys::kItimerReal, 110ULL, 110ULL, 1ULL, 0ULL, kSigNumUsr1 });
    EXPECT_EQ(tbl.itimerSignal(victorios::sys::kItimerReal), kSigNumUsr1);
    EXPECT_TRUE(tbl.tickItimer(111ULL, 0ULL, 0ULL));
    tbl.getItimer(victorios::sys::kItimerReal, 111ULL, 111ULL, rem, interval);
    EXPECT_EQ(rem, 0ULL);
    EXPECT_EQ(interval, 0ULL);

    // ITIMER_VIRTUAL counts process user CPU ticks and fires SIGVTALRM.
    tbl.setItimer({ victorios::sys::kItimerVirtual, 0ULL, 50ULL, 5ULL, 0ULL });
    EXPECT_FALSE(tbl.tickItimer(200ULL, 54ULL, 60ULL));
    EXPECT_TRUE(tbl.tickItimer(200ULL, 55ULL, 61ULL));
    EXPECT_NE(tbl.processPendingMask() & signalBit(kSigNumVtAlrm), 0ULL);
    EXPECT_EQ(tbl.itimerSignal(victorios::sys::kItimerVirtual), kSigNumVtAlrm);
    // ITIMER_PROF counts user plus system CPU ticks and fires SIGPROF.
    tbl.setItimer({ victorios::sys::kItimerProf, 0ULL, 70ULL, 5ULL, 0ULL });
    EXPECT_FALSE(tbl.tickItimer(200ULL, 70ULL, 74ULL));
    EXPECT_TRUE(tbl.tickItimer(200ULL, 70ULL, 75ULL));
    EXPECT_NE(tbl.processPendingMask() & signalBit(kSigNumProf), 0ULL);
    EXPECT_EQ(tbl.itimerSignal(victorios::sys::kItimerProf), kSigNumProf);

    const uint64_t normFrame
        = ProcessSignalTable::computeSignalFrameAddr(0x7FFFFFFFE000ULL, 0ULL, 0ULL, kAltStackDisable, 0U);
    EXPECT_NE(normFrame, 0ULL);
    EXPECT_EQ((normFrame + 8ULL) & 0xFULL, 0ULL);

    const uint64_t altFrame
        = ProcessSignalTable::computeSignalFrameAddr(0ULL, 0x200000000000ULL, 8192ULL, 0U, kSigFlagOnStack);
    EXPECT_NE(altFrame, 0ULL);
    EXPECT_GE(altFrame, 0x200000000000ULL);
    EXPECT_LT(altFrame + sizeof(UserSignalFrame), 0x200000000000ULL + 8192ULL);

    EXPECT_EQ(ProcessSignalTable::computeSignalFrameAddr(16ULL, 0ULL, 0ULL, kAltStackDisable, 0U), 0ULL);

    tbl.resetAll();
    PendingSigInfo badThreadSig { .sig = 0, .targetTid = 77ULL };
    EXPECT_FALSE(tbl.enqueueThreadSignal(badThreadSig));
    PendingSigInfo tkill {
        .sig         = 41, // real-time: thread-directed signals queue individually
        .code        = -6,
        .pid         = 9,
        .valueOrAddr = 0ULL,
        .targetTid   = 77ULL,
    };
    EXPECT_TRUE(tbl.enqueueThreadSignal(tkill));
    EXPECT_EQ(tbl.processPendingMask(), 0ULL);
    uint64_t otherPending = signalBit(41);
    EXPECT_TRUE(tbl.popDeliverable(otherPending, ~0ULL, popped, 88ULL));
    EXPECT_EQ(popped.code, 0);
    uint64_t targetPending = signalBit(41);
    EXPECT_TRUE(tbl.popDeliverable(targetPending, ~0ULL, popped, 77ULL));
    EXPECT_EQ(popped.code, -6);
    EXPECT_EQ(popped.pid, 9);
}

TEST(SignalTest, DefinesBusSignalConstant)
{
    EXPECT_EQ(victorios::sys::kSigNumBus, 7);
    EXPECT_EQ(victorios::sys::kSigNumSegv, 11);
    EXPECT_EQ(victorios::sys::kSigNumKill, 9);
}

TEST(SignalTest, SignalBitAndItimerMapping)
{
    EXPECT_EQ(victorios::sys::signalBit(victorios::sys::kSigNumBus), 1ULL << 6);
    EXPECT_EQ(victorios::sys::signalBit(0), 0ULL);
    EXPECT_EQ(victorios::sys::defaultItimerSignal(victorios::sys::kItimerReal), victorios::sys::kSigNumAlrm);
    EXPECT_EQ(victorios::sys::defaultItimerSignal(victorios::sys::kItimerVirtual), victorios::sys::kSigNumVtAlrm);
    EXPECT_EQ(victorios::sys::defaultItimerSignal(victorios::sys::kItimerProf), victorios::sys::kSigNumProf);
}

TEST(SignalTest, QueueFullReturnsFalseAndThreadPendingBitSurvivesQueueDrain)
{
    victorios::sys::ProcessSignalTable tbl;
    victorios::sys::PendingSigInfo info { };
    info.sig  = 40;
    info.code = -1;
    info.pid  = 5;
    // Fill the queue to capacity; the next enqueue must fail.
    for (size_t i = 0U; i < victorios::sys::kMaxSignalQueue; ++i)
        ASSERT_TRUE(tbl.enqueueSignal(info));
    EXPECT_FALSE(tbl.enqueueSignal(info));

    // Thread-directed: the pending bit stays while queued instances remain,
    // so the SigReturn cascade can deliver them all.
    victorios::sys::ProcessSignalTable tbl2;
    victorios::sys::PendingSigInfo tinfo { };
    tinfo.sig       = 41;
    tinfo.code      = -6;
    tinfo.pid       = 7;
    tinfo.targetTid = 77ULL;
    ASSERT_TRUE(tbl2.enqueueThreadSignal(tinfo));
    ASSERT_TRUE(tbl2.enqueueThreadSignal(tinfo));
    uint64_t threadPending = victorios::sys::signalBit(41);
    victorios::sys::PendingSigInfo popped { };
    ASSERT_TRUE(tbl2.popDeliverable(threadPending, ~0ULL, popped, 77ULL));
    EXPECT_NE(threadPending & victorios::sys::signalBit(41), 0ULL); // one remains
    ASSERT_TRUE(tbl2.popDeliverable(threadPending, ~0ULL, popped, 77ULL));
    EXPECT_EQ(threadPending & victorios::sys::signalBit(41), 0ULL); // drained
    EXPECT_FALSE(tbl2.popDeliverable(threadPending, ~0ULL, popped, 77ULL));
}

TEST(SignalTest, Sig2StrAndStr2SigRoundTrip)
{
    char name[victorios::libc::kSig2StrMax] { };
    EXPECT_EQ(victorios::libc::sig2strCore(2, nullptr, sizeof(name)), -1);
    EXPECT_EQ(victorios::libc::sig2strCore(2, name, 2U), -1);
    EXPECT_EQ(victorios::libc::sig2strCore(999, name, sizeof(name)), -1);

    int num = 0;
    EXPECT_EQ(victorios::libc::str2sigCore(nullptr, num), -1);
    EXPECT_EQ(victorios::libc::str2sigCore("NOPE", num), -1);

    const int sigs[] { 1, 2, 9, 11, 15, 17 };
    for (int s : sigs) {
        ASSERT_EQ(victorios::libc::sig2strCore(s, name, sizeof(name)), 0);
        ASSERT_EQ(victorios::libc::str2sigCore(name, num), 0);
        EXPECT_EQ(num, s);
    }
}

TEST(SignalTest, SigContAndStopDiscardEachOther)
{
    victorios::sys::ProcessSignalTable tbl;
    victorios::sys::PendingSigInfo info { };
    info.sig = victorios::sys::kSigNumStop;
    ASSERT_TRUE(tbl.enqueueSignal(info));
    info.sig = victorios::sys::kSigNumTstp;
    ASSERT_TRUE(tbl.enqueueSignal(info));
    info.sig = victorios::sys::kSigNumCont;
    ASSERT_TRUE(tbl.enqueueSignal(info));

    uint64_t threadPending = 0ULL;
    victorios::sys::PendingSigInfo popped { };
    ASSERT_TRUE(tbl.popDeliverable(threadPending, ~0ULL, popped));
    EXPECT_EQ(popped.sig, victorios::sys::kSigNumCont);
    EXPECT_FALSE(tbl.popDeliverable(threadPending, ~0ULL, popped));

    info.sig = victorios::sys::kSigNumCont;
    ASSERT_TRUE(tbl.enqueueSignal(info));
    info.sig = victorios::sys::kSigNumStop;
    ASSERT_TRUE(tbl.enqueueSignal(info));
    ASSERT_TRUE(tbl.popDeliverable(threadPending, ~0ULL, popped));
    EXPECT_EQ(popped.sig, victorios::sys::kSigNumStop);
    EXPECT_FALSE(tbl.popDeliverable(threadPending, ~0ULL, popped));

    tbl.discardPendingSignal(0);
}
