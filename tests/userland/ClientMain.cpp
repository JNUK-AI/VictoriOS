#include "SyscallStubs.hpp"

#include <stdint.h>

/// @brief Expected client request operation label sent over Endpoint slot 1.
inline constexpr uint64_t kClientRequestLabel = 0x1001ULL;

/// @brief Expected request payload register sent to init.elf.
inline constexpr uint64_t kClientRequestArg = 0x1234ULL;

/// @brief Expected reply operation label returned from init.elf.
inline constexpr uint64_t kExpectedReplyLabel = 0x2001ULL;

/// @brief Expected badge echoed in the reply payload from init.elf.
inline constexpr uint64_t kExpectedBadge = 0x10ULL;

/// @brief Ring-3 entry point verifying capability enforcement and Inter-Process Communication (IPC) against init.elf.
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void ipcClientEntry()
{
    using namespace victorios::abi;
    using namespace victorios::ipc;
    using namespace victorios::user;

    initServerStackGuard();

    static const char kOkMsg[]   = "[VICTORIOS] Ring-3 IPC: OK\n";
    static const char kFailMsg[] = "[VICTORIOS] Ring-3 IPC: FAIL\n";

    IpcMessage req { };
    req.label   = kClientRequestLabel;
    req.regs[0] = kClientRequestArg;

    // Slot 2 holds only kRightRead; sending must fail with -EACCES.
    if (sysIpcSend(2U, &req) != kErrPermission) {
        (void)sysWriteDebug(kFailMsg, sizeof(kFailMsg) - 1U);
        sysExit(1LL);
    }

    // Minting from read-only slot 2 into slot 3 must not escalate rights.
    if (sysCapMint(2U, 3U, kRightAll, 0x99ULL) != 0LL) {
        (void)sysWriteDebug(kFailMsg, sizeof(kFailMsg) - 1U);
        sysExit(2LL);
    }
    if (sysIpcSend(3U, &req) != kErrPermission) {
        (void)sysWriteDebug(kFailMsg, sizeof(kFailMsg) - 1U);
        sysExit(3LL);
    }

    // Slot 1 holds write right with badge 0x10; synchronous RPC must succeed.
    IpcMessage rep { };
    if (sysIpcCall(1U, &req, &rep) != 0LL) {
        (void)sysWriteDebug(kFailMsg, sizeof(kFailMsg) - 1U);
        sysExit(4LL);
    }

    if (rep.label != kExpectedReplyLabel || rep.regs[0] != (kClientRequestArg + 1ULL)
        || rep.regs[1] != kExpectedBadge) {
        (void)sysWriteDebug(kFailMsg, sizeof(kFailMsg) - 1U);
        sysExit(5LL);
    }

    (void)sysWriteDebug(kOkMsg, sizeof(kOkMsg) - 1U);
    sysExit(0LL);
}
