#include "victorios/sys/PledgePolicy.hpp"

#include <gtest/gtest.h>

namespace {

TEST(PledgePolicyTest, NarrowingAndCapCeilingAreMonotonic)
{
    victorios::sys::PledgeState st {};
    EXPECT_TRUE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::ExecImage));

    const uint32_t initial = static_cast<uint32_t>(victorios::sys::PledgePromise::Stdio)
        | static_cast<uint32_t>(victorios::sys::PledgePromise::Compute)
        | static_cast<uint32_t>(victorios::sys::PledgePromise::Ipc);
    ASSERT_TRUE(victorios::sys::narrowPledge(st, initial));
    EXPECT_TRUE(st.locked);
    EXPECT_FALSE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::ExecImage));
    EXPECT_TRUE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::Exit));
    EXPECT_TRUE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::WriteDebug));
    EXPECT_TRUE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::IpcCall));
    EXPECT_FALSE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::GetTicks));

    EXPECT_FALSE(
        victorios::sys::narrowPledge(st, initial | static_cast<uint32_t>(victorios::sys::PledgePromise::Exec)));
    EXPECT_TRUE(victorios::sys::narrowPledge(st, static_cast<uint32_t>(victorios::sys::PledgePromise::Stdio)));
    EXPECT_FALSE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::IpcCall));

    ASSERT_TRUE(victorios::sys::attenuateCapCeiling(st, 0x00FFU));
    EXPECT_FALSE(victorios::sys::attenuateCapCeiling(st, 0x01FFU));
    EXPECT_TRUE(victorios::sys::attenuateCapCeiling(st, 0x000FU));
    EXPECT_EQ(st.capRightsCeiling, 0x000FU);
    EXPECT_TRUE(victorios::sys::attenuateCapCeiling(st, 0U));
    EXPECT_EQ(st.capRightsCeiling, 0U);
}

TEST(PledgePolicyTest, ClassifiesFastIpcPrivilegedAndUnknownSyscallsFailClosed)
{
    victorios::sys::PledgeState st {};
    ASSERT_TRUE(victorios::sys::narrowPledge(st, static_cast<uint32_t>(victorios::sys::PledgePromise::All)));
    EXPECT_TRUE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::IpcCallFast));
    EXPECT_TRUE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::IpcReplyRecvFast));
    EXPECT_TRUE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::CapMint));
    EXPECT_TRUE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::VmMapShared));
    EXPECT_TRUE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::SigReturn));
    EXPECT_FALSE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::PortIo));
    EXPECT_FALSE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::IrqWait));
    EXPECT_FALSE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::QueryFramePhys));
    EXPECT_FALSE(victorios::sys::isSyscallAllowed(st, victorios::abi::SyscallNumber::EdacInfo));
    EXPECT_FALSE(victorios::sys::isSyscallAllowed(st, static_cast<victorios::abi::SyscallNumber>(999ULL)));

    victorios::sys::PledgeState noIpc {};
    ASSERT_TRUE(victorios::sys::narrowPledge(noIpc, static_cast<uint32_t>(victorios::sys::PledgePromise::Compute)));
    EXPECT_FALSE(victorios::sys::isSyscallAllowed(noIpc, victorios::abi::SyscallNumber::IpcCallFast));
    EXPECT_FALSE(victorios::sys::isSyscallAllowed(noIpc, victorios::abi::SyscallNumber::IpcReplyRecvFast));
    EXPECT_FALSE(victorios::sys::isSyscallAllowed(noIpc, victorios::abi::SyscallNumber::CapMint));
    EXPECT_FALSE(victorios::sys::isSyscallAllowed(noIpc, victorios::abi::SyscallNumber::VmMapShared));
    EXPECT_FALSE(victorios::sys::isSyscallAllowed(noIpc, victorios::abi::SyscallNumber::KillTid));
    EXPECT_FALSE(victorios::sys::isSyscallAllowed(noIpc, victorios::abi::SyscallNumber::SigQueue));
}

} // namespace
