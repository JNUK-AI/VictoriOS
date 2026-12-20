#include "victorios/sys/Credentials.hpp"
#include "victorios/sys/ProcessTable.hpp"

#include <gtest/gtest.h>

using namespace victorios::abi;
using namespace victorios::sys;

namespace {

ProcessCredentials makeCreds(uint32_t uid, uint32_t gid)
{
    ProcessCredentials c = ProcessCredentials::root();
    c.uid = uid;
    c.euid = uid;
    c.suid = uid;
    c.gid = gid;
    c.egid = gid;
    c.sgid = gid;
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
    c.ngroups = 2U;
    c.groups[0] = 200U;
    c.groups[1] = 300U;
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
    const ProcessCredentials root = ProcessCredentials::root();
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
    c.suid = 0U;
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
    c.suid = 1000U;
    ASSERT_EQ(applyCredChange(c, CredChange::SetReuid, 1000U, 1000U), 0LL);
    EXPECT_EQ(applyCredChange(c, CredChange::SetReuid, 1001U, kNoId), kErrPerm);
    EXPECT_EQ(applyCredChange(c, CredChange::SetReuid, kNoId, 1001U), kErrPerm);
    ProcessCredentials root = ProcessCredentials::root();
    ASSERT_EQ(applyCredChange(root, CredChange::SetReuid, 1000U, 1001U), 0LL);
    EXPECT_EQ(root.uid, 1000U);
    EXPECT_EQ(root.euid, 1001U);
    EXPECT_EQ(root.suid, kRootUid);
}

TEST(CredentialsTest, ProcessTableInheritsCredentialsAndRootDirOnFork)
{
    ProcessTable table;
    ASSERT_EQ(table.createInitProcess(), 1);
    ProcessEntry* init = table.findProcess(1);
    ASSERT_NE(init, nullptr);
    EXPECT_TRUE(init->creds.isRoot());
    init->creds.uid = 1000U;
    init->creds.euid = 1000U;
    init->creds.ngroups = 1U;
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
}
