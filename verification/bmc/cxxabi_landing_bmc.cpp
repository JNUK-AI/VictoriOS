// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 12 -ffreestanding -Ilibc/include
#include "victorios/abi/Syscall.hpp"
#include "victorios/elf/Elf64.hpp"
#include "victorios/elf/ExecOps.hpp"
#include "victorios/elf/PhdrWalkOps.hpp"
#include "victorios/libc/MadviseOps.hpp"
#include "victorios/libc/Runtime.hpp"
#include "victorios/libc/ThreadAtExit.hpp"

#include <assert.h>
#include <elf.h>
#include <link.h>
#include <stdint.h>

extern "C" int __VERIFIER_nondet_int(void);
extern "C" unsigned short __VERIFIER_nondet_ushort(void);
extern "C" unsigned long long __VERIFIER_nondet_ulonglong(void);

static int g_bmcOrder[4] {};
static uint32_t g_bmcCount = 0U;

static void bmcRecordDtor(void* raw) noexcept
{
    const uint64_t id = __builtin_bit_cast(uint64_t, raw);
    if (g_bmcCount < 4U) {
        g_bmcOrder[g_bmcCount++] = static_cast<int>(id);
    }
}

int main()
{
    static_assert(sizeof(Elf64_Ehdr) == sizeof(victorios::elf::Elf64Header));
    static_assert(sizeof(Elf64_Phdr) == sizeof(victorios::elf::Elf64ProgramHeader));
    static_assert(PT_GNU_EH_FRAME == victorios::elf::kProgramTypeGnuEhFrame);
    static_assert(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmProtect) != 0ULL);

    const uint64_t freeMem = __VERIFIER_nondet_ulonglong();
    const uint64_t staged  = victorios::elf::selectExecStagingBytes(freeMem);
    assert(staged >= victorios::abi::kFallbackExecImageBytes);
    assert(staged <= victorios::abi::kMaxExecImageBytes);

    victorios::libc::ThreadAtExitRegistryImpl<4U> reg;
    assert(reg.registerDtor(&bmcRecordDtor, __builtin_bit_cast(void*, uint64_t { 1ULL }), nullptr));
    assert(reg.registerDtor(&bmcRecordDtor, __builtin_bit_cast(void*, uint64_t { 2ULL }), nullptr));
    reg.runAll();
    assert(g_bmcCount == 2U);
    assert(g_bmcOrder[0] == 2);
    assert(g_bmcOrder[1] == 1);
    assert(reg.count() == 0U);

    victorios::elf::Elf64ProgramHeader phdrs[2] {};
    phdrs[0].type          = victorios::elf::kProgramTypePhdr;
    phdrs[0].vaddr         = 0x40ULL;
    phdrs[1].type          = victorios::elf::kProgramTypeLoad;
    phdrs[1].vaddr         = 0x0ULL;
    phdrs[1].memsz         = 0x2000ULL;
    const uint64_t rtPhdr  = __VERIFIER_nondet_ulonglong();
    const uint16_t rawCnt  = __VERIFIER_nondet_ushort();
    const uint16_t bounded = rawCnt <= 2U ? rawCnt : 2U;
    uint64_t bias          = 0ULL;
    if (victorios::elf::computeStaticPieLoadBias(rtPhdr, phdrs, bounded, bias)) {
        assert(bias <= rtPhdr);
        assert(rtPhdr < victorios::abi::kUserCanonicalLimit);
        assert(victorios::abi::isCanonicalUserAddress(rtPhdr));
    }

    const uint64_t addr = __VERIFIER_nondet_ulonglong();
    const uint64_t len  = __VERIFIER_nondet_ulonglong();
    const int advice    = __VERIFIER_nondet_int();
    if (victorios::libc::isValidMadviseRequest(addr, static_cast<size_t>(len), advice)) {
        assert((addr & 0xFFFULL) == 0ULL);
        assert((advice >= victorios::libc::kMadvNormal) && (advice <= victorios::libc::kMadvDontNeed));
        assert(addr < victorios::abi::kUserCanonicalLimit);
        assert(len <= (victorios::abi::kUserCanonicalLimit - addr));
    }

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
