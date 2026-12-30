#include "SyscallStubs.hpp"
#include "storage/intel/c610_ahci/C610AhciDriver.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Alias for the `C610` `AHCI` `SATA` block controller driver type.
using AhciController = storage::intel::c610_ahci::C610AhciDriver<victorios::hal::VolatileMmio>;

/// @brief Return the singleton `AHCI` block device driver owned by `blk.elf`.
/// @return Mutable reference to the block driver instance.
/// @satisfies VICTORIOS-SRV-BLK-001-01
static AhciController& ahciDriver() noexcept
{
    static AhciController driver;
    return driver;
}

/// @brief Map `AHCI` `MMIO` and `DMA` regions and initialise the block controller.
/// @satisfies VICTORIOS-SRV-BLK-001-01
static void initializeAhciController() noexcept
{
    const int64_t dmaPhys = victorios::user::sysQueryFramePhys(4U);
    if (dmaPhys <= 0LL)
        return;
    if ((victorios::user::sysMapFrame(3U, victorios::ipc::kBlkMmioAddr, true) != 0LL)
        || (victorios::user::sysMapFrame(4U, victorios::ipc::kBlkDmaAddr, true) != 0LL)) {
        return;
    }
    uint8_t* dmaVirt       = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(victorios::ipc::kBlkDmaAddr));
    const int64_t mmioSize = victorios::user::sysQueryFrameSize(3U);
    const uint32_t apertureLen
        = (mmioSize > 0LL) ? static_cast<uint32_t>(mmioSize) : storage::intel::c610_ahci::kStdAbarBytes;
    if (ahciDriver().initializeFirstAvailable(static_cast<uintptr_t>(victorios::ipc::kBlkMmioAddr), apertureLen,
            dmaVirt, static_cast<uint64_t>(dmaPhys), 1U)
        == storage::intel::c610_ahci::AhciStatus::Ok) {
        static const char kBlkOk[] = "[VICTORIOS] Blk AHCI: OK\n";
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
        (void)victorios::user::sysWriteDebug(kBlkOk, sizeof(kBlkOk) - 1U);
        static const char kC610Ok[] = "[VICTORIOS] Blk c610_ahci: OK\n";
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort debug log notification
        (void)victorios::user::sysWriteDebug(kC610Ok, sizeof(kC610Ok) - 1U);
    }
}

/// @brief Execute a bounded sector read or write transfer against the `AHCI` driver.
/// @param blkBuf Shared `IPC` page holding transfer data.
/// @param lba Starting logical block address.
/// @param count Number of 512-byte sectors requested.
/// @param isWrite True for a sector write, or false for a sector read.
/// @return Transferred sector count on success, or a negative error code cast to `uint64_t`.
/// @satisfies VICTORIOS-SRV-BLK-001-01
static uint64_t handleSectorTransfer(
    victorios::ipc::SharedIpcBuffer& blkBuf, uint64_t lba, uint32_t count, bool isWrite) noexcept
{
    constexpr uint32_t kMaxIpcSectors
        = static_cast<uint32_t>(victorios::ipc::kIpcDataMax / victorios::hal::kAhciSectorSize);
    AhciController& ahci = ahciDriver();
    if (!ahci.isInitialized())
        return static_cast<uint64_t>(victorios::abi::kErrNoDev);
    if ((count == 0U) || (count > kMaxIpcSectors))
        return static_cast<uint64_t>(victorios::abi::kErrInvalidArg);

    const size_t bytes                             = static_cast<size_t>(count) * victorios::hal::kAhciSectorSize;
    const storage::intel::c610_ahci::AhciStatus st = isWrite
        ? ahci.writeSectors(lba, count, victorios::types::Span<const uint8_t>(blkBuf.data, bytes))
        : ahci.readSectors(lba, count, victorios::types::Span<uint8_t>(blkBuf.data, bytes));
    return (st == storage::intel::c610_ahci::AhciStatus::Ok) ? static_cast<uint64_t>(count)
                                                             : static_cast<uint64_t>(victorios::abi::kErrIo);
}

/// @brief Dispatch one block storage `IPC` request and construct its reply.
/// @param blkBuf Shared `IPC` page between `vfs.elf` and `blk.elf`.
/// @param req Incoming `IPC` request message.
/// @return Reply message to return to the caller.
/// @satisfies VICTORIOS-SRV-BLK-001-01
static victorios::ipc::IpcMessage dispatchBlkRequest(
    victorios::ipc::SharedIpcBuffer& blkBuf, const victorios::ipc::IpcMessage& req) noexcept
{
    using victorios::ipc::BlkOp;

    AhciController& ahci = ahciDriver();
    victorios::ipc::IpcMessage rep {};
    rep.label = req.label;

    switch (static_cast<BlkOp>(req.label)) {
    case BlkOp::Info:
        rep.regs[0] = ahci.isInitialized() ? 0ULL : static_cast<uint64_t>(victorios::abi::kErrNoDev);
        rep.regs[1] = ahci.sectorCount();
        rep.regs[2] = victorios::hal::kAhciSectorSize;
        break;
    case BlkOp::ReadSectors:
        rep.regs[0] = handleSectorTransfer(blkBuf, req.regs[0], static_cast<uint32_t>(req.regs[1]), false);
        break;
    case BlkOp::WriteSectors:
        rep.regs[0] = handleSectorTransfer(blkBuf, req.regs[0], static_cast<uint32_t>(req.regs[1]), true);
        break;
    case BlkOp::Flush:
        if (!ahci.isInitialized())
            rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoDev);
        else
            rep.regs[0] = (ahci.flush() == storage::intel::c610_ahci::AhciStatus::Ok)
                ? 0ULL
                : static_cast<uint64_t>(victorios::abi::kErrIo);
        break;
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case BlkOp::Shutdown:
        if (ahci.isInitialized())
            (void)ahci.flush();
        rep.regs[0] = 0ULL;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
        (void)victorios::user::sysIpcReply(&rep);
        victorios::user::sysExit(0LL);
    default:
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoSys);
        break;
    }
    return rep;
}

/// @brief Ring-3 entry point for the `AHCI` persistent block storage server (`blk.elf`).
/// @satisfies VICTORIOS-SRV-BLK-001-01
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void blkServerEntry()
{
    victorios::user::initServerStackGuard();

    if (victorios::user::sysMapFrame(2U, victorios::ipc::kVfsBlkBufAddr, true) != 0LL)
        victorios::user::sysExit(1LL);

    victorios::ipc::SharedIpcBuffer* blkBuf
        = __builtin_bit_cast(victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kVfsBlkBufAddr));
    initializeAhciController();

    bool hasPendingReply = false;
    victorios::ipc::IpcMessage pendingRep {};
    for (;;) {
        victorios::ipc::IpcMessage req {};
        const int64_t rc = hasPendingReply ? victorios::user::sysIpcReplyRecvFast(1U, &pendingRep, &req)
                                           : victorios::user::sysIpcReceive(1U, &req);
        if (rc != 0LL)
            victorios::user::sysExit(2LL);

        pendingRep      = dispatchBlkRequest(*blkBuf, req);
        hasPendingReply = true;
    }
}
