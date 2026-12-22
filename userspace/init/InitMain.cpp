#include "SyscallStubs.hpp"
#include "victorios/sys/InitSupervision.hpp"

#include <stdint.h>

/// @brief Constant expected request label sent by client.elf during Milestone 4 (M4) self-test.
inline constexpr uint64_t kExpectedRequestLabel = 0x1001ULL;

/// @brief Constant expected request argument word sent by client.elf.
inline constexpr uint64_t kExpectedRequestArg = 0x1234ULL;

/// @brief Constant expected immutable client capability badge stamped by the kernel.
inline constexpr uint64_t kExpectedClientBadge = 0x10ULL;

/// @brief Reply operation label sent back to client.elf.
inline constexpr uint64_t kReplyLabel = 0x2001ULL;

/// @brief Supervision control opcode marking all core servers active (`Running`).
inline constexpr uint64_t kInitOpMarkStarted = 0x1100ULL;

/// @brief Supervision control opcode reporting a core server exit event.
inline constexpr uint64_t kInitOpReportExit = 0x1101ULL;

/// @brief Supervision control opcode querying a core server state.
inline constexpr uint64_t kInitOpQueryStatus = 0x1102ULL;

/// @brief Supervision control opcode requesting graceful supervisor exit.
inline constexpr uint64_t kInitOpShutdown = 0x1103ULL;

/// @brief Immutable badge authenticating privileged supervisor requests from `posix.elf`.
inline constexpr uint64_t kSupervisorCallerBadge = 0x7FULL;

/// @brief Maximum abnormal restarts permitted for each core Ring-3 server.
inline constexpr uint32_t kDefaultMaxRestarts = 3U;

/// @brief Ring-3 entry point for the initial bootstrap and supervision server (`init.elf`).
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void initServerEntry()
{
    using namespace victorios::ipc;
    using namespace victorios::sys;
    using namespace victorios::user;

    initServerStackGuard();

    static const char kOkMsg[] = "[VICTORIOS] Init server: OK\n";
    static const char kFailMsg[] = "[VICTORIOS] Init server: FAIL\n";

    InitSupervisor supervisor;
    const bool registered = supervisor.registerService(1U, 1U, kDefaultMaxRestarts)
        && supervisor.registerService(2U, 2U, kDefaultMaxRestarts)
        && supervisor.registerService(3U, 3U, kDefaultMaxRestarts)
        && supervisor.registerService(4U, 4U, kDefaultMaxRestarts)
        && supervisor.registerService(5U, 5U, kDefaultMaxRestarts);
    if (!registered) {
        (void)sysWriteDebug(kFailMsg, sizeof(kFailMsg) - 1U);
        sysExit(4LL);
    }

    for (;;) {
        IpcMessage req { };
        if (sysIpcReceive(1U, &req) != 0LL) {
            (void)sysWriteDebug(kFailMsg, sizeof(kFailMsg) - 1U);
            sysExit(1LL);
        }

        if (req.label == kExpectedRequestLabel) {
            if (req.badge != kExpectedClientBadge || req.regs[0] != kExpectedRequestArg) {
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

        IpcMessage rep { };
        rep.label = req.label;
        if (req.badge != kSupervisorCallerBadge) {
            rep.regs[0] = static_cast<uint64_t>(-1LL);
            (void)sysIpcReply(&rep);
            continue;
        }
        if (req.label == kInitOpMarkStarted) {
            bool ok = true;
            for (uint32_t id = 1U; id <= 5U; ++id)
                ok = ok && supervisor.markStarted(id, static_cast<uint64_t>(id));
            rep.regs[0] = ok ? 0ULL : static_cast<uint64_t>(-1LL);
        } else if (req.label == kInitOpReportExit) {
            bool shouldRestart = false;
            uint64_t nextTick = 0ULL;
            const bool ok = supervisor.recordExit(static_cast<uint32_t>(req.regs[0]),
                static_cast<int64_t>(req.regs[1]), req.regs[2], shouldRestart, nextTick);
            rep.regs[0] = ok ? (shouldRestart ? 1ULL : 0ULL) : static_cast<uint64_t>(-1LL);
            rep.regs[1] = nextTick;
        } else if (req.label == kInitOpQueryStatus) {
            const uint32_t serviceId = static_cast<uint32_t>(req.regs[0]);
            rep.regs[0] = static_cast<uint64_t>(supervisor.stateOf(serviceId));
            rep.regs[1] = static_cast<uint64_t>(supervisor.restartCountOf(serviceId));
        } else if (req.label == kInitOpShutdown) {
            rep.regs[0] = 0ULL;
            (void)sysIpcReply(&rep);
            sysExit(0LL);
        } else {
            rep.regs[0] = static_cast<uint64_t>(-1LL);
        }
        (void)sysIpcReply(&rep);
    }
}
