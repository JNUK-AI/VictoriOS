#include "SyscallStubs.hpp"

#include <stdint.h>

/// @brief Constant expected request label sent by client.elf during Milestone 4 (M4) self-test.
inline constexpr uint64_t kExpectedRequestLabel = 0x1001ULL;

/// @brief Constant expected request argument word sent by client.elf.
inline constexpr uint64_t kExpectedRequestArg = 0x1234ULL;

/// @brief Constant expected immutable client capability badge stamped by the kernel.
inline constexpr uint64_t kExpectedClientBadge = 0x10ULL;

/// @brief Reply operation label sent back to client.elf.
inline constexpr uint64_t kReplyLabel = 0x2001ULL;

/// @brief Ring-3 entry point for the initial bootstrap server (init.elf).
extern "C" [[noreturn]] void initServerEntry()
{
    using namespace victorios::ipc;
    using namespace victorios::user;

    static const char kOkMsg[] = "[VICTORIOS] Init server: OK\n";
    static const char kFailMsg[] = "[VICTORIOS] Init server: FAIL\n";

    IpcMessage req { };
    if (sysIpcReceive(1U, &req) != 0LL) {
        (void)sysWriteDebug(kFailMsg, sizeof(kFailMsg) - 1U);
        sysExit(1LL);
    }

    if (req.badge != kExpectedClientBadge || req.label != kExpectedRequestLabel
        || req.regs[0] != kExpectedRequestArg) {
        (void)sysWriteDebug(kFailMsg, sizeof(kFailMsg) - 1U);
        sysExit(2LL);
    }

    IpcMessage rep { };
    rep.label = kReplyLabel;
    rep.regs[0] = req.regs[0] + 1ULL;
    rep.regs[1] = req.badge;
    if (sysIpcReply(&rep) != 0LL) {
        (void)sysWriteDebug(kFailMsg, sizeof(kFailMsg) - 1U);
        sysExit(3LL);
    }

    (void)sysWriteDebug(kOkMsg, sizeof(kOkMsg) - 1U);
    sysExit(0LL);
}
