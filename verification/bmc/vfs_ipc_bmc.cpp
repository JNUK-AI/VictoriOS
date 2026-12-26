#include "victorios/fs/Pipe.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/sys/Credentials.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);
extern "C" uint32_t __VERIFIER_nondet_uint(void);

using victorios::abi::kErrBadCap;
using victorios::abi::kErrPipe;
using victorios::fs::PipeBuffer;
using victorios::sys::checkFileAccess;
using victorios::sys::kAccessExec;
using victorios::sys::kAccessRead;
using victorios::sys::kAccessWrite;
using victorios::sys::kRootCreds;
using victorios::sys::ProcessCredentials;
using victorios::types::Span;

int main()
{
    // 1. IPC shared buffer covers payload and DAC checks across root, owner, and other callers.
    static_assert(sizeof(victorios::ipc::SharedIpcBuffer) >= victorios::ipc::kIpcDataMax,
        "IPC buffer covers payload");
    const uint32_t mode = __VERIFIER_nondet_uint() & 07777U;
    const uint32_t mask = __VERIFIER_nondet_uint() & 7U;
    assert(checkFileAccess(kRootCreds, mode, 1000U, 1000U, 0U));
    if (mask == (kAccessRead | kAccessWrite))
        assert(checkFileAccess(kRootCreds, mode, 1000U, 1000U, mask));
    assert(checkFileAccess(kRootCreds, mode, 1000U, 1000U, kAccessExec) == ((mode & 0111U) != 0U));

    ProcessCredentials user { };
    user.uid = 1000U;
    user.euid = 1000U;
    user.suid = 1000U;
    user.gid = 1000U;
    user.egid = 1000U;
    user.sgid = 1000U;
    const uint32_t ownerBits = (mode >> 6U) & 7U;
    assert(checkFileAccess(user, mode, 1000U, 2000U, mask) == ((mask & ~ownerBits) == 0U));

    const uint32_t otherBits = mode & 7U;
    assert(checkFileAccess(user, mode, 2000U, 2000U, mask) == ((mask & ~otherBits) == 0U));

    // 2. PipeBuffer lifecycle and FIFO byte ordering.
    PipeBuffer pipe;
    uint8_t inData[4] {
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
    };
    uint8_t outData[4] { };
    assert(!pipe.isActive());
    assert(pipe.write(Span<const uint8_t>(inData, 4U)) == kErrBadCap);
    assert(pipe.read(Span<uint8_t>(outData, 4U)) == kErrBadCap);

    pipe.openPair();
    assert(pipe.isActive());
    assert(pipe.write(Span<const uint8_t>(inData, 4U)) == 4LL);
    assert(pipe.available() == 4U);
    assert(pipe.read(Span<uint8_t>(outData, 4U)) == 4LL);
    assert(pipe.available() == 0U);
    for (size_t i = 0U; i < 4U; ++i)
        assert(outData[i] == inData[i]);

    pipe.closeReader();
    assert(pipe.write(Span<const uint8_t>(inData, 4U)) == kErrPipe);
    pipe.closeWriter();
    assert(!pipe.isActive());

    // 3. Sha256Digest constant-time equality over symbolic bytes.
    victorios::sys::Sha256Digest d1 { };
    victorios::sys::Sha256Digest d2 { };
    d1.bytes[0] = __VERIFIER_nondet_uchar();
    d2.bytes[0] = d1.bytes[0];
    assert(d1.equals(d2));
    d2.bytes[0] = static_cast<uint8_t>(d1.bytes[0] ^ 1U);
    assert(!d1.equals(d2));

    // 4. Symbolic credential-drop invariants for setreuid and non-root egid == 0.
    const uint32_t dropUid = __VERIFIER_nondet_uint();
    if (dropUid != 0U && dropUid != victorios::sys::kNoId) {
        ProcessCredentials dropped = kRootCreds;
        assert(victorios::sys::applyCredChange(
                   dropped, victorios::sys::CredChange::SetReuid, dropUid, dropUid)
            == 0LL);
        assert(dropped.uid == dropUid && dropped.euid == dropUid && dropped.suid == dropUid);
        assert(victorios::sys::applyCredChange(
                   dropped, victorios::sys::CredChange::SetEuid, 0U, 0U)
            == victorios::abi::kErrPerm);
    }

    const uint32_t nonRootUid = __VERIFIER_nondet_uint();
    const uint32_t targetGid = __VERIFIER_nondet_uint();
    if (nonRootUid != 0U && targetGid != 0U) {
        ProcessCredentials egidZero { };
        egidZero.uid = nonRootUid;
        egidZero.euid = nonRootUid;
        egidZero.suid = nonRootUid;
        egidZero.gid = 0U;
        egidZero.egid = 0U;
        egidZero.sgid = 0U;
        assert(victorios::sys::applyCredChange(
                   egidZero, victorios::sys::CredChange::SetGid, targetGid, 0U)
            == victorios::abi::kErrPerm);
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
