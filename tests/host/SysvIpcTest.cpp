#include "victorios/sys/SysvIpc.hpp"

#include <cstring>
#include <gtest/gtest.h>

using namespace victorios::abi;
using namespace victorios::sys;

TEST(SysvIpcTest, ManagesMessageQueueLifecycleAndErrors)
{
    SysvIpcTable ipc;
    ipc.reset();

    EXPECT_EQ(ipc.msgget(1234, 0644, 10LL), kErrNoEnt);
    const int64_t qid = ipc.msgget(1234, kIpcCreat | kIpcExcl | 0644, 10LL);
    ASSERT_GE(qid, 0LL);
    EXPECT_EQ(ipc.msgget(1234, kIpcCreat | kIpcExcl | 0644, 10LL), kErrExist);
    EXPECT_EQ(ipc.msgget(1234, 0, 10LL), qid);

    const uint8_t msg[] = "hello-msg";
    EXPECT_EQ(ipc.msgsnd(static_cast<int32_t>(qid), 1LL, msg, sizeof(msg), { 7, 11LL }), 0LL);
    EXPECT_EQ(ipc.msgsnd(99, 1LL, msg, sizeof(msg), { 7, 11LL }), kErrInvalidArg);
    EXPECT_EQ(ipc.msgsnd(static_cast<int32_t>(qid), 0LL, msg, sizeof(msg), { 7, 11LL }), kErrInvalidArg);

    SysvMsgQueue st {};
    ASSERT_EQ(ipc.msgctl(static_cast<int32_t>(qid), kIpcStat, st, 12LL), 0LL);
    EXPECT_EQ(st.qnum, 1U);
    EXPECT_EQ(st.cbytes, sizeof(msg));
    EXPECT_EQ(st.lspid, 7);
    EXPECT_EQ(st.stime, 11LL);

    uint8_t rx[32] {};
    int64_t rxType = 0LL;
    EXPECT_EQ(ipc.msgrcv({ static_cast<int32_t>(qid), 2LL, rx, sizeof(rx) }, rxType, { 8, 12LL }), kErrNoMsg);
    EXPECT_EQ(ipc.msgrcv({ static_cast<int32_t>(qid), 1LL, rx, 2U }, rxType, { 8, 12LL }), kErrMsgSize);
    ASSERT_EQ(ipc.msgrcv({ static_cast<int32_t>(qid), 1LL, rx, sizeof(rx) }, rxType, { 8, 12LL }),
        static_cast<int64_t>(sizeof(msg)));
    EXPECT_EQ(rxType, 1LL);
    EXPECT_EQ(std::memcmp(rx, msg, sizeof(msg)), 0);

    st.mode   = 0600U;
    st.qbytes = 4096ULL;
    EXPECT_EQ(ipc.msgctl(static_cast<int32_t>(qid), kIpcSet, st, 13LL), 0LL);
    EXPECT_EQ(ipc.msgctl(static_cast<int32_t>(qid), 99, st, 13LL), kErrInvalidArg);
    EXPECT_EQ(ipc.msgctl(static_cast<int32_t>(qid), kIpcRmid, st, 14LL), 0LL);
    EXPECT_EQ(ipc.msgctl(static_cast<int32_t>(qid), kIpcStat, st, 14LL), kErrInvalidArg);
}

TEST(SysvIpcTest, ManagesSemaphoreSetsAndSharedMemoryMetadata)
{
    SysvIpcTable ipc;
    ipc.reset();

    EXPECT_EQ(ipc.semget(55, 1, 0644, 10LL), kErrNoEnt);
    EXPECT_EQ(ipc.semget(55, 0, kIpcCreat | 0644, 10LL), kErrInvalidArg);
    const int64_t sid = ipc.semget(55, 2, kIpcCreat | kIpcExcl | 0644, 10LL);
    ASSERT_GE(sid, 0LL);
    EXPECT_EQ(ipc.semget(55, 4, 0, 10LL), kErrInvalidArg);

    SysvSemSet semInfo {};
    EXPECT_EQ(ipc.semctl({ static_cast<int32_t>(sid), 0, kSemSetVal, 5 }, semInfo, { 9, 11LL }), 0LL);
    EXPECT_EQ(ipc.semctl({ static_cast<int32_t>(sid), 0, kSemGetVal, 0 }, semInfo, { 9, 11LL }), 5LL);
    EXPECT_EQ(ipc.semctl({ static_cast<int32_t>(sid), 0, kSemGetPid, 0 }, semInfo, { 9, 11LL }), 9LL);
    EXPECT_EQ(ipc.semctl({ static_cast<int32_t>(sid), 0, kSemSetVal, -1 }, semInfo, { 9, 11LL }), kErrRange);
    EXPECT_EQ(ipc.semop(static_cast<int32_t>(sid), 0U, -6, 0, { 9, 12LL }), kErrAgain);
    EXPECT_EQ(ipc.semctl({ static_cast<int32_t>(sid), 0, kSemGetNcnt, 0 }, semInfo, { 9, 11LL }), 0LL);
    EXPECT_EQ(ipc.semop(static_cast<int32_t>(sid), 0U, -3, 0, { 9, 12LL }), 0LL);
    EXPECT_EQ(ipc.semctl({ static_cast<int32_t>(sid), 0, kSemGetNcnt, 0 }, semInfo, { 9, 11LL }), 0LL);
    EXPECT_EQ(ipc.semop(static_cast<int32_t>(sid), 0U, 0, 0, { 9, 12LL }), kErrAgain);
    EXPECT_EQ(ipc.semctl({ static_cast<int32_t>(sid), 0, kSemGetZcnt, 0 }, semInfo, { 9, 11LL }), 0LL);
    EXPECT_EQ(ipc.semop(static_cast<int32_t>(sid), 1U, 0, 0, { 9, 12LL }), 0LL);
    EXPECT_EQ(ipc.semctl({ static_cast<int32_t>(sid), 0, kIpcStat, 0 }, semInfo, { 9, 12LL }), 0LL);
    EXPECT_EQ(semInfo.values[0], 2);
    EXPECT_EQ(ipc.semctl({ static_cast<int32_t>(sid), 0, kIpcSet, 0600 }, semInfo, { 9, 13LL }), 0LL);
    EXPECT_EQ(ipc.semctl({ static_cast<int32_t>(sid), 0, kIpcRmid, 0 }, semInfo, { 9, 14LL }), 0LL);

    EXPECT_EQ(ipc.shmget(77, 4096ULL, 0644, { 3, 20LL }), kErrNoEnt);
    const int64_t shmid = ipc.shmget(77, 4096ULL, kIpcCreat | kIpcExcl | 0644, { 3, 20LL });
    ASSERT_GE(shmid, 0LL);
    SysvShmSeg seg {};
    ASSERT_EQ(ipc.shmctl(static_cast<int32_t>(shmid), kShmAttach, 0U, seg, { 4, 21LL }), 0LL);
    EXPECT_EQ(seg.nattch, 1ULL);
    EXPECT_EQ(seg.lpid, 4);
    EXPECT_EQ(ipc.shmctl(static_cast<int32_t>(shmid), kIpcSet, 0600U, seg, { 4, 22LL }), 0LL);
    EXPECT_EQ(ipc.shmctl(static_cast<int32_t>(shmid), kIpcStat, 0U, seg, { 4, 22LL }), 0LL);
    EXPECT_EQ(seg.mode, 0600U);
    EXPECT_EQ(ipc.shmctl(static_cast<int32_t>(shmid), kShmDetach, 0U, seg, { 4, 23LL }), 0LL);
    EXPECT_EQ(ipc.shmctl(static_cast<int32_t>(shmid), kIpcRmid, 0U, seg, { 4, 24LL }), 0LL);

    // The segment accessor exposes backing-store fields for `shmat`.
    const int64_t shmid2 = ipc.shmget(78, 8192ULL, kIpcCreat | 0644, { 3, 25LL });
    ASSERT_GE(shmid2, 0LL);
    auto* seg2 = ipc.shmAt(static_cast<int32_t>(shmid2));
    ASSERT_NE(seg2, nullptr);
    EXPECT_EQ(seg2->sizeBytes, 8192ULL);
    EXPECT_EQ(seg2->physBase, 0ULL);
    seg2->physBase    = 0x12345000ULL;
    seg2->virtBacking = 0x20000000ULL;
    EXPECT_EQ(ipc.shmAt(static_cast<int32_t>(shmid2))->physBase, 0x12345000ULL);
    EXPECT_EQ(ipc.shmAt(999), nullptr);
    SysvShmSeg dummy {};
    EXPECT_EQ(ipc.shmctl(static_cast<int32_t>(shmid2), kIpcRmid, 0U, dummy, { 3, 26LL }), 0LL);
    EXPECT_EQ(ipc.shmAt(static_cast<int32_t>(shmid2)), nullptr);
}

TEST(SysvIpcTest, EnforcesOwnershipAndDacAcrossQueuesSemaphoresAndShm)
{
    SysvIpcTable ipc;
    ProcessCredentials owner {};
    owner.uid  = 1000U;
    owner.euid = 1000U;
    owner.gid  = 1000U;
    owner.egid = 1000U;
    ProcessCredentials other {};
    other.uid                     = 2000U;
    other.euid                    = 2000U;
    other.gid                     = 2000U;
    other.egid                    = 2000U;
    const ProcessCredentials root = ProcessCredentials::root();

    const int64_t qid = ipc.msgget(101, kIpcCreat | 0600, 1LL, &owner);
    ASSERT_GE(qid, 0LL);
    const uint8_t payload[2] { 'o', 'k' };
    EXPECT_EQ(ipc.msgget(101, 0600, 2LL, &other), kErrPermission);
    EXPECT_EQ(ipc.msgsnd(static_cast<int32_t>(qid), 1LL, payload, 2U, { 2, 2LL, &other }), kErrPermission);
    EXPECT_EQ(ipc.msgsnd(static_cast<int32_t>(qid), 1LL, payload, 2U, { 1, 2LL, &owner }), 0LL);
    uint8_t rx[4] {};
    int64_t outType = 0LL;
    EXPECT_EQ(ipc.msgrcv({ static_cast<int32_t>(qid), 0LL, rx, 4U }, outType, { 2, 3LL, &other }), kErrPermission);
    SysvMsgQueue qInfo {};
    EXPECT_EQ(ipc.msgctl(static_cast<int32_t>(qid), kIpcRmid, qInfo, 3LL, &other), kErrPerm);
    EXPECT_EQ(ipc.msgctl(static_cast<int32_t>(qid), kIpcSet, qInfo, 3LL, &other), kErrPerm);
    EXPECT_EQ(ipc.msgctl(static_cast<int32_t>(qid), kIpcStat, qInfo, 3LL, &other), kErrPermission);
    EXPECT_EQ(ipc.msgctl(static_cast<int32_t>(qid), kIpcRmid, qInfo, 4LL, &root), 0LL);

    const int64_t sid = ipc.semget(102, 1, kIpcCreat | 0600, 1LL, &owner);
    ASSERT_GE(sid, 0LL);
    SysvSemSet semInfo {};
    EXPECT_EQ(ipc.semget(102, 1, 0600, 2LL, &other), kErrPermission);
    EXPECT_EQ(ipc.semop(static_cast<int32_t>(sid), 0U, 1, 0, { 2, 2LL, &other }), kErrPermission);
    EXPECT_EQ(ipc.semctl({ static_cast<int32_t>(sid), 0, kSemGetVal, 0 }, semInfo, { 2, 2LL, &other }), kErrPermission);
    EXPECT_EQ(ipc.semctl({ static_cast<int32_t>(sid), 0, kSemSetVal, 2 }, semInfo, { 2, 2LL, &other }), kErrPermission);
    EXPECT_EQ(ipc.semctl({ static_cast<int32_t>(sid), 0, kIpcRmid, 0 }, semInfo, { 2, 2LL, &other }), kErrPerm);
    EXPECT_EQ(ipc.semctl({ static_cast<int32_t>(sid), 0, kIpcRmid, 0 }, semInfo, { 1, 3LL, &owner }), 0LL);

    const int64_t shmid = ipc.shmget(103, 4096ULL, kIpcCreat | 0644, { 1, 1LL, &owner });
    ASSERT_GE(shmid, 0LL);
    SysvShmSeg seg {};
    EXPECT_EQ(ipc.shmctl(static_cast<int32_t>(shmid), kShmAttach, 0U, seg, { 2, 2LL, &other }), kErrPermission);
    EXPECT_EQ(ipc.shmctl(static_cast<int32_t>(shmid), kShmAttach, 010000U, seg, { 2, 2LL, &other }), 0LL);
    EXPECT_FALSE(ipc.canRemoveShm(static_cast<int32_t>(shmid), &other));
    EXPECT_TRUE(ipc.canRemoveShm(static_cast<int32_t>(shmid), &owner));
    EXPECT_TRUE(ipc.canRemoveShm(static_cast<int32_t>(shmid), &root));
    EXPECT_EQ(ipc.shmctl(static_cast<int32_t>(shmid), kIpcRmid, 0U, seg, { 2, 2LL, &other }), kErrPerm);
    EXPECT_EQ(ipc.shmctl(static_cast<int32_t>(shmid), kIpcRmid, 0U, seg, { 1, 3LL, &owner }), 0LL);
}

TEST(SysvIpcTest, MsgrcvTruncatesOnlyWithAllowTruncateAndUpdatesCbytes)
{
    SysvIpcTable sysv;
    ProcessCredentials creds {};
    creds.uid  = 1000U;
    creds.euid = 1000U;
    creds.suid = 1000U;
    creds.gid  = 1000U;
    creds.egid = 1000U;
    creds.sgid = 1000U;

    const int64_t qid = sysv.msgget(0, kIpcCreat | 0600, 100LL, &creds);
    ASSERT_GE(qid, 0LL);
    const uint8_t msg[12] { 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l' };
    ASSERT_EQ(sysv.msgsnd(static_cast<int32_t>(qid), 7LL, msg, sizeof(msg), { 1, 101LL, &creds }), 0LL);

    int64_t outType = 0LL;
    uint8_t outBuf[4] {};
    EXPECT_EQ(
        sysv.msgrcv({ static_cast<int32_t>(qid), 0LL, outBuf, sizeof(outBuf), false }, outType, { 1, 102LL, &creds }),
        kErrMsgSize);
    EXPECT_EQ(
        sysv.msgrcv({ static_cast<int32_t>(qid), 0LL, outBuf, sizeof(outBuf), true }, outType, { 1, 102LL, &creds }),
        4LL);
    EXPECT_EQ(outType, 7LL);
    EXPECT_EQ(std::memcmp(outBuf, "abcd", 4U), 0);

    SysvMsgQueue statQ {};
    ASSERT_EQ(sysv.msgctl(static_cast<int32_t>(qid), kIpcStat, statQ, 103LL, &creds), 0LL);
    EXPECT_EQ(statQ.cbytes, 0ULL);
    EXPECT_EQ(statQ.qnum, 0U);

    // Enforce SEMVMX upper bound on SETVAL and positive semop deltas.
    const int64_t semid = sysv.semget(0x5555, 1, kIpcCreat | 0x180, 104LL, &creds);
    ASSERT_GE(semid, 0LL);
    SysvSemSet semInfo {};
    EXPECT_EQ(sysv.semctl({ static_cast<int32_t>(semid), 0, kSemSetVal, kSemVmx + 1 }, semInfo, { 1, 105LL, &creds }),
        kErrRange);
    EXPECT_EQ(sysv.semctl({ static_cast<int32_t>(semid), 0, kSemSetVal, kSemVmx }, semInfo, { 1, 106LL, &creds }), 0LL);
    EXPECT_EQ(sysv.semop(static_cast<int32_t>(semid), 0U, 1, 0, { 1, 107LL, &creds }), kErrRange);

    // Deferred IPC_RMID keeps shm segment alive until last detach.
    const int64_t shmid = sysv.shmget(0x6666, 4096ULL, kIpcCreat | 0x180, { 1, 108LL, &creds });
    ASSERT_GE(shmid, 0LL);
    SysvShmSeg seg {};
    ASSERT_EQ(sysv.shmctl(static_cast<int32_t>(shmid), kShmAttach, 0U, seg, { 1, 109LL, &creds }), 0LL);
    EXPECT_EQ(seg.nattch, 1ULL);
    ASSERT_EQ(sysv.shmctl(static_cast<int32_t>(shmid), kIpcRmid, 0U, seg, { 1, 110LL, &creds }), 0LL);
    ASSERT_NE(sysv.shmAt(static_cast<int32_t>(shmid)), nullptr);
    EXPECT_TRUE(sysv.shmAt(static_cast<int32_t>(shmid))->markedRemove);
    ASSERT_EQ(sysv.shmctl(static_cast<int32_t>(shmid), kShmDetach, 0U, seg, { 1, 111LL, &creds }), 0LL);
    EXPECT_EQ(sysv.shmAt(static_cast<int32_t>(shmid)), nullptr);
}
