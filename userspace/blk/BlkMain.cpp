#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/hal/AhciBlock.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Global `AHCI` `SATA` block device driver owned by `blk.elf`.
static victorios::hal::AhciBlock<victorios::hal::VolatileMmio> g_ahci;

/// @brief Ring-3 entry point for the `AHCI` persistent block storage server (`blk.elf`).
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void blkServerEntry()
{
    using namespace victorios::abi;
    using namespace victorios::hal;
    using namespace victorios::ipc;
    using namespace victorios::user;

    initServerStackGuard();

    if (sysMapFrame(2U, kVfsBlkBufAddr, true) != 0LL)
        sysExit(1LL);

    auto* blkBuf = reinterpret_cast<SharedIpcBuffer*>(static_cast<uintptr_t>(kVfsBlkBufAddr));

    const int64_t dmaPhys = sysQueryFramePhys(4U);
    if (dmaPhys > 0LL && sysMapFrame(3U, kBlkMmioAddr, true) == 0LL
        && sysMapFrame(4U, kBlkDmaAddr, true) == 0LL) {
        if (g_ahci.initialize(static_cast<uintptr_t>(kBlkMmioAddr),
                reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(kBlkDmaAddr)),
                static_cast<uint64_t>(dmaPhys), 1U)) {
            static const char kBlkOk[] = "[VICTORIOS] Blk AHCI: OK\n";
            (void)sysWriteDebug(kBlkOk, sizeof(kBlkOk) - 1U);
        }
    }

    constexpr uint32_t kMaxIpcSectors = static_cast<uint32_t>(kIpcDataMax / kAhciSectorSize);

    bool hasPendingReply = false;
    IpcMessage pendingRep { };
    for (;;) {
        IpcMessage req { };
        if (hasPendingReply) {
            if (sysIpcReplyRecvFast(1U, &pendingRep, &req) != 0LL)
                sysExit(2LL);
        } else {
            if (sysIpcReceive(1U, &req) != 0LL)
                sysExit(2LL);
        }

        IpcMessage rep { };
        rep.label = req.label;

        switch (static_cast<BlkOp>(req.label)) {
        case BlkOp::Info: {
            rep.regs[0] = g_ahci.isInitialized() ? 0ULL : static_cast<uint64_t>(kErrNoDev);
            rep.regs[1] = g_ahci.sectorCount();
            rep.regs[2] = kAhciSectorSize;
            break;
        }
        case BlkOp::ReadSectors: {
            const uint64_t lba = req.regs[0];
            const uint32_t count = static_cast<uint32_t>(req.regs[1]);
            if (!g_ahci.isInitialized()) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoDev);
            } else if (count == 0U || count > kMaxIpcSectors) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
            } else {
                const size_t bytes = static_cast<size_t>(count) * kAhciSectorSize;
                const bool ok = g_ahci.readSectors(
                    lba, count, victorios::types::Span<uint8_t>(blkBuf->data, bytes));
                rep.regs[0] = ok ? static_cast<uint64_t>(count) : static_cast<uint64_t>(kErrIo);
            }
            break;
        }
        case BlkOp::WriteSectors: {
            const uint64_t lba = req.regs[0];
            const uint32_t count = static_cast<uint32_t>(req.regs[1]);
            if (!g_ahci.isInitialized()) {
                rep.regs[0] = static_cast<uint64_t>(kErrNoDev);
            } else if (count == 0U || count > kMaxIpcSectors) {
                rep.regs[0] = static_cast<uint64_t>(kErrInvalidArg);
            } else {
                const size_t bytes = static_cast<size_t>(count) * kAhciSectorSize;
                const bool ok = g_ahci.writeSectors(
                    lba, count, victorios::types::Span<const uint8_t>(blkBuf->data, bytes));
                rep.regs[0] = ok ? static_cast<uint64_t>(count) : static_cast<uint64_t>(kErrIo);
            }
            break;
        }
        case BlkOp::Flush: {
            if (!g_ahci.isInitialized())
                rep.regs[0] = static_cast<uint64_t>(kErrNoDev);
            else
                rep.regs[0] = g_ahci.flush() ? 0ULL : static_cast<uint64_t>(kErrIo);
            break;
        }
        case BlkOp::Shutdown: {
            if (g_ahci.isInitialized())
                (void)g_ahci.flush();
            rep.regs[0] = 0ULL;
            (void)sysIpcReply(&rep);
            sysExit(0LL);
        }
        default: {
            rep.regs[0] = static_cast<uint64_t>(kErrNoSys);
            break;
        }
        }

        pendingRep = rep;
        hasPendingReply = true;
    }
}
