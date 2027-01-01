#include "victorios/sys/Credentials.hpp"
#include "victorios/sys/ProcessTable.hpp"

#include <gtest/gtest.h>

using namespace victorios::abi;
using namespace victorios::sys;

namespace {

ProcessCredentials makeCreds(uint32_t uid, uint32_t gid)
{
    ProcessCredentials c = ProcessCredentials::root();
    c.uid                = uid;
    c.euid               = uid;
    c.suid               = uid;
    c.gid                = gid;
    c.egid               = gid;
    c.sgid               = gid;
    return c;
}

} // namespace

TEST(CredentialsTest, RootBypassesPermissionBitsButNeedsSomeBitsSet)
{
    const ProcessCredentials root = ProcessCredentials::root();
    EXPECT_TRUE(checkFileAccess(root, 0000U, 1000U, 1000U, kAccessRead | kAccessWrite));
    EXPECT_FALSE(checkFileAccess(root, 0000U, 1000U, 1000U, kAccessExec));
    EXPECT_TRUE(checkFileAccess(root, 0100U, 1000U, 1000U, kAccessExec));
    EXPECT_TRUE(checkFileAccess(root, 0600U, 1000U, 1000U, kAccessRead | kAccessWrite));
    EXPECT_TRUE(checkFileAccess(root, 0400U, 1000U, 1000U, kAccessWrite));
    EXPECT_TRUE(checkFileAccess(root, 0000U, 1000U, 1000U, 0U));
}

TEST(CredentialsTest, OwnerGroupOtherPermissionSelection)
{
    const ProcessCredentials c = makeCreds(1000U, 100U);
    EXPECT_TRUE(checkFileAccess(c, 0700U, 1000U, 999U, kAccessRead | kAccessWrite | kAccessExec));
    EXPECT_FALSE(checkFileAccess(c, 0700U, 1001U, 100U, kAccessRead));
    EXPECT_TRUE(checkFileAccess(c, 0070U, 1001U, 100U, kAccessRead | kAccessWrite | kAccessExec));
    EXPECT_FALSE(checkFileAccess(c, 0070U, 1001U, 999U, kAccessRead | kAccessWrite | kAccessExec));
    EXPECT_TRUE(checkFileAccess(c, 0007U, 1001U, 999U, kAccessRead | kAccessWrite | kAccessExec));
    EXPECT_FALSE(checkFileAccess(c, 0644U, 1001U, 999U, kAccessWrite));
    EXPECT_TRUE(checkFileAccess(c, 0644U, 1001U, 999U, kAccessRead));
}

TEST(CredentialsTest, SupplementaryGroupsGrantGroupBits)
{
    ProcessCredentials c = makeCreds(1000U, 100U);
    c.ngroups            = 2U;
    c.groups[0]          = 200U;
    c.groups[1]          = 300U;
    EXPECT_TRUE(c.inGroup(200U));
    EXPECT_TRUE(c.inGroup(300U));
    EXPECT_TRUE(c.inGroup(100U));
    EXPECT_FALSE(c.inGroup(400U));
    EXPECT_TRUE(checkFileAccess(c, 0040U, 1001U, 200U, kAccessRead));
    EXPECT_FALSE(checkFileAccess(c, 0040U, 1001U, 400U, kAccessRead));
}

TEST(CredentialsTest, StickyBitRestrictsRemovalToOwnerAndRoot)
{
    const ProcessCredentials owner = makeCreds(1000U, 100U);
    const ProcessCredentials other = makeCreds(1001U, 100U);
    const ProcessCredentials root  = ProcessCredentials::root();
    EXPECT_TRUE(canRemoveInDir(owner, 01777U, 1000U, 1000U));
    EXPECT_FALSE(canRemoveInDir(other, 01777U, 1000U, 1000U));
    EXPECT_TRUE(canRemoveInDir(other, 01777U, 1000U, 1001U));
    EXPECT_TRUE(canRemoveInDir(root, 01777U, 1000U, 1001U));
    EXPECT_TRUE(canRemoveInDir(other, 0777U, 1000U, 1001U));
}

TEST(CredentialsTest, PrivilegedSetuidSetsAllThreeIdentifiers)
{
    ProcessCredentials c = ProcessCredentials::root();
    ASSERT_EQ(applyCredChange(c, CredChange::SetUid, 1000U, 0U), 0LL);
    EXPECT_EQ(c.uid, 1000U);
    EXPECT_EQ(c.euid, 1000U);
    EXPECT_EQ(c.suid, 1000U);
}

TEST(CredentialsTest, UnprivilegedTransitionsFollowSavedAndRealIds)
{
    ProcessCredentials c = makeCreds(1000U, 100U);
    c.suid               = 0U;
    ASSERT_EQ(applyCredChange(c, CredChange::SetEuid, 0U, 0U), 0LL);
    EXPECT_EQ(c.euid, 0U);
    EXPECT_EQ(c.uid, 1000U);
    ASSERT_EQ(applyCredChange(c, CredChange::SetUid, 1000U, 0U), 0LL);
    EXPECT_EQ(c.euid, 1000U);
    EXPECT_EQ(applyCredChange(c, CredChange::SetUid, 1001U, 0U), kErrPerm);
    EXPECT_EQ(applyCredChange(c, CredChange::SetEuid, 1001U, 0U), kErrPerm);
    EXPECT_EQ(applyCredChange(c, CredChange::SetGid, 100U, 0U), 0LL);
    EXPECT_EQ(applyCredChange(c, CredChange::SetGid, 999U, 0U), kErrPerm);
}

TEST(CredentialsTest, SetReuidUnprivilegedKeepsSavedIdSynchronized)
{
    ProcessCredentials c = makeCreds(1000U, 100U);
    c.suid               = 1000U;
    ASSERT_EQ(applyCredChange(c, CredChange::SetReuid, 1000U, 1000U), 0LL);
    EXPECT_EQ(applyCredChange(c, CredChange::SetReuid, 1001U, kNoId), kErrPerm);
    EXPECT_EQ(applyCredChange(c, CredChange::SetReuid, kNoId, 1001U), kErrPerm);
    ProcessCredentials root = ProcessCredentials::root();
    ASSERT_EQ(applyCredChange(root, CredChange::SetReuid, 1000U, 1001U), 0LL);
    EXPECT_EQ(root.uid, 1000U);
    EXPECT_EQ(root.euid, 1001U);
    EXPECT_EQ(root.suid, 1001U);
}

TEST(CredentialsTest, SetReuidDropPreventsRootRegainAndEgidZeroIsNotPrivileged)
{
    ProcessCredentials root = ProcessCredentials::root();
    ASSERT_EQ(applyCredChange(root, CredChange::SetReuid, 1000U, 1000U), 0LL);
    EXPECT_EQ(root.uid, 1000U);
    EXPECT_EQ(root.euid, 1000U);
    EXPECT_EQ(root.suid, 1000U);
    EXPECT_EQ(applyCredChange(root, CredChange::SetEuid, kRootUid, 0U), kErrPerm);

    // Changing only euid away from old real uid updates suid to the new euid.
    ProcessCredentials root2 = ProcessCredentials::root();
    ASSERT_EQ(applyCredChange(root2, CredChange::SetReuid, kNoId, 1000U), 0LL);
    EXPECT_EQ(root2.uid, kRootUid);
    EXPECT_EQ(root2.euid, 1000U);
    EXPECT_EQ(root2.suid, 1000U);
    EXPECT_EQ(applyCredChange(root2, CredChange::SetEuid, kRootUid, 0U), 0LL);

    // Non-root process with egid == 0 must not gain privileged GID switching.
    ProcessCredentials egidZero = makeCreds(1000U, 0U);
    EXPECT_EQ(applyCredChange(egidZero, CredChange::SetGid, 42U, 0U), kErrPerm);
    EXPECT_EQ(applyCredChange(egidZero, CredChange::SetEgid, 42U, 0U), kErrPerm);
    EXPECT_EQ(applyCredChange(egidZero, CredChange::SetRegid, 42U, 42U), kErrPerm);
}

TEST(CredentialsTest, ProcessTableInheritsCredentialsAndRootDirOnFork)
{
    ProcessTable table;
    ASSERT_EQ(table.createInitProcess(), 1);
    ProcessEntry* init = table.findProcess(1);
    ASSERT_NE(init, nullptr);
    EXPECT_TRUE(init->creds.isRoot());
    init->creds.uid       = 1000U;
    init->creds.euid      = 1000U;
    init->creds.ngroups   = 1U;
    init->creds.groups[0] = 100U;
    ASSERT_TRUE(table.setRootDir(1, "/tmp/jail", 9U));
    const int32_t child = table.forkProcess(1);
    ASSERT_GT(child, 0);
    const ProcessEntry* kid = table.findProcess(child);
    ASSERT_NE(kid, nullptr);
    EXPECT_EQ(kid->creds.uid, 1000U);
    EXPECT_EQ(kid->creds.euid, 1000U);
    EXPECT_EQ(kid->creds.ngroups, 1U);
    EXPECT_EQ(kid->creds.groups[0], 100U);
    EXPECT_EQ(kid->rootDir[0], '/');
    EXPECT_EQ(kid->rootDir[5], 'j');
    EXPECT_EQ(kid->clientSlot, victorios::sys::kUnboundClientSlot);
    EXPECT_EQ(table.findByClientSlot(victorios::sys::kUnboundClientSlot), nullptr);
}

TEST(CredentialsTest, ComputesStandardSha256Digests)
{
    using victorios::sys::Sha256;
    using victorios::sys::Sha256Digest;

    Sha256Digest empty {};
    Sha256::compute(nullptr, 0U, empty);
    const uint8_t expEmpty[32] { 0xE3U, 0xB0U, 0xC4U, 0x42U, 0x98U, 0xFCU, 0x1CU, 0x14U, 0x9AU, 0xFBU, 0xF4U, 0xC8U,
        0x99U, 0x6FU, 0xB9U, 0x24U, 0x27U, 0xAEU, 0x41U, 0xE4U, 0x64U, 0x9BU, 0x93U, 0x4CU, 0xA4U, 0x95U, 0x99U, 0x1BU,
        0x78U, 0x52U, 0xB8U, 0x55U };
    Sha256Digest expEmptyD {};
    for (size_t i = 0U; i < 32U; ++i)
        expEmptyD.bytes[i] = expEmpty[i];
    EXPECT_TRUE(empty.equals(expEmptyD));

    const uint8_t abc[] = "abc";
    Sha256Digest abcDigest {};
    Sha256::compute(abc, 3U, abcDigest);
    const uint8_t expAbc[32] { 0xBAU, 0x78U, 0x16U, 0xBFU, 0x8FU, 0x01U, 0xCFU, 0xEAU, 0x41U, 0x41U, 0x40U, 0xDEU,
        0x5DU, 0xAEU, 0x22U, 0x23U, 0xB0U, 0x03U, 0x61U, 0xA3U, 0x96U, 0x17U, 0x7AU, 0x9CU, 0xB4U, 0x10U, 0xFFU, 0x61U,
        0xF2U, 0x00U, 0x15U, 0xADU };
    Sha256Digest expAbcD {};
    for (size_t i = 0U; i < 32U; ++i)
        expAbcD.bytes[i] = expAbc[i];
    EXPECT_TRUE(abcDigest.equals(expAbcD));
    EXPECT_FALSE(abcDigest.equals(empty));

    // Streaming update across 64-byte block boundary matches single-shot compute.
    uint8_t msg[70] {};
    for (size_t i = 0U; i < sizeof(msg); ++i)
        msg[i] = static_cast<uint8_t>('a' + (i % 26U));
    Sha256Digest single {};
    Sha256::compute(msg, sizeof(msg), single);
    Sha256 stream;
    stream.update(msg, 30U);
    stream.update(msg + 30U, 40U);
    Sha256Digest streamed {};
    stream.finalize(streamed);
    EXPECT_TRUE(single.equals(streamed));
}

TEST(CredentialsTest, PayloadMaxClampPreservesCallerCredsAndWriteRestoresTail)
{
    victorios::ipc::SharedIpcBuffer buf {};
    ProcessCredentials user = makeCreds(1000U, 1000U);
    writeCallerCreds(buf, user);

    // Payload bounded to kIpcPayloadMax leaves credential tail untouched.
    for (size_t i = 0U; i < victorios::ipc::kIpcPayloadMax; ++i)
        buf.data[i] = 0xAAU;
    const ProcessCredentials afterClamp = readCallerCreds(buf);
    EXPECT_EQ(afterClamp.uid, 1000U);
    EXPECT_EQ(afterClamp.euid, 1000U);

    // Clobbering tail with zeros then calling writeCallerCreds restores non-root creds.
    for (size_t i = victorios::ipc::kIpcPayloadMax; i < victorios::ipc::kIpcDataMax; ++i)
        buf.data[i] = 0U;
    writeCallerCreds(buf, user);
    const ProcessCredentials restored = readCallerCreds(buf);
    EXPECT_EQ(restored.uid, 1000U);
    EXPECT_EQ(restored.euid, 1000U);
}
