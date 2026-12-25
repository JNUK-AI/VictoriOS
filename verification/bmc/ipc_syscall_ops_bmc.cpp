#include "victorios/ipc/SyscallOps.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic 64-bit unsigned integer supplied by the model checker.
/// @return Nondeterministic 64-bit value.
uint64_t __VERIFIER_nondet_ulong(void);
/// @brief Symbolic 32-bit unsigned integer supplied by the model checker.
/// @return Nondeterministic 32-bit value.
uint32_t __VERIFIER_nondet_uint(void);
/// @brief Symbolic 32-bit signed integer supplied by the model checker.
/// @return Nondeterministic 32-bit signed value.
int32_t __VERIFIER_nondet_int(void);
/// @brief Symbolic boolean supplied by the model checker.
/// @return Nondeterministic boolean value.
bool __VERIFIER_nondet_bool(void);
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

using namespace victorios::ipc;

/// @brief Verify capability slot bounds, mint attenuation, revoke cleanup, and port/IRQ checks.
static void verifyCapabilitiesAndResources()
{
    CNode cnode;
    const Capability epCap { CapabilityKind::Endpoint, CapabilityRights { kRightRead | kRightWrite }, 42ULL, 7ULL };
    const Capability memOwner { CapabilityKind::MemoryFrame, CapabilityRights { kRightRead | kRightGrant }, 99ULL,
        0ULL };
    const Capability memDelegated { CapabilityKind::MemoryFrame, CapabilityRights { kRightRead | kRightGrant }, 100ULL,
        1ULL };
    const Capability ioCap { CapabilityKind::IoPort, CapabilityRights { kRightRead }, encodeIoPortRange(0x3F8U, 8U),
        0ULL };
    const Capability irqCap { CapabilityKind::Irq, CapabilityRights { kRightRead }, encodeIrqGsi(11U), 0ULL };

    VICTORIOS_VERIFY_ASSERT(cnode.insert(0U, epCap));
    VICTORIOS_VERIFY_ASSERT(cnode.insert(1U, memOwner));
    VICTORIOS_VERIFY_ASSERT(cnode.insert(2U, memDelegated));
    VICTORIOS_VERIFY_ASSERT(cnode.insert(3U, ioCap));
    VICTORIOS_VERIFY_ASSERT(cnode.insert(4U, irqCap));

    const uint64_t symSlot = __VERIFIER_nondet_ulong();
    int64_t err = 0LL;
    if (symSlot >= kCNodeSlots) {
        VICTORIOS_VERIFY_ASSERT(
            resolveCapability(&cnode, symSlot, CapabilityKind::Endpoint, kRightRead, err) == nullptr);
        VICTORIOS_VERIFY_ASSERT(err == victorios::abi::kErrBadCap);
    }
    VICTORIOS_VERIFY_ASSERT(resolveCapability(&cnode, 0ULL, CapabilityKind::Endpoint, kRightRead, err) != nullptr);
    VICTORIOS_VERIFY_ASSERT(err == 0LL);
    VICTORIOS_VERIFY_ASSERT(resolveCapability(&cnode, 0ULL, CapabilityKind::Endpoint, kRightGrant, err) == nullptr);
    VICTORIOS_VERIFY_ASSERT(err == victorios::abi::kErrPermission);
    VICTORIOS_VERIFY_ASSERT(resolveCapability(&cnode, 1ULL, CapabilityKind::Endpoint, kRightRead, err) == nullptr);
    VICTORIOS_VERIFY_ASSERT(err == victorios::abi::kErrBadCap);

    const Capability* aliased
        = resolveCapability(&cnode, (1ULL << 32U) | 0ULL, CapabilityKind::Endpoint, kRightRead, err);
    VICTORIOS_VERIFY_ASSERT(aliased == nullptr);
    VICTORIOS_VERIFY_ASSERT(err == victorios::abi::kErrBadCap);

    const uint64_t badDst = __VERIFIER_nondet_ulong();
    if (badDst >= kCNodeSlots) {
        VICTORIOS_VERIFY_ASSERT(
            mintCapabilitySlot(&cnode, 0ULL, badDst, kRightRead, 55ULL) == victorios::abi::kErrInvalidArg);
    }
    VICTORIOS_VERIFY_ASSERT(mintCapabilitySlot(&cnode, 0ULL, 5ULL, kRightRead, 55ULL) == 0LL);
    const Capability* minted = cnode.lookup(5U);
    VICTORIOS_VERIFY_ASSERT(minted != nullptr);
    VICTORIOS_VERIFY_ASSERT(minted->rights.mask == kRightRead);
    VICTORIOS_VERIFY_ASSERT(minted->badge == epCap.badge);

    const CapRevokeOutcome ownerRevoke = revokeCapabilitySlot(&cnode, 1ULL);
    VICTORIOS_VERIFY_ASSERT(ownerRevoke.status == 0LL);
    VICTORIOS_VERIFY_ASSERT(ownerRevoke.destroySharedRegion);
    VICTORIOS_VERIFY_ASSERT(ownerRevoke.sharedObjectId == 99ULL);
    VICTORIOS_VERIFY_ASSERT(cnode.lookup(1U) == nullptr);

    const CapRevokeOutcome delegRevoke = revokeCapabilitySlot(&cnode, 2ULL);
    VICTORIOS_VERIFY_ASSERT(delegRevoke.status == 0LL);
    VICTORIOS_VERIFY_ASSERT(!delegRevoke.destroySharedRegion);

    const uint64_t symPort = __VERIFIER_nondet_ulong();
    const uint64_t symWrite = __VERIFIER_nondet_ulong();
    uint16_t outPort = 0U;
    const int64_t portErr = validatePortIoCap(&cnode, 3ULL, symPort, symWrite, outPort);
    if (symPort > 0xFFFFULL || (symWrite != 0ULL && symWrite != 1ULL)) {
        VICTORIOS_VERIFY_ASSERT(portErr == victorios::abi::kErrInvalidArg);
    } else if (symWrite == 1ULL) {
        VICTORIOS_VERIFY_ASSERT(portErr == victorios::abi::kErrPermission);
    } else if (symPort >= 0x3F8ULL && symPort < 0x400ULL) {
        VICTORIOS_VERIFY_ASSERT(portErr == 0LL);
        VICTORIOS_VERIFY_ASSERT(outPort == static_cast<uint16_t>(symPort));
    } else {
        VICTORIOS_VERIFY_ASSERT(portErr == victorios::abi::kErrPermission);
    }

    uint32_t outGsi = 0U;
    VICTORIOS_VERIFY_ASSERT(validateIrqCapGsi(&cnode, 4ULL, kRightRead, 24U, outGsi) == 0LL);
    VICTORIOS_VERIFY_ASSERT(outGsi == 11U);
    VICTORIOS_VERIFY_ASSERT(
        validateIrqCapGsi(&cnode, 4ULL, kRightWrite, 24U, outGsi) == victorios::abi::kErrPermission);
    VICTORIOS_VERIFY_ASSERT(validateIrqCapGsi(&cnode, 4ULL, kRightRead, 8U, outGsi) == victorios::abi::kErrInvalidArg);
}

/// @brief Verify fast-path IPC packing, realtime timeout boundaries, and scheduling policy authorization.
static void verifyFastIpcTimeoutAndSched()
{
    victorios::abi::SyscallFrame frame {};
    frame.arg1 = __VERIFIER_nondet_ulong();
    frame.arg2 = __VERIFIER_nondet_ulong();
    frame.arg3 = __VERIFIER_nondet_ulong();
    frame.arg4 = __VERIFIER_nondet_ulong();
    frame.arg5 = __VERIFIER_nondet_ulong();
    const IpcMessage fastMsg = packFastIpcMessage(frame);
    VICTORIOS_VERIFY_ASSERT(fastMsg.transferCapSlot == kInvalidCapSlot);
    VICTORIOS_VERIFY_ASSERT(fastMsg.recvCapSlot == kInvalidCapSlot);
    VICTORIOS_VERIFY_ASSERT(fastMsg.label == frame.arg1);
    VICTORIOS_VERIFY_ASSERT(fastMsg.regs[0] == frame.arg2);
    VICTORIOS_VERIFY_ASSERT(fastMsg.regs[3] == frame.arg5);

    VICTORIOS_VERIFY_ASSERT(computeAbsRealRemainingTicks(0ULL, 10LL, 0LL) == 1ULL);
    VICTORIOS_VERIFY_ASSERT(computeAbsRealRemainingTicks(UINT64_MAX, INT64_MAX, 0LL) == 1ULL);
    VICTORIOS_VERIFY_ASSERT(computeAbsRealRemainingTicks(UINT64_MAX, 0LL, 0LL) >= 1ULL);
    VICTORIOS_VERIFY_ASSERT(computeAbsRealRemainingTicks(0ULL, -1LL, -1LL) == 1ULL);

    const int32_t symPolicy = __VERIFIER_nondet_int();
    const int32_t symPrio = __VERIFIER_nondet_int();
    const bool symPosix = __VERIFIER_nondet_bool();
    const int64_t schedErr = validateSchedSetPolicyArgs(symPolicy, symPrio, symPosix);
    if (symPrio < 0 || symPrio > victorios::sched::kSchedPriorityMax) {
        VICTORIOS_VERIFY_ASSERT(schedErr == victorios::abi::kErrInvalidArg);
    } else if (!symPosix && symPolicy != victorios::sched::kSchedOther) {
        VICTORIOS_VERIFY_ASSERT(schedErr == victorios::abi::kErrInvalidArg || schedErr == victorios::abi::kErrPerm);
    }
}

/// @brief Bounded model checking entry point for `include/victorios/ipc/SyscallOps.hpp`.
/// @return Zero when every symbolic syscall invariant holds.
int main()
{
    verifyCapabilitiesAndResources();
    verifyFastIpcTimeoutAndSched();
#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
