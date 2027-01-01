#include "SyscallStubs.hpp"
#include "victorios/hal/E1000Nic.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/net/NicShmRing.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Minimal parser-free `e1000` `MMIO` and `VT-d` `DMA` ring driver server (`nicdrv.elf`).
namespace victorios::nicdrv {

/// @brief Initialise the core `e1000` hardware rings inside `nicdrv.elf` without protocol parsers.
/// @param nic Target core `E1000Nic` instance.
/// @param mmioBase Mapped `MMIO` register aperture base.
/// @param dmaVirt Virtual base of contiguous `DMA` packet buffers.
/// @param dmaPhys Physical base of contiguous `DMA` packet buffers.
/// @return True when hardware initialisation succeeded.
/// @satisfies VICTORIOS-FW-001-02
bool initE1000VtdRing(victorios::hal::E1000Nic<victorios::hal::VolatileMmio>& nic, uintptr_t mmioBase, uint8_t* dmaVirt,
    uint64_t dmaPhys) noexcept
{
    if ((mmioBase == 0U) || (dmaVirt == nullptr) || (dmaPhys == 0ULL)) {
        return false;
    }
    return nic.initialize(mmioBase, dmaVirt, dmaPhys);
}

/// @brief Drain up to `budget` raw Ethernet frames from `e1000` `RX` into `rxRing`.
/// @param nic Initialised core `E1000Nic` driver.
/// @param rxRing Bounded shared-memory receive ring feeding `net.elf`.
/// @param budget Static maximum frames pumped per poll cycle.
/// @return Count of frames pushed into `rxRing`.
/// @satisfies VICTORIOS-FW-001-02
uint32_t pumpRxToShm(victorios::hal::E1000Nic<victorios::hal::VolatileMmio>& nic,
    victorios::net::NicShmRingHeader& rxRing, uint32_t budget) noexcept
{
    uint32_t pumped = 0U;
    uint8_t frame[victorios::net::kNicShmMaxFrameBytes] {};
    for (uint32_t i = 0U; i < budget; ++i) {
        size_t rxLen = 0U;
        if (!nic.receiveFrame(victorios::types::Span<uint8_t>(frame, sizeof(frame)), rxLen)) {
            break;
        }
        if (victorios::net::ringPushFrame(rxRing, frame, static_cast<uint32_t>(rxLen))) {
            ++pumped;
        }
    }
    return pumped;
}

/// @brief Drain up to `budget` raw Ethernet frames from `txRing` into `e1000` `TX`.
/// @param nic Initialised core `E1000Nic` driver.
/// @param txRing Bounded shared-memory transmit ring from `net.elf`.
/// @param budget Static maximum frames pumped per poll cycle.
/// @return Count of frames transmitted through hardware.
/// @satisfies VICTORIOS-FW-001-02
uint32_t pumpTxFromShm(victorios::hal::E1000Nic<victorios::hal::VolatileMmio>& nic,
    victorios::net::NicShmRingHeader& txRing, uint32_t budget) noexcept
{
    uint32_t pumped = 0U;
    uint8_t frame[victorios::net::kNicShmMaxFrameBytes] {};
    for (uint32_t i = 0U; i < budget; ++i) {
        uint32_t txLen = 0U;
        if (!victorios::net::ringPopFrame(txRing, frame, sizeof(frame), txLen)) {
            break;
        }
        if (nic.transmitFrame(victorios::types::Span<const uint8_t>(frame, txLen))) {
            ++pumped;
        }
    }
    return pumped;
}

} // namespace victorios::nicdrv

/// @brief Ring-3 entry point for the isolated `e1000` hardware driver server (`nicdrv.elf`).
/// @satisfies VICTORIOS-FW-001-02
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void nicDrvServerEntry()
{
    victorios::user::initServerStackGuard();
    static victorios::hal::E1000Nic<victorios::hal::VolatileMmio> nic;
    victorios::net::NicShmRingHeader* rings = nullptr;
    const int64_t dmaPhys                   = victorios::user::sysQueryFramePhys(4U);
    const int64_t ringBytes                 = victorios::user::sysQueryFrameSize(5U);
    if ((dmaPhys > 0LL) && (ringBytes >= static_cast<int64_t>(2U * sizeof(victorios::net::NicShmRingHeader)))
        && (victorios::user::sysMapFrame(3U, victorios::ipc::kNetMmioAddr, true) == 0LL)
        && (victorios::user::sysMapFrame(4U, victorios::ipc::kNetDmaAddr, true) == 0LL)
        && (victorios::user::sysMapFrame(5U, victorios::ipc::kNetDmaAddr + 0x200000ULL, true) == 0LL)) {
        uint8_t* dmaVirt = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(victorios::ipc::kNetDmaAddr));
        if (victorios::nicdrv::initE1000VtdRing(
                nic, static_cast<uintptr_t>(victorios::ipc::kNetMmioAddr), dmaVirt, static_cast<uint64_t>(dmaPhys))) {
            rings = __builtin_bit_cast(
                victorios::net::NicShmRingHeader*, static_cast<uintptr_t>(victorios::ipc::kNetDmaAddr + 0x200000ULL));
        }
    }
    static const char kNicReady[] = "[VICTORIOS] NicDrv e1000 ring ready: OK\n";
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort boot status banner
    (void)victorios::user::sysWriteDebug(kNicReady, sizeof(kNicReady) - 1U);
    for (;;) {
        if ((rings != nullptr) && nic.isInitialized()) {
            const uint32_t tx = victorios::nicdrv::pumpTxFromShm(nic, rings[0], 32U);
            const uint32_t rx = victorios::nicdrv::pumpRxToShm(nic, rings[1], 32U);
            if ((tx == 0U) && (rx == 0U)) {
                victorios::user::sysYield();
            }
        } else {
            victorios::user::sysYield();
        }
    }
}
