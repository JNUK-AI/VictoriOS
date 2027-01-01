#pragma once

#include "victorios/hal/LocalApic.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::hal {

/// @brief Memory-mapped register aperture size required for the `AHCI` controller (`4 kB`).
inline constexpr uint64_t kAhciMmioSize = 0x1000ULL;

/// @brief Contiguous 4 kB page count required for `AHCI` structures and bounce transfers.
inline constexpr size_t kAhciDmaPages = 2U;

/// @brief Hardware sector size in bytes for `SATA` disks.
inline constexpr uint32_t kAhciSectorSize = 512U;

/// @brief Maximum sectors transferred in one single `AHCI` bounce command (`4 kB / 512`).
inline constexpr uint32_t kAhciMaxSectorsPerTransfer = 8U;

/// @brief `AHCI` port signature identifying a standard `SATA` disk drive.
inline constexpr uint32_t kAhciSigSata = 0x00000101U;

/// @brief Host Bus Adapter (`HBA`) register offset for Host Capabilities (`CAP`).
inline constexpr uint32_t kAhciRegCap = 0x00U;

/// @brief `HBA` register offset for Global Host Control (`GHC`).
inline constexpr uint32_t kAhciRegGhc = 0x04U;

/// @brief `HBA` register offset for Interrupt Status (`IS`).
inline constexpr uint32_t kAhciRegIs = 0x08U;

/// @brief `HBA` register offset for Ports Implemented bitmap (`PI`).
inline constexpr uint32_t kAhciRegPi = 0x0CU;

/// @brief `CAP` bit reporting 64-bit `DMA` addressing support (`S64A`, bit 31).
inline constexpr uint32_t kAhciCapS64a = 1U << 31U;

/// @brief `GHC` bit enabling controller interrupts (`IE`, bit 1).
inline constexpr uint32_t kAhciGhcIe = 1U << 1U;

/// @brief `GHC` bit enabling `AHCI` mode (`AE`, bit 31).
inline constexpr uint32_t kAhciGhcAe = 1U << 31U;

/// @brief Default `PxIE` interrupt enable mask covering completion and error status bits.
inline constexpr uint32_t kAhciPortIeDefaultMask = 0x7DC000FFU;

/// @brief Base `MMIO` offset of the `AHCI` per-port register bank.
inline constexpr uint32_t kAhciPortBase = 0x100U;

/// @brief Stride in bytes between consecutive `AHCI` port register banks.
inline constexpr uint32_t kAhciPortStride = 0x80U;

/// @brief Port register offset for Command List Base Address (`PxCLB`).
inline constexpr uint32_t kAhciPortClb = 0x00U;

/// @brief Port register offset for Command List Base Address Upper (`PxCLBU`).
inline constexpr uint32_t kAhciPortClbu = 0x04U;

/// @brief Port register offset for Received Frame Information Structure (`FIS`) Base (`PxFB`).
inline constexpr uint32_t kAhciPortFb = 0x08U;

/// @brief Port register offset for Received `FIS` Base Upper (`PxFBU`).
inline constexpr uint32_t kAhciPortFbu = 0x0CU;

/// @brief Port register offset for Port Interrupt Status (`PxIS`).
inline constexpr uint32_t kAhciPortIs = 0x10U;

/// @brief Port register offset for Port Interrupt Enable (`PxIE`).
inline constexpr uint32_t kAhciPortIe = 0x14U;

/// @brief Port register offset for Port Command and Status (`PxCMD`).
inline constexpr uint32_t kAhciPortCmd = 0x18U;

/// @brief Port register offset for Task File Data (`PxTFD`).
inline constexpr uint32_t kAhciPortTfd = 0x20U;

/// @brief Port register offset for Port Signature (`PxSIG`).
inline constexpr uint32_t kAhciPortSig = 0x24U;

/// @brief Port register offset for `SATA` Status (`PxSSTS`).
inline constexpr uint32_t kAhciPortSsts = 0x28U;

/// @brief Port register offset for `SATA` Control (`PxSCTL`).
inline constexpr uint32_t kAhciPortSctl = 0x2CU;

/// @brief Port register offset for `SATA` Error (`PxSERR`).
inline constexpr uint32_t kAhciPortSerr = 0x30U;

/// @brief Port register offset for Command Issue bitmask (`PxCI`).
inline constexpr uint32_t kAhciPortCi = 0x38U;

/// @brief `PxCMD` bit starting the command list engine (`ST`, bit 0).
inline constexpr uint32_t kAhciPortCmdSt = 1U << 0U;

/// @brief `PxCMD` bit enabling Received `FIS` writes (`FRE`, bit 4).
inline constexpr uint32_t kAhciPortCmdFre = 1U << 4U;

/// @brief `PxCMD` bit reporting active `FIS` receive engine (`FR`, bit 14).
inline constexpr uint32_t kAhciPortCmdFr = 1U << 14U;

/// @brief `PxCMD` bit reporting active command list engine (`CR`, bit 15).
inline constexpr uint32_t kAhciPortCmdCr = 1U << 15U;

/// @brief `PxTFD` status bit indicating device error (`ERR`, bit 0).
inline constexpr uint32_t kAhciTfdErr = 1U << 0U;

/// @brief `PxTFD` status bit indicating data request (`DRQ`, bit 3).
inline constexpr uint32_t kAhciTfdDrq = 1U << 3U;

/// @brief `PxTFD` status bit indicating controller busy (`BSY`, bit 7).
inline constexpr uint32_t kAhciTfdBsy = 1U << 7U;

/// @brief `PxIS` bit reporting Task File Error Status (`TFES`, bit 30).
inline constexpr uint32_t kAhciPortIsTfes = 1U << 30U;

/// @brief `FIS` type constant for Register Host-to-Device (`H2D`).
inline constexpr uint8_t kAhciFisTypeRegH2D = 0x27U;

/// @brief `ATA` command opcode reading sectors via 48-bit Logical Block Address (`LBA`).
inline constexpr uint8_t kAtaCmdReadDmaExt = 0x25U;

/// @brief `ATA` command opcode writing sectors via 48-bit `LBA`.
inline constexpr uint8_t kAtaCmdWriteDmaExt = 0x35U;

/// @brief `ATA` command opcode flushing volatile disk caches (`FLUSH CACHE EXT`).
inline constexpr uint8_t kAtaCmdFlushCacheExt = 0xEAU;

/// @brief `ATA` command opcode querying disk identity (`IDENTIFY DEVICE`).
inline constexpr uint8_t kAtaCmdIdentify = 0xECU;

/// @brief Byte offset within the 2-page `DMA` pool storing the Received `FIS` buffer.
inline constexpr size_t kAhciDmaFisOffset = 0x0400U;

/// @brief Byte offset within the 2-page `DMA` pool storing command table slot `0`.
inline constexpr size_t kAhciDmaCmdTableOffset = 0x0800U;

/// @brief Byte offset within the 2-page `DMA` pool storing the 4 kB bounce buffer.
inline constexpr size_t kAhciDmaDataOffset = 0x1000U;

/// @brief Hardware 32-byte `AHCI` command list header entry.
/// @satisfies VICTORIOS-SRV-BLK-001-02
struct AhciCmdHeader {
    /// @brief Control flags including `CFL` (bits `0..4`), `W` (bit `6`), and `C` (bit `10`).
    uint16_t flags { 0U };
    /// @brief Physical Region Descriptor Table (`PRDT`) entry count.
    uint16_t prdtl { 0U };
    /// @brief Physical region descriptor byte count transferred by hardware.
    uint32_t prdbc { 0U };
    /// @brief Lower 32 bits of the command table base physical address.
    uint32_t ctba { 0U };
    /// @brief Upper 32 bits of the command table base physical address.
    uint32_t ctbau { 0U };
    /// @brief Reserved hardware dwords.
    uint32_t reserved[4] {};
};

static_assert(sizeof(AhciCmdHeader) == 32U, "AhciCmdHeader must be 32 bytes");

/// @brief Hardware 16-byte `PRDT` scatter-gather entry inside an `AHCI` command table.
/// @satisfies VICTORIOS-SRV-BLK-001-02
struct AhciPrdtEntry {
    /// @brief Lower 32 bits of the data buffer physical address (2-byte aligned).
    uint32_t dba { 0U };
    /// @brief Upper 32 bits of the data buffer physical address.
    uint32_t dbau { 0U };
    /// @brief Reserved field zeroed before command issue.
    uint32_t reserved { 0U };
    /// @brief Transfer byte count minus one (`dbc = bytes - 1`, max `4 MB - 1`).
    uint32_t dbc { 0U };
};

static_assert(sizeof(AhciPrdtEntry) == 16U, "AhciPrdtEntry must be 16 bytes");

/// @brief Hardware 144-byte `AHCI` command table with `CFIS`, `ACMD`, and one `PRDT` slot.
/// @satisfies VICTORIOS-SRV-BLK-001-02
struct AhciCmdTable {
    /// @brief Command `FIS` payload bytes (`H2D` register `FIS` occupies first 20 bytes).
    uint8_t cfis[64] {};
    /// @brief Packet interface `ATAPI` command buffer.
    uint8_t acmd[16] {};
    /// @brief Reserved padding up to offset `0x80`.
    uint8_t reserved[48] {};
    /// @brief Single `PRDT` descriptor describing the contiguous bounce buffer.
    AhciPrdtEntry prdt[1] {};
};

static_assert(sizeof(AhciCmdTable) == 144U, "AhciCmdTable must be 144 bytes");

/// @brief Maximum `AHCI` port index addressable within the single mapped `4 kB` `BAR5` page (`0x100 + 30 * 0x80 =
/// 0x1000`).
inline constexpr uint8_t kAhciMaxMappedPorts = 30U;

/// @brief Concept-parameterized `AHCI` `SATA` block driver.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @satisfies VICTORIOS-SRV-BLK-001-02
template <MmioDevice Mmio> class AhciBlock {
public:
    /// @brief Construct an uninitialized `AhciBlock` driver instance.
    constexpr AhciBlock() noexcept = default;

    /// @brief Enable `AHCI` mode, configure port `DMA` rings, and run `IDENTIFY DEVICE`.
    /// @param mmioBase Virtual base address mapped to `AHCI` `BAR5`.
    /// @param dmaVirt Virtual base address of the contiguous `kAhciDmaPages` buffer.
    /// @param dmaPhys Physical base address of `dmaVirt`.
    /// @param portIndex Target `AHCI` port index (`0..29`, default `1`).
    /// @return True when an active `SATA` drive initialised cleanly.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores or mutates non-const dmaVirt handle
    bool initialize(uintptr_t mmioBase, uint8_t* dmaVirt, uint64_t dmaPhys, uint8_t portIndex = 1U) noexcept
    {
        if ((mmioBase == 0U) || (dmaVirt == nullptr) || (dmaPhys == 0ULL) || (portIndex >= kAhciMaxMappedPorts))
            return false;

        m_mmioBase    = mmioBase;
        m_dmaVirt     = dmaVirt;
        m_dmaPhys     = dmaPhys;
        m_portIndex   = portIndex;
        m_sectorCount = 0ULL;
        m_portFaulted = false;
        m_initialized = false;

        if (!dmaRangeAddressable(dmaPhys) || !isSataPortPresent(portIndex) || !stopPort())
            return false;

        configurePortRegisters(portIndex);
        if (!startPort()) {
            rollbackPort();
            return false;
        }

        if (!issueAtaCommand(kAtaCmdIdentify, 0ULL, 0U, false, kAhciSectorSize)) {
            rollbackPort();
            return false;
        }

        const uint64_t sectors = parseIdentifySectorCount(m_dmaVirt + kAhciDmaDataOffset);
        if (sectors == 0ULL) {
            rollbackPort();
            return false;
        }

        m_sectorCount = sectors;
        m_initialized = true;
        return true;
    }

    /// @brief Discover all implemented `SATA` ports hosting an active drive (`0..maxPorts-1`).
    /// @param mmioBase Virtual base address mapped to `AHCI` `BAR5`.
    /// @param maxPorts Upper port count bounded by the mapped `ABAR` aperture.
    /// @return Bitmask of active `SATA` ports in `[0..limit)`.
    static uint32_t discoverActivePorts(uintptr_t mmioBase, uint8_t maxPorts = kAhciMaxMappedPorts) noexcept
    {
        if (mmioBase == 0U)
            return 0U;
        const uint8_t limit = (maxPorts < kAhciMaxMappedPorts) ? maxPorts : kAhciMaxMappedPorts;
        const uint32_t ghc  = Mmio::read32(mmioBase, kAhciRegGhc);
        if ((ghc & kAhciGhcAe) == 0U)
            Mmio::write32(mmioBase, kAhciRegGhc, ghc | kAhciGhcAe);
        const uint32_t pi = Mmio::read32(mmioBase, kAhciRegPi);
        uint32_t active   = 0U;
        for (uint8_t port = 0U; port < limit; ++port) {
            const uint32_t bit = 1U << static_cast<unsigned int>(port);
            if ((pi & bit) == 0U)
                continue;
            const uint32_t base = kAhciPortBase + (static_cast<uint32_t>(port) * kAhciPortStride);
            const uint32_t ssts = Mmio::read32(mmioBase, base + kAhciPortSsts);
            const uint32_t sig  = Mmio::read32(mmioBase, base + kAhciPortSig);
            if (((ssts & 0x0FU) == 3U) && (((ssts >> 8U) & 0x0FU) == 1U) && (sig == kAhciSigSata))
                active |= bit;
        }
        return active;
    }

    /// @brief Initialise `preferredPort` when active, or fall back to the first active `SATA` port.
    /// @param mmioBase Virtual base address mapped to `AHCI` `BAR5`.
    /// @param dmaVirt Virtual base address of the contiguous `kAhciDmaPages` buffer.
    /// @param dmaPhys Physical base address of `dmaVirt`.
    /// @param preferredPort Preferred `AHCI` port index tried before scanning (`default 1`).
    /// @param maxPorts Upper port count bounded by the mapped `ABAR` aperture.
    /// @return True when an active `SATA` drive initialised cleanly.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - forwards non-const dmaVirt handle
    bool initializeFirstAvailable(uintptr_t mmioBase, uint8_t* dmaVirt, uint64_t dmaPhys, uint8_t preferredPort = 1U,
        uint8_t maxPorts = kAhciMaxMappedPorts) noexcept
    {
        const uint8_t limit = (maxPorts < kAhciMaxMappedPorts) ? maxPorts : kAhciMaxMappedPorts;
        if ((preferredPort < limit) && initialize(mmioBase, dmaVirt, dmaPhys, preferredPort))
            return true;
        const uint32_t active = discoverActivePorts(mmioBase, limit);
        for (uint8_t port = 0U; port < limit; ++port) {
            if ((port == preferredPort) || ((active & (1U << static_cast<unsigned int>(port))) == 0U))
                continue;
            if (initialize(mmioBase, dmaVirt, dmaPhys, port))
                return true;
        }
        return false;
    }

    /// @brief Enable or disable controller and per-port interrupt signalling.
    /// @param enabled True to enable interrupts, false to mask them.
    void setInterruptsEnabled(bool enabled) const noexcept
    {
        if (!m_initialized)
            return;
        writePort(kAhciPortIe, enabled ? kAhciPortIeDefaultMask : 0U);
        const uint32_t ghc = readHba(kAhciRegGhc);
        writeHba(kAhciRegGhc, enabled ? (ghc | kAhciGhcIe) : (ghc & ~kAhciGhcIe));
    }

    /// @brief Read and write-one-clear pending interrupt status bits for the active port.
    /// @return Captured `PxIS` bitmask before acknowledgement, or zero when uninitialised.
    uint32_t acknowledgeInterrupt() const noexcept
    {
        if (!m_initialized)
            return 0U;
        const uint32_t status = readPort(kAhciPortIs);
        if (status != 0U)
            writePort(kAhciPortIs, status);
        writeHba(kAhciRegIs, 1U << static_cast<unsigned int>(m_portIndex));
        return status;
    }

    /// @brief Read `count` 512-byte sectors starting at `lba` into `dst`.
    /// @param lba Zero-based starting logical sector index.
    /// @param count Number of 512-byte sectors to read.
    /// @param dst Destination span holding at least `count * 512` bytes.
    /// @return True when all sectors read without error.
    bool readSectors(uint64_t lba, uint32_t count, victorios::types::Span<uint8_t> dst) const noexcept
    {
        if (!m_initialized)
            return false;
        if (count == 0U)
            return true;
        if ((lba > m_sectorCount) || (static_cast<uint64_t>(count) > m_sectorCount - lba))
            return false;
        const size_t needBytes = static_cast<size_t>(count) * kAhciSectorSize;
        if ((dst.data() == nullptr) || (dst.size() < needBytes))
            return false;

        uint32_t done = 0U;
        while (done < count) {
            const uint32_t chunk
                = (count - done) < kAhciMaxSectorsPerTransfer ? (count - done) : kAhciMaxSectorsPerTransfer;
            const uint32_t bytes = chunk * kAhciSectorSize;
            if (!issueAtaCommand(kAtaCmdReadDmaExt, lba + done, chunk, false, bytes)) {
                if (!m_portFaulted)
                    zeroBounceBuffer();
                return false;
            }
            const uint8_t* dmaData = m_dmaVirt + kAhciDmaDataOffset;
            const size_t dstOff    = static_cast<size_t>(done) * kAhciSectorSize;
            for (size_t i = 0U; i < bytes; ++i)
                dst[dstOff + i] = dmaData[i];
            done += chunk;
        }
        return true;
    }

    /// @brief Write `count` 512-byte sectors from `src` starting at `lba`.
    /// @param lba Zero-based starting logical sector index.
    /// @param count Number of 512-byte sectors to write.
    /// @param src Source span providing at least `count * 512` bytes.
    /// @return True when all sectors wrote without error.
    bool writeSectors(uint64_t lba, uint32_t count, victorios::types::Span<const uint8_t> src) const noexcept
    {
        if (!m_initialized)
            return false;
        if (count == 0U)
            return true;
        if ((lba > m_sectorCount) || (static_cast<uint64_t>(count) > m_sectorCount - lba))
            return false;
        const size_t needBytes = static_cast<size_t>(count) * kAhciSectorSize;
        if ((src.data() == nullptr) || (src.size() < needBytes))
            return false;

        uint32_t done = 0U;
        while (done < count) {
            const uint32_t chunk
                = (count - done) < kAhciMaxSectorsPerTransfer ? (count - done) : kAhciMaxSectorsPerTransfer;
            const uint32_t bytes = chunk * kAhciSectorSize;
            uint8_t* dmaData     = m_dmaVirt + kAhciDmaDataOffset;
            const size_t srcOff  = static_cast<size_t>(done) * kAhciSectorSize;
            for (size_t i = 0U; i < bytes; ++i)
                dmaData[i] = src[srcOff + i];
            const bool ok = issueAtaCommand(kAtaCmdWriteDmaExt, lba + done, chunk, true, bytes);
            if (!m_portFaulted)
                zeroBounceBuffer();
            if (!ok)
                return false;
            done += chunk;
        }
        return true;
    }

    /// @brief Flush volatile write caches on the `SATA` drive (`FLUSH CACHE EXT`).
    /// @return True when the flush command completed cleanly.
    bool flush() const noexcept
    {
        if (!m_initialized)
            return false;
        return issueAtaCommand(kAtaCmdFlushCacheExt, 0ULL, 0U, false, 0U);
    }

    /// @brief Return the total capacity of the initialised disk in 512-byte sectors.
    /// @return Sector count, or zero when uninitialized.
    uint64_t sectorCount() const noexcept
    {
        return m_sectorCount;
    }

    /// @brief Return the configured `AHCI` port index.
    /// @return Port index `[0..31]`.
    uint8_t portIndex() const noexcept
    {
        return m_portIndex;
    }

    /// @brief Return whether `AhciBlock` initialised a valid drive.
    /// @return True after successful `initialize()`.
    bool isInitialized() const noexcept
    {
        return m_initialized;
    }

    /// @brief Report whether port recovery failed and blocked `DMA` buffer reuse.
    /// @return True when hardware ownership remains unconfirmed.
    bool isPortFaulted() const noexcept
    {
        return m_portFaulted;
    }

private:
    /// @brief Maximum spin iterations polling `AHCI` controller status bits.
    static constexpr uint32_t kPollLimit = 2000000U;

    /// @brief Read one 32-bit `HBA` register at `offset`.
    /// @param offset Byte offset relative to `m_mmioBase`.
    /// @return Register value.
    uint32_t readHba(uint32_t offset) const noexcept
    {
        return Mmio::read32(m_mmioBase, offset);
    }

    /// @brief Write one 32-bit `HBA` register at `offset`.
    /// @param offset Byte offset relative to `m_mmioBase`.
    /// @param value Value to write.
    void writeHba(uint32_t offset, uint32_t value) const noexcept
    {
        Mmio::write32(m_mmioBase, offset, value);
    }

    /// @brief Compute the byte offset of a port register inside `m_mmioBase`.
    /// @param portOffset Register offset relative to port base.
    /// @return Absolute `MMIO` byte offset.
    uint32_t portRegOffset(uint32_t portOffset) const noexcept
    {
        return kAhciPortBase + static_cast<uint32_t>(m_portIndex) * kAhciPortStride + portOffset;
    }

    /// @brief Read one 32-bit port register at `portOffset`.
    /// @param portOffset Register offset within the selected port bank.
    /// @return Register value.
    uint32_t readPort(uint32_t portOffset) const noexcept
    {
        return readHba(portRegOffset(portOffset));
    }

    /// @brief Write one 32-bit port register at `portOffset`.
    /// @param portOffset Register offset within the selected port bank.
    /// @param value Value to write.
    void writePort(uint32_t portOffset, uint32_t value) const noexcept
    {
        writeHba(portRegOffset(portOffset), value);
    }

    /// @brief Read one little-endian 16-bit word from an `IDENTIFY DEVICE` buffer.
    /// @param buf Raw 512-byte `IDENTIFY` response buffer.
    /// @param wordIndex 16-bit word index `[0..255]`.
    /// @return Decoded 16-bit host-order word.
    static uint16_t readLe16(const uint8_t* buf, size_t wordIndex) noexcept
    {
        const size_t byteOff = wordIndex * 2U;
        return static_cast<unsigned short>(static_cast<unsigned int>(static_cast<uint16_t>(buf[byteOff]))
            | static_cast<uint16_t>(static_cast<unsigned int>(static_cast<uint16_t>(buf[byteOff + 1U])) << 8U));
    }

    /// @brief Zero the `4 kB` bounce buffer after a failed transfer.
    void zeroBounceBuffer() const noexcept
    {
        if (m_dmaVirt == nullptr)
            return;
        uint8_t* dmaData = m_dmaVirt + kAhciDmaDataOffset;
        for (size_t i = 0U; i < 4096U; ++i)
            dmaData[i] = 0U;
    }

    /// @brief Verify `DMA` pool addresses fit within `HBA` addressing capability (`CAP.S64A`).
    /// @param dmaPhys Physical base address of the 2-page `DMA` pool.
    /// @return True when the entire `DMA` pool is addressable by the controller.
    bool dmaRangeAddressable(uint64_t dmaPhys) const noexcept
    {
        const uint64_t dmaBytes = static_cast<uint64_t>(kAhciDmaPages) * 4096ULL;
        const uint64_t lastByte = dmaPhys + dmaBytes - 1ULL;
        if (lastByte < dmaPhys)
            return false;
        if ((lastByte > 0xFFFFFFFFULL) && ((readHba(kAhciRegCap) & kAhciCapS64a) == 0U))
            return false;
        return true;
    }

    /// @brief Stop port engines, disable interrupts, and zero `DMA` state when idle.
    void rollbackPort() noexcept
    {
        const bool stopped = stopPort();
        writePort(kAhciPortIe, 0U);
        if (stopped) {
            writePort(kAhciPortClb, 0U);
            writePort(kAhciPortClbu, 0U);
            writePort(kAhciPortFb, 0U);
            writePort(kAhciPortFbu, 0U);
            if (m_dmaVirt != nullptr) {
                for (size_t i = 0U; i < kAhciDmaPages * 4096U; ++i)
                    m_dmaVirt[i] = 0U;
            }
        } else {
            m_portFaulted = true;
        }
        m_sectorCount = 0ULL;
        m_initialized = false;
    }

    /// @brief Stop the port command list and `FIS` receive engines before reconfiguring.
    /// @return True when `CR` and `FR` both clear cleanly.
    bool stopPort() const noexcept
    {
        uint32_t cmd = readPort(kAhciPortCmd);
        cmd &= ~kAhciPortCmdSt;
        cmd &= ~kAhciPortCmdFre;
        writePort(kAhciPortCmd, cmd);

        for (uint32_t i = 0U; i < kPollLimit; ++i) {
            const uint32_t cur = readPort(kAhciPortCmd);
            if ((cur & (kAhciPortCmdCr | kAhciPortCmdFr)) == 0U)
                return true;
        }
        return false;
    }

    /// @brief Enable `FIS` reception and command processing on the configured port.
    /// @return True when `PxCMD.CR` clears before starting the port.
    bool startPort() const noexcept
    {
        bool idle = false;
        for (uint32_t i = 0U; i < kPollLimit; ++i) {
            if ((readPort(kAhciPortCmd) & kAhciPortCmdCr) == 0U) {
                idle = true;
                break;
            }
        }
        if (!idle) {
            m_portFaulted = true;
            return false;
        }
        const uint32_t withFre = readPort(kAhciPortCmd) | kAhciPortCmdFre;
        writePort(kAhciPortCmd, withFre);
        writePort(kAhciPortCmd, withFre | kAhciPortCmdSt);
        return true;
    }

    /// @brief Enable AHCI mode and check whether the target port hosts an active SATA drive.
    /// @param portIndex Target AHCI port index.
    /// @return True when the port is implemented, linked, and reports a SATA signature.
    bool isSataPortPresent(uint8_t portIndex) const noexcept
    {
        const uint32_t ghc = readHba(kAhciRegGhc);
        if ((ghc & kAhciGhcAe) == 0U)
            writeHba(kAhciRegGhc, ghc | kAhciGhcAe);

        if ((readHba(kAhciRegPi) & (1U << static_cast<unsigned int>(portIndex))) == 0U)
            return false;

        const uint32_t ssts = readPort(kAhciPortSsts);
        if (((ssts & 0x0FU) != 3U) || (((ssts >> 8U) & 0x0FU) != 1U))
            return false;

        return readPort(kAhciPortSig) == kAhciSigSata;
    }

    /// @brief Zero DMA buffers and program port command list and FIS base registers.
    /// @param portIndex Target AHCI port index.
    void configurePortRegisters(uint8_t portIndex) const noexcept
    {
        for (size_t i = 0U; i < kAhciDmaPages * 4096U; ++i)
            m_dmaVirt[i] = 0U;

        const uint64_t clbPhys = m_dmaPhys;
        const uint64_t fbPhys  = m_dmaPhys + kAhciDmaFisOffset;
        writePort(kAhciPortClb, static_cast<uint32_t>(clbPhys & 0xFFFFFFFFULL));
        writePort(kAhciPortClbu, static_cast<uint32_t>(clbPhys >> 32U));
        writePort(kAhciPortFb, static_cast<uint32_t>(fbPhys & 0xFFFFFFFFULL));
        writePort(kAhciPortFbu, static_cast<uint32_t>(fbPhys >> 32U));

        writePort(kAhciPortIe, 0U);
        writePort(kAhciPortIs, 0xFFFFFFFFU);
        writePort(kAhciPortSerr, 0xFFFFFFFFU);
        writeHba(kAhciRegIs, 1U << static_cast<unsigned int>(portIndex));
    }

    /// @brief Parse the 48-bit or 28-bit sector count from an `IDENTIFY DEVICE` payload.
    /// @param id Pointer to the 512-byte `IDENTIFY` response buffer.
    /// @return Sector capacity, or zero when absent.
    static uint64_t parseIdentifySectorCount(const uint8_t* id) noexcept
    {
        const uint64_t lba48Low
            = static_cast<uint64_t>(readLe16(id, 100U)) | (static_cast<uint64_t>(readLe16(id, 101U)) << 16U);
        const uint64_t lba48High
            = static_cast<uint64_t>(readLe16(id, 102U)) | (static_cast<uint64_t>(readLe16(id, 103U)) << 16U);
        const uint64_t lba48 = lba48Low | (lba48High << 32U);
        if (lba48 != 0ULL)
            return lba48;
        return static_cast<uint64_t>(readLe16(id, 60U)) | (static_cast<uint64_t>(readLe16(id, 61U)) << 16U);
    }

    /// @brief Wait until the port clears BSY and DRQ in task file data.
    /// @return True when the port is idle within kPollLimit reads.
    bool waitPortIdle() const noexcept
    {
        for (uint32_t i = 0U; i < kPollLimit; ++i) {
            if ((readPort(kAhciPortTfd) & (kAhciTfdBsy | kAhciTfdDrq)) == 0U)
                return true;
        }
        return false;
    }

    /// @brief Populate slot 0 command header and PRDT descriptor in DMA memory.
    /// @param writeTransfer True for host-to-device writes, false for reads.
    /// @param byteCount Payload size in bytes transferred via PRDT.
    void prepareCommandSlot(bool writeTransfer, uint32_t byteCount) const noexcept
    {
        auto* cmdHdr     = static_cast<volatile AhciCmdHeader*>(static_cast<void*>(m_dmaVirt));
        auto* tableBytes = static_cast<volatile uint8_t*>(static_cast<void*>(m_dmaVirt + kAhciDmaCmdTableOffset));
        for (size_t i = 0U; i < sizeof(AhciCmdTable); ++i)
            tableBytes[i] = 0U;

        const uint64_t tablePhys = m_dmaPhys + kAhciDmaCmdTableOffset;
        uint16_t flags           = 5U; // Command FIS length: 5 dwords (20 bytes).
        if (writeTransfer)
            flags |= static_cast<unsigned int>(static_cast<uint16_t>(1U << 6U));

        cmdHdr->flags = flags;
        cmdHdr->prdtl = static_cast<unsigned short>(byteCount > 0U ? 1U : 0U);
        cmdHdr->prdbc = 0U;
        cmdHdr->ctba  = static_cast<uint32_t>(tablePhys & 0xFFFFFFFFULL);
        cmdHdr->ctbau = static_cast<uint32_t>(tablePhys >> 32U);
        for (size_t i = 0U; i < 4U; ++i)
            cmdHdr->reserved[i] = 0U;

        if (byteCount > 0U) {
            auto* cmdTable
                = static_cast<volatile AhciCmdTable*>(static_cast<void*>(m_dmaVirt + kAhciDmaCmdTableOffset));
            const uint64_t dataPhys    = m_dmaPhys + kAhciDmaDataOffset;
            cmdTable->prdt[0].dba      = static_cast<uint32_t>(dataPhys & 0xFFFFFFFFULL);
            cmdTable->prdt[0].dbau     = static_cast<uint32_t>(dataPhys >> 32U);
            cmdTable->prdt[0].reserved = 0U;
            cmdTable->prdt[0].dbc      = byteCount - 1U;
        }
    }

    /// @brief Write a 20-byte Register H2D FIS into command table slot 0.
    /// @param ataCommand `ATA` command opcode.
    /// @param lba 48-bit starting sector number.
    /// @param sectorCount 16-bit sector transfer count.
    void populateRegH2dFis(uint8_t ataCommand, uint64_t lba, uint16_t sectorCount) const noexcept
    {
        auto* cmdTable    = static_cast<volatile AhciCmdTable*>(static_cast<void*>(m_dmaVirt + kAhciDmaCmdTableOffset));
        cmdTable->cfis[0] = kAhciFisTypeRegH2D;
        cmdTable->cfis[1] = static_cast<unsigned char>(1U << 7U); // Command flag (`C = 1`).
        cmdTable->cfis[2] = ataCommand;
        cmdTable->cfis[3] = 0U;
        cmdTable->cfis[4] = static_cast<uint8_t>(lba & 0xFFULL);
        cmdTable->cfis[5] = static_cast<uint8_t>((lba >> 8U) & 0xFFULL);
        cmdTable->cfis[6] = static_cast<uint8_t>((lba >> 16U) & 0xFFULL);
        cmdTable->cfis[7] = static_cast<uint8_t>(1U << 6U); // LBA mode.
        cmdTable->cfis[8] = static_cast<uint8_t>((lba >> 24U) & 0xFFULL);
        cmdTable->cfis[9] = static_cast<uint8_t>((lba >> 32U) & 0xFFULL);
        cmdTable->cfis[10] = static_cast<uint8_t>((lba >> 40U) & 0xFFULL);
        cmdTable->cfis[11] = 0U;
        cmdTable->cfis[12] = static_cast<uint8_t>(sectorCount & 0xFFU);
        cmdTable->cfis[13] = static_cast<uint8_t>((static_cast<unsigned int>(sectorCount) >> 8U) & 0xFFU);
    }

    /// @brief Poll slot 0 completion and check task-file error status bits.
    /// @return True when slot 0 completes without errors.
    bool waitCommandComplete() const noexcept
    {
        for (uint32_t i = 0U; i < kPollLimit; ++i) {
            if ((readPort(kAhciPortCi) & 1U) == 0U) {
                const uint32_t is  = readPort(kAhciPortIs);
                const uint32_t tfd = readPort(kAhciPortTfd);
                return ((is & kAhciPortIsTfes) == 0U) && ((tfd & kAhciTfdErr) == 0U);
            }
            if ((readPort(kAhciPortIs) & kAhciPortIsTfes) != 0U)
                return false;
        }
        return false;
    }

    /// @brief Stop port engines, clear errors, reset stuck hardware, and confirm `PxCI` clears.
    /// @return True when hardware is quiesced and safe for `DMA` reuse; false latches fault.
    bool recoverPort() const noexcept
    {
        if (!stopPort()) {
            m_portFaulted = true;
            return false;
        }
        writePort(kAhciPortSerr, 0xFFFFFFFFU);
        writePort(kAhciPortIs, 0xFFFFFFFFU);
        const bool needReset
            = ((readPort(kAhciPortCi) & 1U) != 0U) || ((readPort(kAhciPortTfd) & (kAhciTfdBsy | kAhciTfdDrq)) != 0U);
        if (needReset) {
            const uint32_t sctl = readPort(kAhciPortSctl) & ~0xFU;
            writePort(kAhciPortSctl, sctl | 1U);
            for (uint32_t d = 0U; d < 1024U; ++d) {
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - bounded COMRESET settle poll
                (void)readPort(kAhciPortSsts);
            }
            writePort(kAhciPortSctl, sctl);
            for (uint32_t i = 0U; i < kPollLimit; ++i) {
                if ((readPort(kAhciPortCi) & 1U) == 0U)
                    break;
            }
        }
        if ((readPort(kAhciPortCi) & 1U) != 0U) {
            m_portFaulted = true;
            return false;
        }
        if (!startPort() || !waitPortIdle()) {
            m_portFaulted = true;
            return false;
        }
        return true;
    }

    /// @brief Submit one `H2D` command on slot `0` and poll until completion or error.
    /// @param ataCommand `ATA` command opcode (`0xEC`, `0x25`, `0x35`, `0xEA`).
    /// @param lba 48-bit starting sector number.
    /// @param sectorCount 16-bit sector transfer count.
    /// @param writeTransfer True for host-to-device writes, false for reads.
    /// @param byteCount Payload size in bytes transferred via `PRDT`.
    /// @return True when slot `0` finishes without errors and `PRDBC` matches `byteCount`.
    bool issueAtaCommand(
        uint8_t ataCommand, uint64_t lba, uint16_t sectorCount, bool writeTransfer, uint32_t byteCount) const noexcept
    {
        if (m_portFaulted || !waitPortIdle() || ((readPort(kAhciPortCi) & 1U) != 0U))
            return false;
        writePort(kAhciPortIs, 0xFFFFFFFFU);
        prepareCommandSlot(writeTransfer, byteCount);
        populateRegH2dFis(ataCommand, lba, sectorCount);
        writePort(kAhciPortCi, 1U);
        if (!waitCommandComplete()) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort port recovery before returning
            // false
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - port recovery before returning false
            (void)recoverPort();
            return false;
        }
        if (byteCount > 0U) {
            const auto* cmdHdr = static_cast<const volatile AhciCmdHeader*>(static_cast<const void*>(m_dmaVirt));
            if (cmdHdr->prdbc != byteCount)
                return false;
        }
        return true;
    }

    /// @brief Mapped `AHCI` controller `MMIO` base address.
    uintptr_t m_mmioBase { 0U };
    /// @brief Virtual address of the 2-page contiguous `DMA` buffer pool.
    uint8_t* m_dmaVirt { nullptr };
    /// @brief Physical address of the 2-page contiguous `DMA` buffer pool.
    uint64_t m_dmaPhys { 0ULL };
    /// @brief Capacity of the attached `SATA` drive in 512-byte sectors.
    uint64_t m_sectorCount { 0ULL };
    /// @brief Configured `AHCI` controller port index.
    uint8_t m_portIndex { 1U };
    /// @brief True when port recovery failed and `DMA` memory must stay untouched.
    mutable bool m_portFaulted { false };
    /// @brief True when initialisation and `IDENTIFY DEVICE` succeeded.
    bool m_initialized { false };
};

} // namespace victorios::hal
