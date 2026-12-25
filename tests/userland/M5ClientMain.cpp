#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/sys/ProcessTable.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Dedicated 4 KiB Ring-3 stack for the spawned child thread in m5client.elf.
alignas(16) static uint8_t g_childStack[4096] { };

/// @brief Child Process Identifier (PID) reported to the spawned worker thread.
static volatile int32_t g_spawnedChildPid = 0;

/// @brief Completion flag set by the child thread before exiting via sysExit.
static volatile int32_t g_childCompleted = 0;

/// @brief Compare a byte array against an exact ASCII string slice.
/// @param bytes Source byte buffer to inspect.
/// @param actualLen Valid byte count in bytes.
/// @param expected Null-terminated literal to match.
/// @return True when length and characters match identically.
static bool equalsLiteral(const uint8_t* bytes, size_t actualLen, const char* expected) noexcept
{
    size_t expectedLen = 0U;
    while (expected[expectedLen] != '\0')
        ++expectedLen;
    if (actualLen != expectedLen)
        return false;
    for (size_t i = 0U; i < actualLen; ++i) {
        if (bytes[i] != static_cast<uint8_t>(expected[i]))
            return false;
    }
    return true;
}

/// @brief Ring-3 entry point for the spawned child thread reporting exit status 7 to posix.elf.
static void spawnedChildEntry()
{
    using namespace victorios::ipc;
    using namespace victorios::user;

    IpcMessage req { };
    IpcMessage rep { };
    req.label   = static_cast<uint64_t>(PosixOp::ExitProc);
    req.regs[0] = static_cast<uint64_t>(g_spawnedChildPid);
    req.regs[1] = 7ULL;
    (void)sysIpcCall(1U, &req, &rep);
    g_childCompleted = 1;
    sysThreadExit(0LL);
}

/// @brief Ring-3 verification client exercising posix.elf, vfs.elf, drv.elf, pipes, and signals.
extern "C" [[noreturn]] void m5ClientEntry()
{
    using namespace victorios::ipc;
    using namespace victorios::sys;
    using namespace victorios::user;

    if (sysMapFrame(2U, kClientPosixBufAddr, true) != 0LL)
        sysExit(1LL);

    auto* buf = reinterpret_cast<SharedIpcBuffer*>(static_cast<uintptr_t>(kClientPosixBufAddr));

    // 1. Open and read /etc/motd from the TAR ramdisk mounted by vfs.elf via drv.elf.
    const size_t pathLen = copyPathToBuffer(*buf, "/etc/motd");
    IpcMessage req { };
    IpcMessage rep { };
    req.label   = static_cast<uint64_t>(PosixOp::Open);
    req.regs[0] = 1ULL;
    req.regs[1] = static_cast<uint64_t>(pathLen);
    req.regs[2] = 0ULL;
    if (sysIpcCall(1U, &req, &rep) != 0LL || static_cast<int64_t>(rep.regs[0]) < 3LL)
        sysExit(2LL);
    const uint64_t motdFd = rep.regs[0];

    req         = IpcMessage { };
    rep         = IpcMessage { };
    req.label   = static_cast<uint64_t>(PosixOp::Read);
    req.regs[0] = 1ULL;
    req.regs[1] = motdFd;
    req.regs[2] = 64ULL;
    if (sysIpcCall(1U, &req, &rep) != 0LL)
        sysExit(3LL);
    if (!equalsLiteral(buf->data, static_cast<size_t>(rep.regs[0]), "Welcome to victorios M5\n"))
        sysExit(4LL);

    req         = IpcMessage { };
    req.label   = static_cast<uint64_t>(PosixOp::Close);
    req.regs[0] = 1ULL;
    req.regs[1] = motdFd;
    if (sysIpcCall(1U, &req, &rep) != 0LL)
        sysExit(5LL);

    // 2. Write standard output through posix.elf -> vfs.elf -> drv.elf -> serial COM1.
    static const char kBanner[] = "[VICTORIOS] Ring-3 VFS+POSIX: OK\n";
    const size_t bannerLen      = sizeof(kBanner) - 1U;
    for (size_t i = 0U; i < bannerLen; ++i)
        buf->data[i] = static_cast<uint8_t>(kBanner[i]);
    req         = IpcMessage { };
    req.label   = static_cast<uint64_t>(PosixOp::Write);
    req.regs[0] = 1ULL;
    req.regs[1] = 1ULL;
    req.regs[2] = static_cast<uint64_t>(bannerLen);
    if (sysIpcCall(1U, &req, &rep) != 0LL || static_cast<size_t>(rep.regs[0]) != bannerLen)
        sysExit(6LL);

    // 3. Create a POSIX pipe, transfer bytes, verify contents, and close both descriptors.
    req         = IpcMessage { };
    req.label   = static_cast<uint64_t>(PosixOp::Pipe);
    req.regs[0] = 1ULL;
    if (sysIpcCall(1U, &req, &rep) != 0LL || static_cast<int64_t>(rep.regs[0]) != 0LL)
        sysExit(7LL);
    const uint64_t rfd = rep.regs[1];
    const uint64_t wfd = rep.regs[2];

    static const char kPipeText[] = "pipe-ok";
    const size_t pipeLen          = sizeof(kPipeText) - 1U;
    for (size_t i = 0U; i < pipeLen; ++i)
        buf->data[i] = static_cast<uint8_t>(kPipeText[i]);
    req         = IpcMessage { };
    req.label   = static_cast<uint64_t>(PosixOp::Write);
    req.regs[0] = 1ULL;
    req.regs[1] = wfd;
    req.regs[2] = static_cast<uint64_t>(pipeLen);
    if (sysIpcCall(1U, &req, &rep) != 0LL || static_cast<size_t>(rep.regs[0]) != pipeLen)
        sysExit(8LL);

    req         = IpcMessage { };
    req.label   = static_cast<uint64_t>(PosixOp::Read);
    req.regs[0] = 1ULL;
    req.regs[1] = rfd;
    req.regs[2] = 32ULL;
    if (sysIpcCall(1U, &req, &rep) != 0LL || !equalsLiteral(buf->data, static_cast<size_t>(rep.regs[0]), "pipe-ok"))
        sysExit(9LL);

    req         = IpcMessage { };
    req.label   = static_cast<uint64_t>(PosixOp::Close);
    req.regs[0] = 1ULL;
    req.regs[1] = wfd;
    (void)sysIpcCall(1U, &req, &rep);
    req.regs[1] = rfd;
    (void)sysIpcCall(1U, &req, &rep);

    // 4. Fork child record, spawn Ring-3 child thread, and waitpid for status 7.
    req         = IpcMessage { };
    req.label   = static_cast<uint64_t>(PosixOp::Fork);
    req.regs[0] = 1ULL;
    if (sysIpcCall(1U, &req, &rep) != 0LL || static_cast<int32_t>(rep.regs[0]) <= 1)
        sysExit(10LL);
    g_spawnedChildPid = static_cast<int32_t>(rep.regs[0]);

    const uint64_t childStackTop = reinterpret_cast<uint64_t>(g_childStack + sizeof(g_childStack)) - 8ULL;
    if (sysProcSpawn(reinterpret_cast<uint64_t>(&spawnedChildEntry), childStackTop) <= 0LL)
        sysExit(11LL);

    while (g_childCompleted == 0)
        (void)sysYield();

    int32_t waitPidRc = 0;
    for (;;) {
        req         = IpcMessage { };
        req.label   = static_cast<uint64_t>(PosixOp::WaitPid);
        req.regs[0] = 1ULL;
        req.regs[1] = static_cast<uint64_t>(g_spawnedChildPid);
        if (sysIpcCall(1U, &req, &rep) != 0LL)
            sysExit(12LL);
        waitPidRc = static_cast<int32_t>(rep.regs[0]);
        if (waitPidRc != 0)
            break;
        (void)sysYield();
    }
    if (waitPidRc != g_spawnedChildPid || static_cast<int32_t>(rep.regs[1]) != 7)
        sysExit(13LL);

    // 5. Fork a second child, terminate via SIGKILL, and reap 128 + SIGKILL status.
    req         = IpcMessage { };
    req.label   = static_cast<uint64_t>(PosixOp::Fork);
    req.regs[0] = 1ULL;
    if (sysIpcCall(1U, &req, &rep) != 0LL || static_cast<int32_t>(rep.regs[0]) <= 1)
        sysExit(14LL);
    const int32_t child2Pid = static_cast<int32_t>(rep.regs[0]);

    req         = IpcMessage { };
    req.label   = static_cast<uint64_t>(PosixOp::Kill);
    req.regs[0] = static_cast<uint64_t>(child2Pid);
    req.regs[1] = static_cast<uint64_t>(kSigKill);
    if (sysIpcCall(1U, &req, &rep) != 0LL || static_cast<int64_t>(rep.regs[0]) != 0LL)
        sysExit(15LL);

    req         = IpcMessage { };
    req.label   = static_cast<uint64_t>(PosixOp::WaitPid);
    req.regs[0] = 1ULL;
    req.regs[1] = static_cast<uint64_t>(child2Pid);
    if (sysIpcCall(1U, &req, &rep) != 0LL || static_cast<int32_t>(rep.regs[0]) != child2Pid
        || static_cast<int32_t>(rep.regs[1]) != (128 + static_cast<int32_t>(kSigKill)))
        sysExit(16LL);

    // 6. Cleanly shut down posix.elf -> vfs.elf -> drv.elf and unmap shared frame.
    req         = IpcMessage { };
    req.label   = static_cast<uint64_t>(PosixOp::Shutdown);
    req.regs[0] = 1ULL;
    if (sysIpcCall(1U, &req, &rep) != 0LL)
        sysExit(17LL);

    if (sysUnmapFrame(kClientPosixBufAddr) != 0LL)
        sysExit(18LL);

    sysExit(0LL);
}
