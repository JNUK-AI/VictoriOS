#include "victorios/libc/SignalOps.hpp"

#include <assert.h>

using victorios::libc::kSig2StrMax;
using victorios::libc::sig2strCore;
using victorios::libc::str2sigCore;

int main()
{
    char name[kSig2StrMax] { };
    int sigNum = 0;

    // 1. Invalid inputs fail closed.
    assert(sig2strCore(2, nullptr, sizeof(name)) == -1);
    assert(sig2strCore(2, name, 2U) == -1);
    assert(sig2strCore(999, name, sizeof(name)) == -1);
    assert(str2sigCore(nullptr, sigNum) == -1);
    assert(str2sigCore("UNKNOWN", sigNum) == -1);

    // 2. Round-trip standard POSIX.1-2024 signals.
    assert(sig2strCore(2, name, sizeof(name)) == 0 && str2sigCore(name, sigNum) == 0 && sigNum == 2);
    assert(sig2strCore(9, name, sizeof(name)) == 0 && str2sigCore(name, sigNum) == 0 && sigNum == 9);
    assert(sig2strCore(11, name, sizeof(name)) == 0 && str2sigCore(name, sigNum) == 0 && sigNum == 11);
    assert(sig2strCore(15, name, sizeof(name)) == 0 && str2sigCore(name, sigNum) == 0 && sigNum == 15);
    assert(sig2strCore(17, name, sizeof(name)) == 0 && str2sigCore(name, sigNum) == 0 && sigNum == 17);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
    assert(false);
#endif
    return 0;
}
