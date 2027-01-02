#include "victorios/fs/IronDukeBridgeOps.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint64_t __VERIFIER_nondet_ulong(void);
extern "C" uint32_t __VERIFIER_nondet_uint(void);

using victorios::abi::kErrBadCap;
using victorios::fs::IronDukeHandleTable;
using victorios::fs::IronDukeMountMode;
using victorios::fs::IronDukeOpenHandle;
using victorios::fs::isValidIronDukeCtlOp;
using victorios::fs::kIronDukeHandleBase;
using victorios::fs::kMaxIronDukeHandles;
using victorios::fs::matchIronDukeMount;
using victorios::fs::translateIronDukeDispatchError;
using victorios::types::StringView;

int main()
{
    IronDukeHandleTable table {};
    table.reset();

    // 1. Symbolic control opcode and payload bounds check.
    const uint64_t op      = __VERIFIER_nondet_ulong();
    const uint32_t payload = __VERIFIER_nondet_uint();
    if (isValidIronDukeCtlOp(op, payload)) {
        assert(op >= 0x701ULL && op <= 0x7FFULL);
        assert(payload <= 7848U);
    }

    // 2. Virtual mounts /dev and /proc are never captured by Iron Duke routing.
    StringView rel {};
    assert(!matchIronDukeMount("/dev/ironduke", IronDukeMountMode::Rootfs, rel));
    assert(!matchIronDukeMount("/proc/cpuinfo", IronDukeMountMode::Rootfs, rel));
    assert(!matchIronDukeMount("/dev/null", IronDukeMountMode::Secondary, rel));
    assert(matchIronDukeMount("/mnt/ironduke/file", IronDukeMountMode::Secondary, rel));

    // 3. Error translation never collapses a non-zero DispatchStatus byte into success.
    const uint8_t rawErr = static_cast<uint8_t>(__VERIFIER_nondet_uint() & 0xFFU);
    if (rawErr != 0U) {
        assert(translateIronDukeDispatchError(rawErr) < 0LL);
    } else {
        assert(translateIronDukeDispatchError(rawErr) == 0LL);
    }

    // 4. Handle table allocate, addRef, lookup, disconnect, and release bounds.
    const int32_t h0 = table.allocate(1ULL, 1U, false, "/mnt/ironduke/a");
    assert(h0 >= kIronDukeHandleBase && h0 < (kIronDukeHandleBase + static_cast<int32_t>(kMaxIronDukeHandles)));
    assert(table.addRef(h0) == 0LL);
    bool freed = false;
    assert(table.release(h0, freed) == 0LL);
    assert(!freed);
    table.markAllDisconnected();
    IronDukeOpenHandle* const entry = table.lookup(h0);
    assert(entry != nullptr && entry->disconnected);
    assert(table.release(h0, freed) == 0LL);
    assert(freed);
    assert(table.lookup(h0) == nullptr);
    assert(table.addRef(kIronDukeHandleBase - 1) == kErrBadCap);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
