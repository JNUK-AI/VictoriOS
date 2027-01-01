#include "victorios/arch/x86_64/MachineCheck.hpp"

#include <gtest/gtest.h>
#include <unordered_map>

namespace {

using namespace victorios::arch::x86_64;

struct FakeMsr {
    static inline std::unordered_map<uint32_t, uint64_t> regs {};

    static void reset()
    {
        regs.clear();
    }

    static uint64_t readMsr(uint32_t msr) noexcept
    {
        const auto it = regs.find(msr);
        return (it != regs.end()) ? it->second : 0ULL;
    }

    static void writeMsr(uint32_t msr, uint64_t val) noexcept
    {
        regs[msr] = val;
    }
};

} // namespace

TEST(MachineCheckTest, ClassifiesAllErrorDomainsAndDecodesBankFlags)
{
    EXPECT_EQ(classifyMcaErrorCode(0x0090U), McaFaultCategory::MemoryController);
    EXPECT_EQ(classifyMcaErrorCode(0x0134U), McaFaultCategory::CacheHierarchy);
    EXPECT_EQ(classifyMcaErrorCode(0x0B00U), McaFaultCategory::BusInterconnect);
    EXPECT_EQ(classifyMcaErrorCode(0x0400U), McaFaultCategory::InternalTimer);
    EXPECT_EQ(classifyMcaErrorCode(0x0402U), McaFaultCategory::ThermalOrPower);
    EXPECT_EQ(classifyMcaErrorCode(0x0406U), McaFaultCategory::ThermalOrPower);
    EXPECT_EQ(classifyMcaErrorCode(0x0001U), McaFaultCategory::Unclassified);

    McaDecodedFault fault {};
    EXPECT_FALSE(decodeMcaBank(3U, 0x0000000000000090ULL, 0x1234ULL, 0x5678ULL, fault));
    EXPECT_EQ(fault.category, McaFaultCategory::None);

    const uint64_t status = kMciStatusVal | kMciStatusOver | kMciStatusUc | kMciStatusPcc | kMciStatusAddrv
        | kMciStatusMiscv | (0x1234ULL << 16U) | 0x0090ULL;
    ASSERT_TRUE(decodeMcaBank(7U, status, 0xDEADBEEF000ULL, 0xCAFEULL, fault));
    EXPECT_EQ(fault.bank, 7U);
    EXPECT_EQ(fault.category, McaFaultCategory::MemoryController);
    EXPECT_EQ(fault.mcaCode, 0x0090U);
    EXPECT_EQ(fault.modelCode, 0x1234U);
    EXPECT_TRUE(fault.uncorrected);
    EXPECT_TRUE(fault.overflow);
    EXPECT_TRUE(fault.processorContextCorrupt);
    EXPECT_EQ(fault.address, 0xDEADBEEF000ULL);
    EXPECT_EQ(fault.misc, 0xCAFEULL);

    // Mask address and misc when ADDRV/MISCV are clear.
    ASSERT_TRUE(decodeMcaBank(2U, kMciStatusVal | 0x0134ULL, 0x9999ULL, 0x8888ULL, fault));
    EXPECT_FALSE(fault.addressValid);
    EXPECT_FALSE(fault.miscValid);
    EXPECT_EQ(fault.address, 0ULL);
    EXPECT_EQ(fault.misc, 0ULL);
}

TEST(MachineCheckTest, ScansBanksClampsCountAndPrefersUncorrectedFault)
{
    FakeMsr::reset();
    FakeMsr::regs[kMsrMcgCap]    = 0xFFULL; // Clamp to 32 banks.
    FakeMsr::regs[kMsrMcgStatus] = 1ULL;
    // Bank 1: corrected cache error.
    FakeMsr::regs[kMsrMcBankBase + 4U + 1U] = kMciStatusVal | 0x0134ULL;
    // Bank 7: uncorrected DRAM error with address and misc.
    FakeMsr::regs[kMsrMcBankBase + (7U * 4U) + 1U] = kMciStatusVal | kMciStatusUc | kMciStatusAddrv | 0x0091ULL;
    FakeMsr::regs[kMsrMcBankBase + (7U * 4U) + 2U] = 0x0000000240000000ULL;

    McaScanSummary summary {};
    ASSERT_TRUE(scanMcaBanks<FakeMsr>(summary));
    EXPECT_EQ(summary.bankCount, kMcaMaxBanks);
    EXPECT_EQ(summary.validFaultCount, 2U);
    EXPECT_TRUE(summary.uncorrectedFound);
    EXPECT_TRUE(summary.restartIpValid);
    EXPECT_EQ(summary.firstFault.bank, 7U);
    EXPECT_EQ(summary.firstFault.category, McaFaultCategory::MemoryController);
    EXPECT_EQ(summary.firstFault.address, 0x0000000240000000ULL);

    // Host TCB stub returns zero.
    EXPECT_EQ(X86McaMsr::readMsr(kMsrMcgCap), 0ULL);

    // Clearing corrected banks zeros status MSRs and clears MCIP.
    FakeMsr::regs[kMsrMcgStatus] = kMcgStatusMcip | kMcgStatusRipv;
    clearCorrectedMcaBanks<FakeMsr>(2U);
    EXPECT_EQ(FakeMsr::regs[kMsrMcBankBase + 1U], 0ULL);
    EXPECT_EQ(FakeMsr::regs[kMsrMcBankBase + 5U], 0ULL);
    EXPECT_EQ(FakeMsr::regs[kMsrMcgStatus] & kMcgStatusMcip, 0ULL);
    X86McaMsr::writeMsr(kMsrMcgStatus, 0ULL);
}
