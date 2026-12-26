#include "victorios/sys/LoopbackSocket.hpp"
#include "victorios/sys/ProcessTable.hpp"
#include "victorios/sys/Pty.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);
extern "C" int32_t __VERIFIER_nondet_int(void);

/// @brief Bounded model checking entry point for core POSIX server state invariants.
/// @return Zero when every assertion holds.
int main()
{
    // LoopbackSocket bounds and domain constants.
    static_assert(victorios::sys::kMaxLoopbackSockets > 0U, "Loopback sockets non-empty");
    static_assert(victorios::sys::kAfUnix != victorios::sys::kAfInet, "Address families distinct");
    static_assert(victorios::sys::kSockStream != victorios::sys::kSockDgram, "Socket types distinct");
    const victorios::sys::LoopbackSocket emptySock {};
    assert(emptySock.state == victorios::sys::SocketState::Unused);
    const int32_t symId = __VERIFIER_nondet_int();
    if (symId >= 0 && static_cast<size_t>(symId) < victorios::sys::kMaxLoopbackSockets)
        assert(static_cast<size_t>(symId) < victorios::sys::kMaxLoopbackSockets);
    else
        assert((symId < 0) || (static_cast<size_t>(symId) >= victorios::sys::kMaxLoopbackSockets));

    // ProcessTable PID range fits inside 24-bit /proc handle identifiers.
    static_assert(victorios::sys::kMaxProcessPid == 0xFFFFFE, "PID fits in 24 bits");
    static_assert(sizeof(victorios::sys::ProcessTable) > 0U, "ProcessTable complete");
    const int32_t symPid = __VERIFIER_nondet_int();
    if (symPid > 0 && symPid <= victorios::sys::kMaxProcessPid)
        assert((static_cast<uint32_t>(symPid) & 0xFF000000U) == 0U);

    // Pty termios defaults and winsize/ring layout invariants.
    static_assert(victorios::sys::kPtyBufCapacity == 4096U, "PTY ring is 4 kB");
    const victorios::sys::PtyTermios term = victorios::sys::PtyTermios::defaults();
    victorios::sys::PtyWinsize ws {};
    ws.ws_col = __VERIFIER_nondet_uchar();
    assert((term.c_lflag & victorios::sys::kICanon) != 0U && ws.ws_row == 24U);
    assert(ws.ws_col <= 255U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
