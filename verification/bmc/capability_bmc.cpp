#include "victorios/ipc/Capability.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic unsigned 8-bit integer supplied by the model checker.
/// @return Nondeterministic 8-bit value.
uint8_t __VERIFIER_nondet_uchar(void);

/// @brief Symbolic unsigned 16-bit integer supplied by the model checker.
/// @return Nondeterministic 16-bit value.
uint16_t __VERIFIER_nondet_ushort(void);

/// @brief Symbolic unsigned 32-bit integer supplied by the model checker.
/// @return Nondeterministic 32-bit value.
uint32_t __VERIFIER_nondet_uint(void);

/// @brief Symbolic unsigned 64-bit integer supplied by the model checker.
/// @return Nondeterministic 64-bit value.
uint64_t __VERIFIER_nondet_ulong(void);
}

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assume(int condition);
extern "C" void __VERIFIER_assert(int condition);
/// @brief Constrain symbolic execution to paths where condition holds.
#define VICTORIOS_VERIFY_ASSUME(condition) __VERIFIER_assume(condition)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
/// @brief Constrain symbolic execution to paths where condition holds.
#define VICTORIOS_VERIFY_ASSUME(condition) __CPROVER_assume(condition)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
/// @brief Constrain symbolic execution to paths where condition holds.
#define VICTORIOS_VERIFY_ASSUME(condition) \
    do {                                   \
        if (!(condition))                  \
            return;                        \
    } while (0)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Verify monotonic attenuation and query helpers on CapabilityRights.
static void verifyCapabilityRights()
{
    const uint32_t mask = __VERIFIER_nondet_uint();
    const uint32_t allowed1 = __VERIFIER_nondet_uint();
    const uint32_t allowed2 = __VERIFIER_nondet_uint();
    const uint32_t required = __VERIFIER_nondet_uint();

    const victorios::ipc::CapabilityRights rights { mask };
    VICTORIOS_VERIFY_ASSERT(rights.canRead() == ((mask & victorios::ipc::kRightRead) != 0U));
    VICTORIOS_VERIFY_ASSERT(rights.canWrite() == ((mask & victorios::ipc::kRightWrite) != 0U));
    VICTORIOS_VERIFY_ASSERT(rights.canGrant() == ((mask & victorios::ipc::kRightGrant) != 0U));
    VICTORIOS_VERIFY_ASSERT(rights.contains(required) == ((mask & required) == required));

    const victorios::ipc::CapabilityRights step1 = rights.attenuate(allowed1);
    VICTORIOS_VERIFY_ASSERT((step1.mask & ~mask) == 0U);
    VICTORIOS_VERIFY_ASSERT((step1.mask & ~victorios::ipc::kRightAll) == 0U);

    const victorios::ipc::CapabilityRights step2 = step1.attenuate(allowed2);
    VICTORIOS_VERIFY_ASSERT((step2.mask & ~mask) == 0U);
    VICTORIOS_VERIFY_ASSERT((step2.mask & ~allowed1) == 0U);
    VICTORIOS_VERIFY_ASSERT((step2.mask & ~allowed2) == 0U);
    VICTORIOS_VERIFY_ASSERT((step2.mask & ~victorios::ipc::kRightAll) == 0U);
}

/// @brief Verify monotonic attenuation and badge immutability on Capability::mint.
static void verifyCapabilityMint()
{
    const uint8_t rawKind = __VERIFIER_nondet_uchar();
    VICTORIOS_VERIFY_ASSUME(rawKind <= static_cast<uint8_t>(victorios::ipc::CapabilityKind::IoPort));

    const victorios::ipc::Capability input {
        .kind = static_cast<victorios::ipc::CapabilityKind>(rawKind),
        .rights = victorios::ipc::CapabilityRights { __VERIFIER_nondet_uint() },
        .objectId = __VERIFIER_nondet_ulong(),
        .badge = __VERIFIER_nondet_ulong(),
    };

    const uint32_t mask1 = __VERIFIER_nondet_uint();
    const uint64_t badge1 = __VERIFIER_nondet_ulong();
    const uint32_t mask2 = __VERIFIER_nondet_uint();
    const uint64_t badge2 = __VERIFIER_nondet_ulong();

    const victorios::ipc::Capability derived1 = input.mint(mask1, badge1);

    if (!input.isValid()) {
        VICTORIOS_VERIFY_ASSERT(!derived1.isValid());
        VICTORIOS_VERIFY_ASSERT(derived1.kind == victorios::ipc::CapabilityKind::Null);
        VICTORIOS_VERIFY_ASSERT(derived1.rights.mask == victorios::ipc::kRightNone);
        VICTORIOS_VERIFY_ASSERT(derived1.objectId == 0ULL);
        VICTORIOS_VERIFY_ASSERT(derived1.badge == 0ULL);
        return;
    }

    VICTORIOS_VERIFY_ASSERT(derived1.isValid());
    VICTORIOS_VERIFY_ASSERT(derived1.kind == input.kind);
    VICTORIOS_VERIFY_ASSERT(derived1.objectId == input.objectId);
    VICTORIOS_VERIFY_ASSERT((derived1.rights.mask & ~input.rights.mask) == 0U);
    VICTORIOS_VERIFY_ASSERT((derived1.rights.mask & ~victorios::ipc::kRightAll) == 0U);

    const victorios::ipc::Capability derived2 = derived1.mint(mask2, badge2);
    VICTORIOS_VERIFY_ASSERT(derived2.isValid());
    VICTORIOS_VERIFY_ASSERT((derived2.rights.mask & ~input.rights.mask) == 0U);
    VICTORIOS_VERIFY_ASSERT((derived2.rights.mask & ~derived1.rights.mask) == 0U);

    if (input.badge != 0ULL) {
        VICTORIOS_VERIFY_ASSERT(derived1.badge == input.badge);
        VICTORIOS_VERIFY_ASSERT(derived2.badge == input.badge);
    } else {
        VICTORIOS_VERIFY_ASSERT(derived1.badge == badge1);
        if (badge1 != 0ULL)
            VICTORIOS_VERIFY_ASSERT(derived2.badge == badge1);
    }
}

/// @brief Verify IO port range packing and boundary checks without 16-bit overflow.
static void verifyIoPortEncoding()
{
    const uint16_t basePort = __VERIFIER_nondet_ushort();
    const uint16_t count = __VERIFIER_nondet_ushort();
    const uint16_t port = __VERIFIER_nondet_ushort();

    const uint64_t encoded = victorios::ipc::encodeIoPortRange(basePort, count);
    const bool contains = victorios::ipc::ioPortRangeContains(encoded, port);

    if (count == 0U) {
        VICTORIOS_VERIFY_ASSERT(!contains);
    } else {
        const uint32_t base32 = static_cast<uint32_t>(basePort);
        const uint32_t count32 = static_cast<uint32_t>(count);
        const uint32_t port32 = static_cast<uint32_t>(port);
        const bool expected = port32 >= base32 && port32 < (base32 + count32);
        VICTORIOS_VERIFY_ASSERT(contains == expected);
    }
}

/// @brief Verify lossless IRQ GSI round-trip encoding and zero sentinel handling.
static void verifyIrqGsiEncoding()
{
    const uint32_t gsi = __VERIFIER_nondet_uint();
    VICTORIOS_VERIFY_ASSERT(victorios::ipc::decodeIrqGsi(0ULL) == 0xFFFFFFFFU);

    if (gsi < 0xFFFFFFFFU) {
        const uint64_t encoded = victorios::ipc::encodeIrqGsi(gsi);
        VICTORIOS_VERIFY_ASSERT(encoded != 0ULL);
        VICTORIOS_VERIFY_ASSERT(victorios::ipc::decodeIrqGsi(encoded) == gsi);
    }
}

/// @brief Bounded model checking entry point for Capability.hpp.
/// @return Zero when every assertion holds.
int main()
{
    verifyCapabilityRights();
    verifyCapabilityMint();
    verifyIoPortEncoding();
    verifyIrqGsiEncoding();

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
