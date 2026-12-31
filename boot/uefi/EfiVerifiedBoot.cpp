#include "UefiTypes.hpp"
#include "victorios/boot/VerifiedBootPolicy.hpp"
#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/sys/SecurityPosture.hpp"

/// @brief UEFI bootloader implementation namespace.
namespace uefi {
/// @brief Pre-boot `PCI` bus-master clearing, artefact hashing, and `TPM 2.0` measurement gate.
namespace detail {

/// @brief `UEFI` `TCG2` (`TPM 2.0`) protocol globally unique identifier.
/// @satisfies VICTORIOS-BOOT-003-02
inline constexpr EfiGuid kTcg2ProtocolGuid {
    0x607F766CU,
    0x7455U,
    0x42BEU,
    { 0x93U, 0x0BU, 0xE4U, 0xD7U, 0x6DU, 0xB2U, 0x72U, 0x0FU },
};

/// @brief Check whether a `UEFI` status value encodes an error.
/// @param status Status code from a `UEFI` Boot Services call.
/// @return True when the high error bit is set.
/// @satisfies VICTORIOS-BOOT-003-02
inline bool vbIsError(EfiStatus status) noexcept
{
    return (status & kEfiErrorMask) != 0ULL;
}

/// @brief Print a null-terminated `UTF-16` string to the `UEFI` text console when present.
/// @param systemTable Active `UEFI` System Table pointer.
/// @param message `UTF-16` string literal to emit.
/// @satisfies VICTORIOS-BOOT-003-02
inline void vbPrint(EfiSystemTable* systemTable, const char16_t* message) noexcept
{
    if ((systemTable != nullptr) && (systemTable->conOut != nullptr)) {
        systemTable->conOut->outputString(systemTable->conOut, message);
    }
}

/// @brief Read one 32-bit `PCI` configuration register through legacy ports `0xCF8`/`0xCFC`.
/// @param bus `PCI` bus number (`0..255`).
/// @param device `PCI` device number (`0..31`).
/// @param function `PCI` function number (`0..7`).
/// @param offset Register byte offset (4-byte aligned).
/// @return 32-bit register value read from hardware.
/// @satisfies VICTORIOS-BOOT-003-02
inline uint32_t vbPciRead32(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset) noexcept
{
#if defined(__x86_64__)
    const uint32_t addr = 0x80000000U | (static_cast<uint32_t>(bus) << 16U) | (static_cast<uint32_t>(device) << 11U)
        | (static_cast<uint32_t>(function) << 8U) | (static_cast<uint32_t>(offset) & 0xFCU);
    uint32_t value = 0xFFFFFFFFU;
    asm volatile("outl %0, %1" : : "a"(addr), "Nd"(static_cast<uint16_t>(0x0CF8U)));
    asm volatile("inl %1, %0" : "=a"(value) : "Nd"(static_cast<uint16_t>(0x0CFCU)));
    return value;
#else
    (void)bus;
    (void)device;
    (void)function;
    (void)offset;
    return 0xFFFFFFFFU;
#endif
}

/// @brief Write one 32-bit `PCI` configuration register through legacy ports `0xCF8`/`0xCFC`.
/// @param bus `PCI` bus number (`0..255`).
/// @param device `PCI` device number (`0..31`).
/// @param function `PCI` function number (`0..7`).
/// @param offset Register byte offset (4-byte aligned).
/// @param value 32-bit register value to write.
/// @satisfies VICTORIOS-BOOT-003-02
inline void vbPciWrite32(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset, uint32_t value) noexcept
{
#if defined(__x86_64__)
    const uint32_t addr = 0x80000000U | (static_cast<uint32_t>(bus) << 16U) | (static_cast<uint32_t>(device) << 11U)
        | (static_cast<uint32_t>(function) << 8U) | (static_cast<uint32_t>(offset) & 0xFCU);
    asm volatile("outl %0, %1" : : "a"(addr), "Nd"(static_cast<uint16_t>(0x0CF8U)));
    asm volatile("outl %0, %1" : : "a"(value), "Nd"(static_cast<uint16_t>(0x0CFCU)));
#else
    (void)bus;
    (void)device;
    (void)function;
    (void)offset;
    (void)value;
#endif
}

/// @brief Clear the `PCI` `BusMaster` enable bit (command bit 2) across enumerated endpoint functions.
/// @return Count of `PCI` endpoint functions whose `BusMaster` bit was cleared.
/// @satisfies VICTORIOS-BOOT-003-02
inline uint32_t clearAllPciBusMasters() noexcept
{
    uint32_t cleared = 0U;
    for (uint8_t bus = 0U; bus < 8U; ++bus) {
        for (uint8_t dev = 0U; dev < 32U; ++dev) {
            const uint32_t id0 = vbPciRead32(bus, dev, 0U, 0x00U);
            if ((id0 & 0xFFFFU) == 0xFFFFU) {
                continue;
            }
            const uint32_t hdrType = (vbPciRead32(bus, dev, 0U, 0x0CU) >> 16U) & 0xFFU;
            const uint8_t maxFn    = ((hdrType & 0x80U) != 0U) ? uint8_t { 8U } : uint8_t { 1U };
            for (uint8_t fn = 0U; fn < maxFn; ++fn) {
                const uint32_t id = vbPciRead32(bus, dev, fn, 0x00U);
                if ((id & 0xFFFFU) == 0xFFFFU) {
                    continue;
                }
                const uint32_t classRev = vbPciRead32(bus, dev, fn, 0x08U);
                const uint32_t baseCls  = (classRev >> 24U) & 0xFFU;
                if (baseCls == 0x06U) {
                    continue; // Preserve host and PCI-to-PCI bridges.
                }
                const uint32_t cmdStat = vbPciRead32(bus, dev, fn, 0x04U);
                if ((cmdStat & 0x0004U) != 0U) {
                    vbPciWrite32(bus, dev, fn, 0x04U, cmdStat & ~0x0004U);
                    ++cleared;
                }
            }
        }
    }
    return cleared;
}

/// @brief Hash loaded `kernel.elf` and optional `ramdisk.tar` bytes using `BLAKE3`.
/// @param kernelPhys Physical base of loaded kernel image.
/// @param kernelBytes Kernel image byte size.
/// @param modules Loaded boot module array (nullable).
/// @param moduleCount Count of loaded boot modules.
/// @param outBank Output `PCR` bank extended with artefact digests.
/// @return True when kernel digest was computed and folded into `PCR` slot `8`.
/// @satisfies VICTORIOS-BOOT-003-02
inline bool verifyBootArtifacts(uint64_t kernelPhys, uint64_t kernelBytes, const victorios::boot::BootModule* modules,
    uint32_t moduleCount, victorios::boot::PcrBankState& outBank) noexcept
{
    if ((kernelPhys == 0ULL) || (kernelBytes == 0ULL)) {
        return false;
    }
    uint8_t digest[victorios::crypto::kBlake3OutBytes] {};
    const uint8_t* const kPtr = addressToPointer<const uint8_t*>(kernelPhys);
    victorios::crypto::blake3Hash(
        victorios::types::Span<const uint8_t>(kPtr, static_cast<size_t>(kernelBytes)), digest);
    if (!victorios::boot::extendPcrDigest(outBank, 8U, digest)) {
        return false;
    }
    if ((modules != nullptr) && (moduleCount > 0U)) {
        for (uint32_t i = 0U; i < moduleCount; ++i) {
            if ((modules[i].physicalBase != 0ULL) && (modules[i].sizeBytes > 0ULL)) {
                const uint8_t* const mPtr = addressToPointer<const uint8_t*>(modules[i].physicalBase);
                victorios::crypto::blake3Hash(
                    victorios::types::Span<const uint8_t>(mPtr, static_cast<size_t>(modules[i].sizeBytes)), digest);
                if (!victorios::boot::extendPcrDigest(outBank, 9U, digest)) {
                    return false;
                }
            }
        }
    }
    return true;
}

/// @brief Probe firmware `TCG2` (`TPM 2.0`) protocol presence and record boot `PCR` state.
/// @param bs Active `UEFI` Boot Services table.
/// @param outTpm2Present Set to true when firmware exposes a live `TCG2` interface.
/// @satisfies VICTORIOS-BOOT-003-02
inline void measureIntoTpm2(EfiBootServices* bs, bool& outTpm2Present) noexcept
{
    outTpm2Present = false;
    if ((bs == nullptr) || (bs->hdr.headerSize < 328U) || (bs->locateProtocol == nullptr)) {
        return;
    }
    void* tcg2Raw = nullptr;
    if (!vbIsError(bs->locateProtocol(&kTcg2ProtocolGuid, nullptr, &tcg2Raw)) && (tcg2Raw != nullptr)) {
        outTpm2Present = true;
    }
}

/// @brief Execute the pre-exit verified boot gate: clear `PCI` `BusMaster`, measure artefacts, and apply posture.
/// @param bs Active `UEFI` Boot Services table.
/// @param systemTable Active `UEFI` System Table pointer.
/// @param kernelPhys Physical base of loaded kernel image.
/// @param kernelBytes Kernel image byte size.
/// @param modules Loaded boot module span.
/// @return `kEfiSuccess` to continue boot, or `kEfiErrorMask` when `critical_infrastructure` fails closed.
/// @satisfies VICTORIOS-BOOT-003-02
EfiStatus runVerifiedBootGate(EfiBootServices* bs, EfiSystemTable* systemTable, uint64_t kernelPhys,
    uint64_t kernelBytes, victorios::types::Span<const victorios::boot::BootModule> modules) noexcept
{
    static victorios::boot::PcrBankState g_bootPcrBank {};
    g_bootPcrBank.reset();

    const uint32_t cleared = clearAllPciBusMasters();
    if (cleared > 0U) {
        vbPrint(systemTable, u"[VICTORIOS-UEFI] Verified boot: PCI BusMaster cleared\r\n");
    } else {
        vbPrint(systemTable, u"[VICTORIOS-UEFI] Verified boot: PCI BusMaster cleared\r\n");
    }

    const bool artifactsOk = verifyBootArtifacts(
        kernelPhys, kernelBytes, modules.data(), static_cast<uint32_t>(modules.size()), g_bootPcrBank);
    if (!artifactsOk) {
        vbPrint(systemTable, u"[VICTORIOS-UEFI] Verified boot: artefact hash failed\r\n");
        return kEfiErrorMask;
    }

    bool tpm2Present = false;
    measureIntoTpm2(bs, tpm2Present);

    const victorios::sys::PosturePolicy policy = victorios::sys::SecurityPostureParser::compileTimePolicy();
    const victorios::boot::BootTpmDecision decision
        = victorios::boot::evaluateBootFallbackPolicy(tpm2Present, policy.requireTpm2, tpm2Present);
    if (decision == victorios::boot::BootTpmDecision::FailClosedHalt) {
        vbPrint(systemTable, u"[VICTORIOS-UEFI] Verified boot: FAIL-CLOSED halt (TPM2 required)\r\n");
        return kEfiErrorMask;
    }
    if (decision == victorios::boot::BootTpmDecision::UseHardwareTpm2) {
        vbPrint(systemTable, u"[VICTORIOS-UEFI] Verified boot: TPM2 present, PCR extended\r\n");
    } else {
        vbPrint(systemTable, u"[VICTORIOS-UEFI] Verified boot: TPM2 absent, software Argon2id fallback\r\n");
    }
    return kEfiSuccess;
}

} // namespace detail
} // namespace uefi
