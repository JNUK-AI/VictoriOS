#pragma once

#include "victorios/hal/LocalApic.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::hal {

/// @brief Intel `PCI` vendor identifier for `e1000` network controllers.
inline constexpr uint16_t kE1000VendorId = 0x8086U;

/// @brief Intel `82540EM` `PCI` device identifier emulated by `QEMU`.
inline constexpr uint16_t kE1000DeviceId = 0x100EU;

/// @brief Byte size of the `e1000` `MMIO` register aperture (`128 kB`).
inline constexpr uint64_t kE1000MmioSize = 0x20000ULL;

/// @brief Number of receive descriptors in the `e1000` receive ring.
inline constexpr uint16_t kE1000RxDescCount = 16U;

/// @brief Number of transmit descriptors in the `e1000` transmit ring.
inline constexpr uint16_t kE1000TxDescCount = 16U;

/// @brief Byte size of each preallocated `DMA` packet buffer slot.
inline constexpr size_t kE1000PacketBufSize = 2048U;

/// @brief Total `4 kB` contiguous physical pages needed for `e1000` rings and packet buffers.
inline constexpr size_t kE1000DmaPages = 17U;

/// @brief Maximum Ethernet frame payload plus header length supported on wire.
inline constexpr size_t kE1000MaxFrameBytes = 1518U;

/// @brief Device Control register (`CTRL`) offset.
inline constexpr uint32_t kE1000RegCtrl = 0x0000U;

/// @brief Device Status register (`STATUS`) offset.
inline constexpr uint32_t kE1000RegStatus = 0x0008U;

/// @brief Electrically Erasable Programmable Read-Only Memory (`EEPROM`) read register (`EERD`) offset.
inline constexpr uint32_t kE1000RegEerd = 0x0014U;

/// @brief Interrupt Cause Read register (`ICR`) offset.
inline constexpr uint32_t kE1000RegIcr = 0x00C0U;

/// @brief Interrupt Mask Set/Read register (`IMS`) offset.
inline constexpr uint32_t kE1000RegIms = 0x00D0U;

/// @brief Interrupt Mask Clear register (`IMC`) offset.
inline constexpr uint32_t kE1000RegImc = 0x00D8U;

/// @brief `IMS` bit enabling Transmit Descriptor Written Back interrupts (`TXDW`).
inline constexpr uint32_t kE1000ImsTxdw = 1U << 0U;

/// @brief `IMS` bit enabling Transmit Queue Empty interrupts (`TXQE`).
inline constexpr uint32_t kE1000ImsTxqe = 1U << 1U;

/// @brief `IMS` bit enabling Link Status Change interrupts (`LSC`).
inline constexpr uint32_t kE1000ImsLsc = 1U << 2U;

/// @brief `IMS` bit enabling Receiver Timer interrupts (`RXT0`).
inline constexpr uint32_t kE1000ImsRxt0 = 1U << 7U;

/// @brief Receive Control register (`RCTL`) offset.
inline constexpr uint32_t kE1000RegRctl = 0x0100U;

/// @brief Transmit Control register (`TCTL`) offset.
inline constexpr uint32_t kE1000RegTctl = 0x0400U;

/// @brief Transmit Inter-Packet Gap register (`TIPG`) offset.
inline constexpr uint32_t kE1000RegTipg = 0x0410U;

/// @brief Receive Descriptor Base Low register (`RDBAL`) offset.
inline constexpr uint32_t kE1000RegRdbal = 0x2800U;

/// @brief Receive Descriptor Base High register (`RDBAH`) offset.
inline constexpr uint32_t kE1000RegRdbah = 0x2804U;

/// @brief Receive Descriptor Length register (`RDLEN`) offset.
inline constexpr uint32_t kE1000RegRdlen = 0x2808U;

/// @brief Receive Descriptor Head register (`RDH`) offset.
inline constexpr uint32_t kE1000RegRdh = 0x2810U;

/// @brief Receive Descriptor Tail register (`RDT`) offset.
inline constexpr uint32_t kE1000RegRdt = 0x2818U;

/// @brief Transmit Descriptor Base Low register (`TDBAL`) offset.
inline constexpr uint32_t kE1000RegTdbal = 0x3800U;

/// @brief Transmit Descriptor Base High register (`TDBAH`) offset.
inline constexpr uint32_t kE1000RegTdbah = 0x3804U;

/// @brief Transmit Descriptor Length register (`TDLEN`) offset.
inline constexpr uint32_t kE1000RegTdlen = 0x3808U;

/// @brief Transmit Descriptor Head register (`TDH`) offset.
inline constexpr uint32_t kE1000RegTdh = 0x3810U;

/// @brief Transmit Descriptor Tail register (`TDT`) offset.
inline constexpr uint32_t kE1000RegTdt = 0x3818U;

/// @brief Multicast Table Array (`MTA`) base register offset.
inline constexpr uint32_t kE1000RegMtaBase = 0x5200U;

/// @brief Receive Address Low register zero (`RAL0`) offset.
inline constexpr uint32_t kE1000RegRal0 = 0x5400U;

/// @brief Receive Address High register zero (`RAH0`) offset.
inline constexpr uint32_t kE1000RegRah0 = 0x5404U;

/// @brief `CTRL` Set Link Up bit (`SLU`, bit 6).
inline constexpr uint32_t kE1000CtrlSlu = 1U << 6U;

/// @brief `CTRL` Device Reset bit (`RST`, bit 26).
inline constexpr uint32_t kE1000CtrlRst = 1U << 26U;

/// @brief `STATUS` Link Up bit (`LU`, bit 1).
inline constexpr uint32_t kE1000StatusLu = 1U << 1U;

/// @brief `EERD` Start Read bit (bit 0).
inline constexpr uint32_t kE1000EerdStart = 1U << 0U;

/// @brief `EERD` Read Done bit (bit 4).
inline constexpr uint32_t kE1000EerdDone = 1U << 4U;

/// @brief `RCTL` Receiver Enable bit (`EN`, bit 1).
inline constexpr uint32_t kE1000RctlEn = 1U << 1U;

/// @brief `RCTL` Broadcast Accept Mode bit (`BAM`, bit 15).
inline constexpr uint32_t kE1000RctlBam = 1U << 15U;

/// @brief `RCTL` Strip Ethernet `CRC` bit (`SECRC`, bit 26).
inline constexpr uint32_t kE1000RctlSecrc = 1U << 26U;

/// @brief `TCTL` Transmitter Enable bit (`EN`, bit 1).
inline constexpr uint32_t kE1000TctlEn = 1U << 1U;

/// @brief `TCTL` Pad Short Packets bit (`PSP`, bit 3).
inline constexpr uint32_t kE1000TctlPsp = 1U << 3U;

/// @brief `TCTL` default collision threshold and distance configuration.
inline constexpr uint32_t kE1000TctlDefault = kE1000TctlEn | kE1000TctlPsp | (0x10U << 4U) | (0x40U << 12U);

/// @brief Default `TIPG` register value for Institute of Electrical and Electronics Engineers (`IEEE`) 802.3
/// full-duplex operation.
inline constexpr uint32_t kE1000TipgDefault = 0x0060200AU;

/// @brief Receive descriptor `status` bit indicating hardware completion (`DD`).
inline constexpr uint8_t kE1000RxStatDd = static_cast<unsigned char>(1U << 0U);

/// @brief Receive descriptor `status` bit marking End Of Packet (`EOP`).
inline constexpr uint8_t kE1000RxStatEop = static_cast<unsigned char>(1U << 1U);

/// @brief Transmit descriptor `cmd` bit marking End Of Packet (`EOP`).
inline constexpr uint8_t kE1000TxCmdEop = static_cast<unsigned char>(1U << 0U);

/// @brief Transmit descriptor `cmd` bit inserting Ethernet `FCS` (`IFCS`).
inline constexpr uint8_t kE1000TxCmdIfcs = static_cast<unsigned char>(1U << 1U);

/// @brief Transmit descriptor `cmd` bit requesting Report Status (`RS`).
inline constexpr uint8_t kE1000TxCmdRs = static_cast<unsigned char>(1U << 3U);

/// @brief Transmit descriptor `status` bit indicating hardware completion (`DD`).
inline constexpr uint8_t kE1000TxStatDd = static_cast<unsigned char>(1U << 0U);

/// @brief Hardware 16-byte `e1000` legacy receive descriptor layout.
/// @satisfies VICTORIOS-SRV-NET-001-02
struct E1000RxDesc {
    /// @brief Physical 64-bit address of the receive `DMA` packet buffer.
    uint64_t addr { 0ULL };
    /// @brief Received frame byte length written by hardware.
    uint16_t length { 0U };
    /// @brief Hardware checksum value.
    uint16_t checksum { 0U };
    /// @brief Descriptor completion status bits (`kE1000RxStatDd`).
    uint8_t status { 0U };
    /// @brief Receive error flags written by hardware.
    uint8_t errors { 0U };
    /// @brief Virtual local area network tag field.
    uint16_t special { 0U };
};

static_assert(sizeof(E1000RxDesc) == 16U, "E1000RxDesc must be 16 bytes");

/// @brief Hardware 16-byte `e1000` legacy transmit descriptor layout.
/// @satisfies VICTORIOS-SRV-NET-001-02
struct E1000TxDesc {
    /// @brief Physical 64-bit address of the transmit `DMA` packet buffer.
    uint64_t addr { 0ULL };
    /// @brief Transmit frame byte length.
    uint16_t length { 0U };
    /// @brief Checksum offset field.
    uint8_t cso { 0U };
    /// @brief Transmit command bits (`EOP`, `IFCS`, `RS`).
    uint8_t cmd { 0U };
    /// @brief Descriptor completion status bits (`kE1000TxStatDd`).
    uint8_t status { 0U };
    /// @brief Checksum start field.
    uint8_t css { 0U };
    /// @brief Virtual local area network tag field.
    uint16_t special { 0U };
};

static_assert(sizeof(E1000TxDesc) == 16U, "E1000TxDesc must be 16 bytes");

/// @brief Concept-parameterized Intel `82540EM` (`e1000`) Network Interface Controller (`NIC`) driver.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @satisfies VICTORIOS-SRV-NET-001-02
template <MmioDevice Mmio> class E1000Nic {
public:
    /// @brief Construct an uninitialized `E1000Nic` driver instance.
    constexpr E1000Nic() noexcept = default;

    /// @brief Reset the controller, read its Media Access Control (`MAC`) address, and configure rings.
    /// @param mmioBase Mapped virtual base address of the `e1000` `MMIO` window.
    /// @param dmaVirt Mapped virtual address of the `kE1000DmaPages`-page `DMA` buffer.
    /// @param dmaPhys Physical base address of the `kE1000DmaPages`-page `DMA` buffer.
    /// @return True when initialisation completed cleanly.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores or mutates non-const dmaVirt handle
    bool initialize(uintptr_t mmioBase, uint8_t* dmaVirt, uint64_t dmaPhys) noexcept
    {
        if ((mmioBase == 0U) || (dmaVirt == nullptr) || (dmaPhys == 0ULL))
            return false;

        m_mmioBase = mmioBase;
        m_dmaVirt  = dmaVirt;
        m_dmaPhys  = dmaPhys;
        m_rxCur    = 0U;
        m_txCur    = 0U;

        if (!resetController())
            return false;
        if (!loadMacAddress())
            return false;

        for (uint32_t i = 0U; i < 128U; ++i)
            Mmio::write32(m_mmioBase, kE1000RegMtaBase + i * 4U, 0U);

        initDescriptorRings();
        programRingRegisters();
        m_initialized = true;
        return true;
    }

    /// @brief Queue one raw Ethernet frame on the transmit descriptor ring.
    /// @param frame Ethernet frame bytes `[1..kE1000MaxFrameBytes]`.
    /// @return True when queued onto the hardware ring.
    bool transmitFrame(victorios::types::Span<const uint8_t> frame) noexcept
    {
        if (!m_initialized || frame.empty() || (frame.size() > kE1000MaxFrameBytes))
            return false;

        volatile uint8_t* statusPtr = &m_txRing[m_txCur].status;
        uint32_t spins              = 0U;
        while ((static_cast<unsigned int>(*statusPtr) & static_cast<unsigned int>(kE1000TxStatDd)) == 0U) {
            if (++spins > 100000U)
                return false;
        }

        uint8_t* dst = m_txBufBase + static_cast<size_t>(m_txCur) * kE1000PacketBufSize;
        for (size_t i = 0U; i < frame.size(); ++i)
            dst[i] = frame[i];

        const unsigned int txCmd = static_cast<unsigned int>(kE1000TxCmdEop)
            | static_cast<unsigned int>(kE1000TxCmdIfcs) | static_cast<unsigned int>(kE1000TxCmdRs);
        m_txRing[m_txCur].length = static_cast<uint16_t>(frame.size());
        m_txRing[m_txCur].cmd    = static_cast<unsigned char>(txCmd);
        *statusPtr               = 0U;
        asm volatile("" : : : "memory");

        m_txCur = static_cast<uint16_t>((m_txCur + 1U) % kE1000TxDescCount);
        Mmio::write32(m_mmioBase, kE1000RegTdt, static_cast<uint32_t>(m_txCur));
        return true;
    }

    /// @brief Poll and copy the next completed receive frame from the receive descriptor ring.
    /// @param outFrame Destination byte span receiving Ethernet frame bytes.
    /// @param outLen Output byte length copied into `outFrame`.
    /// @return True when a completed frame was dequeued.
    bool receiveFrame(victorios::types::Span<uint8_t> outFrame, size_t& outLen) noexcept
    {
        outLen = 0U;
        if (!m_initialized || outFrame.empty())
            return false;

        for (uint16_t step = 0U; step < kE1000RxDescCount; ++step) {
            volatile uint8_t* statusPtr = &m_rxRing[m_rxCur].status;
            if ((static_cast<unsigned int>(*statusPtr) & static_cast<unsigned int>(kE1000RxStatDd)) == 0U)
                return false;

            asm volatile("" : : : "memory");
            const uint8_t status = *statusPtr;
            const uint8_t errors = m_rxRing[m_rxCur].errors;
            const size_t pktLen  = static_cast<size_t>(m_rxRing[m_rxCur].length);

            const bool isEop = (static_cast<unsigned int>(status) & static_cast<unsigned int>(kE1000RxStatEop)) != 0U;
            bool valid       = false;
            if (m_discardUntilEop) {
                if (isEop)
                    m_discardUntilEop = false;
            } else {
                if (!isEop) {
                    m_discardUntilEop = true;
                } else {
                    const bool frameOk = (errors == 0U) && (pktLen > 0U) && (pktLen <= outFrame.size())
                        && (pktLen <= kE1000PacketBufSize);
                    if (frameOk) {
                        const uint8_t* src = m_rxBufBase + static_cast<size_t>(m_rxCur) * kE1000PacketBufSize;
                        for (size_t i = 0U; i < pktLen; ++i)
                            outFrame[i] = src[i];
                        outLen = pktLen;
                        valid  = true;
                    }
                }
            }

            *statusPtr               = 0U;
            m_rxRing[m_rxCur].errors = 0U;
            asm volatile("" : : : "memory");

            const uint16_t completedIdx = m_rxCur;
            m_rxCur                     = static_cast<uint16_t>((m_rxCur + 1U) % kE1000RxDescCount);
            Mmio::write32(m_mmioBase, kE1000RegRdt, static_cast<uint32_t>(completedIdx));
            if (valid)
                return true;
        }
        return false;
    }

    /// @brief Return the 6-byte hardware `MAC` address learned during initialisation.
    /// @return Pointer to the 6-byte `MAC` address array.
    const uint8_t* macAddress() const noexcept
    {
        return m_mac;
    }

    /// @brief Query whether the physical link status bit is active.
    /// @return True when initialised and `STATUS` reports link up.
    bool isLinkUp() const noexcept
    {
        if (!m_initialized)
            return false;
        return (Mmio::read32(m_mmioBase, kE1000RegStatus) & kE1000StatusLu) != 0U;
    }

    /// @brief Return whether initialise() succeeded on this `NIC` instance.
    /// @return True when rings and `MMIO` registers are active.
    constexpr bool isInitialized() const noexcept
    {
        return m_initialized;
    }

    /// @brief Clear pending causes and enable the specified `e1000` interrupt mask bits in `IMS`.
    /// @param mask Bitmask of `kE1000Ims*` events to unmask.
    void enableInterrupts(uint32_t mask) const noexcept
    {
        if (!m_initialized)
            return;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - hardware register read-to-clear side effect
        (void)Mmio::read32(m_mmioBase, kE1000RegIcr);
        Mmio::write32(m_mmioBase, kE1000RegIms, mask);
    }

    /// @brief Mask all `e1000` interrupt causes through `IMC` and clear `ICR`.
    void disableInterrupts() const noexcept
    {
        if (!m_initialized)
            return;
        Mmio::write32(m_mmioBase, kE1000RegImc, 0xFFFFFFFFU);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - hardware register read-to-clear side effect
        (void)Mmio::read32(m_mmioBase, kE1000RegIcr);
    }

    /// @brief Read and acknowledge pending `e1000` interrupt causes from `ICR`.
    /// @return Bitmask of latched `e1000` interrupt cause flags, or zero when uninitialized.
    uint32_t readAndClearInterrupts() const noexcept
    {
        if (!m_initialized)
            return 0U;
        return Mmio::read32(m_mmioBase, kE1000RegIcr);
    }

private:
    /// @brief Reset the e1000 hardware, mask interrupts, and assert Set Link Up.
    /// @return True when `CTRL.RST` self-clears within bounded polling.
    bool resetController() const noexcept
    {
        const uint32_t curCtrl = Mmio::read32(m_mmioBase, kE1000RegCtrl);
        Mmio::write32(m_mmioBase, kE1000RegCtrl, curCtrl | kE1000CtrlRst);
        bool resetDone = false;
        for (uint32_t i = 0U; i < 10000U; ++i) {
            if ((Mmio::read32(m_mmioBase, kE1000RegCtrl) & kE1000CtrlRst) == 0U) {
                resetDone = true;
                break;
            }
        }
        if (!resetDone)
            return false;
        Mmio::write32(m_mmioBase, kE1000RegImc, 0xFFFFFFFFU);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - hardware register read-to-clear side effect
        (void)Mmio::read32(m_mmioBase, kE1000RegIcr);
        Mmio::write32(
            m_mmioBase, kE1000RegCtrl, (Mmio::read32(m_mmioBase, kE1000RegCtrl) | kE1000CtrlSlu) & ~(1U << 31U));
        return true;
    }

    /// @brief Zero descriptor page and populate receive and transmit descriptor rings.
    void initDescriptorRings() noexcept
    {
        for (size_t i = 0U; i < 4096U; ++i)
            m_dmaVirt[i] = 0U;

        m_rxRing    = static_cast<E1000RxDesc*>(static_cast<void*>(m_dmaVirt));
        m_txRing    = static_cast<E1000TxDesc*>(static_cast<void*>(m_dmaVirt + 2048U));
        m_rxBufBase = m_dmaVirt + 4096U;
        m_txBufBase = m_dmaVirt + 4096U + (static_cast<size_t>(kE1000RxDescCount) * kE1000PacketBufSize);

        const uint64_t rxBufPhys = m_dmaPhys + 4096ULL;
        const uint64_t txBufPhys
            = m_dmaPhys + 4096ULL + (static_cast<uint64_t>(kE1000RxDescCount) * kE1000PacketBufSize);

        for (uint16_t i = 0U; i < kE1000RxDescCount; ++i) {
            m_rxRing[i]      = E1000RxDesc {};
            m_rxRing[i].addr = rxBufPhys + static_cast<uint64_t>(i) * kE1000PacketBufSize;
        }
        for (uint16_t i = 0U; i < kE1000TxDescCount; ++i) {
            m_txRing[i]        = E1000TxDesc {};
            m_txRing[i].addr   = txBufPhys + static_cast<uint64_t>(i) * kE1000PacketBufSize;
            m_txRing[i].status = kE1000TxStatDd;
        }
    }

    /// @brief Program e1000 receive and transmit ring base, length, head, tail, and control registers.
    void programRingRegisters() const noexcept
    {
        const uint64_t rxRingPhys = m_dmaPhys;
        const uint64_t txRingPhys = m_dmaPhys + 2048ULL;

        Mmio::write32(m_mmioBase, kE1000RegRdbal, static_cast<uint32_t>(rxRingPhys & 0xFFFFFFFFULL));
        Mmio::write32(m_mmioBase, kE1000RegRdbah, static_cast<uint32_t>(rxRingPhys >> 32U));
        Mmio::write32(m_mmioBase, kE1000RegRdlen, static_cast<uint32_t>(kE1000RxDescCount) * sizeof(E1000RxDesc));
        Mmio::write32(m_mmioBase, kE1000RegRdh, 0U);
        Mmio::write32(m_mmioBase, kE1000RegRdt, static_cast<uint32_t>(kE1000RxDescCount - 1U));
        Mmio::write32(m_mmioBase, kE1000RegRctl, kE1000RctlEn | kE1000RctlBam | kE1000RctlSecrc);

        Mmio::write32(m_mmioBase, kE1000RegTdbal, static_cast<uint32_t>(txRingPhys & 0xFFFFFFFFULL));
        Mmio::write32(m_mmioBase, kE1000RegTdbah, static_cast<uint32_t>(txRingPhys >> 32U));
        Mmio::write32(m_mmioBase, kE1000RegTdlen, static_cast<uint32_t>(kE1000TxDescCount) * sizeof(E1000TxDesc));
        Mmio::write32(m_mmioBase, kE1000RegTdh, 0U);
        Mmio::write32(m_mmioBase, kE1000RegTdt, 0U);
        Mmio::write32(m_mmioBase, kE1000RegTctl, kE1000TctlDefault);
        Mmio::write32(m_mmioBase, kE1000RegTipg, kE1000TipgDefault);
    }

    /// @brief Read one 16-bit word from `e1000` `EEPROM` via `EERD`.
    /// @param wordAddr Word offset `[0..2]`.
    /// @param outWord Output 16-bit word value.
    /// @return True when `EERD` completed within bounded polling.
    bool readEepromWord(uint8_t wordAddr, uint16_t& outWord) const noexcept
    {
        Mmio::write32(m_mmioBase, kE1000RegEerd, (static_cast<uint32_t>(wordAddr) << 8U) | kE1000EerdStart);
        for (uint32_t i = 0U; i < 10000U; ++i) {
            const uint32_t val = Mmio::read32(m_mmioBase, kE1000RegEerd);
            if ((val & kE1000EerdDone) != 0U) {
                outWord = static_cast<uint16_t>(val >> 16U);
                return true;
            }
        }
        return false;
    }

    /// @brief Populate `m_mac` from `RAL0`/`RAH0` or fallback `EEPROM` words.
    /// @return True when a valid `MAC` address loaded cleanly.
    bool loadMacAddress() noexcept
    {
        uint32_t ral = Mmio::read32(m_mmioBase, kE1000RegRal0);
        uint32_t rah = Mmio::read32(m_mmioBase, kE1000RegRah0);
        if ((ral == 0U) && ((rah & 0xFFFFU) == 0U)) {
            uint16_t w0 = 0U;
            uint16_t w1 = 0U;
            uint16_t w2 = 0U;
            if (!readEepromWord(0U, w0) || !readEepromWord(1U, w1) || !readEepromWord(2U, w2))
                return false;
            ral = static_cast<uint32_t>(w0) | (static_cast<uint32_t>(w1) << 16U);
            rah = static_cast<uint32_t>(w2) | (1U << 31U);
            Mmio::write32(m_mmioBase, kE1000RegRal0, ral);
            Mmio::write32(m_mmioBase, kE1000RegRah0, rah);
        } else if ((rah & (1U << 31U)) == 0U) {
            Mmio::write32(m_mmioBase, kE1000RegRah0, rah | (1U << 31U));
        }
        // else: intentionally unhandled

        m_mac[0]                  = static_cast<uint8_t>(ral & 0xFFU);
        m_mac[1]                  = static_cast<uint8_t>((ral >> 8U) & 0xFFU);
        m_mac[2]                  = static_cast<uint8_t>((ral >> 16U) & 0xFFU);
        m_mac[3]                  = static_cast<uint8_t>((ral >> 24U) & 0xFFU);
        m_mac[4]                  = static_cast<uint8_t>(rah & 0xFFU);
        m_mac[5]                  = static_cast<uint8_t>((rah >> 8U) & 0xFFU);
        const unsigned int anyMac = static_cast<unsigned int>(m_mac[0]) | static_cast<unsigned int>(m_mac[1])
            | static_cast<unsigned int>(m_mac[2]) | static_cast<unsigned int>(m_mac[3])
            | static_cast<unsigned int>(m_mac[4]) | static_cast<unsigned int>(m_mac[5]);
        if ((anyMac == 0U) || ((static_cast<unsigned int>(m_mac[0]) & 0x01U) != 0U))
            return false;
        return true;
    }

    /// @brief Mapped virtual base address of the `e1000` `MMIO` aperture.
    uintptr_t m_mmioBase { 0U };
    /// @brief Mapped virtual base address of the 17-page `DMA` pool.
    uint8_t* m_dmaVirt { nullptr };
    /// @brief Physical base address of the 17-page `DMA` pool.
    uint64_t m_dmaPhys { 0ULL };
    /// @brief Pointer to the receive descriptor ring inside page 0.
    E1000RxDesc* m_rxRing { nullptr };
    /// @brief Pointer to the transmit descriptor ring inside page 0.
    E1000TxDesc* m_txRing { nullptr };
    /// @brief Base virtual pointer for receive `DMA` packet buffers.
    uint8_t* m_rxBufBase { nullptr };
    /// @brief Base virtual pointer for transmit `DMA` packet buffers.
    uint8_t* m_txBufBase { nullptr };
    /// @brief Learned 6-byte hardware `MAC` address.
    uint8_t m_mac[6] {};
    /// @brief True while discarding trailing fragments of an oversized/non-EOP frame.
    bool m_discardUntilEop { false };
    /// @brief Next software receive descriptor index.
    uint16_t m_rxCur { 0U };
    /// @brief Next software transmit descriptor index.
    uint16_t m_txCur { 0U };
    /// @brief Initialisation completion flag.
    bool m_initialized { false };
};

} // namespace victorios::hal
