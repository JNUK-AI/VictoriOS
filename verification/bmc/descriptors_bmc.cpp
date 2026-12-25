#include "victorios/arch/x86_64/Descriptors.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic unsigned 8-bit integer supplied by the model checker.
/// @return Nondeterministic 8-bit value.
uint8_t __VERIFIER_nondet_uchar(void);

/// @brief Symbolic unsigned 64-bit integer supplied by the model checker.
/// @return Nondeterministic 64-bit value.
uint64_t __VERIFIER_nondet_ulong(void);
}

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Bounded model checking entry point for Descriptors.hpp.
/// @return Zero when every assertion holds.
int main()
{
    VICTORIOS_VERIFY_ASSERT(sizeof(victorios::arch::x86_64::Tss64) == 104U);
    VICTORIOS_VERIFY_ASSERT(sizeof(victorios::arch::x86_64::GdtDescriptor) == 10U);
    VICTORIOS_VERIFY_ASSERT(sizeof(victorios::arch::x86_64::IdtEntry) == 16U);

    const uint64_t tssAddr = __VERIFIER_nondet_ulong();
    victorios::arch::x86_64::GdtTable gdt;
    gdt.initialize(tssAddr);

    // Verify 64-bit TSS base splits cleanly across slots 5 and 6.
    const uint64_t low = gdt.entries[5];
    const uint64_t high = gdt.entries[6];
    const uint64_t decodedBase = ((low >> 16U) & 0xFFFFULL) | (((low >> 32U) & 0xFFULL) << 16U)
        | (((low >> 56U) & 0xFFULL) << 24U) | ((high & 0xFFFFFFFFULL) << 32U);
    VICTORIOS_VERIFY_ASSERT(decodedBase == tssAddr);

    // Verify IDT gate handler address and IST index encoding.
    const uint64_t handler = __VERIFIER_nondet_ulong();
    const uint8_t ist = __VERIFIER_nondet_uchar();
    victorios::arch::x86_64::IdtTable idt;
    idt.setGate(victorios::arch::x86_64::kVectorDoubleFault, handler, victorios::arch::x86_64::kSelectorKernelCode,
        victorios::arch::x86_64::kIdtAttrInterruptGate, ist);
    const victorios::arch::x86_64::IdtEntry& entry = idt.entries[victorios::arch::x86_64::kVectorDoubleFault];

    const uint64_t decodedHandler = static_cast<uint64_t>(entry.offsetLow)
        | (static_cast<uint64_t>(entry.offsetMid) << 16U) | (static_cast<uint64_t>(entry.offsetHigh) << 32U);
    VICTORIOS_VERIFY_ASSERT(decodedHandler == handler);
    VICTORIOS_VERIFY_ASSERT(entry.selector == victorios::arch::x86_64::kSelectorKernelCode);
    VICTORIOS_VERIFY_ASSERT(entry.ist == (ist & 0x07U));

    idt.setGate(victorios::arch::x86_64::kVectorDebug, handler, victorios::arch::x86_64::kSelectorKernelCode,
        victorios::arch::x86_64::kIdtAttrInterruptGate, 4U);
    VICTORIOS_VERIFY_ASSERT(victorios::arch::x86_64::kVectorDebug == 1U);
    VICTORIOS_VERIFY_ASSERT(idt.entries[victorios::arch::x86_64::kVectorDebug].ist == 4U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
