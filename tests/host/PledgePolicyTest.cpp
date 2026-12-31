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
}

} // namespace
