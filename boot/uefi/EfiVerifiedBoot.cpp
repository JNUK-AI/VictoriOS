#include "UefiTypes.hpp"
#include "victorios/boot/VerifiedBootPolicy.hpp"
#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/sys/SecurityPosture.hpp"

#if defined(VICTORIOS_ENABLE_IRONDUKE)
#include "ironduke/boot/RootfsHandoffWire.hpp"
#endif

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

/// @brief Clear the `PCI` `BusMaster` enable bit across all 256 `PCI` buses.
/// @satisfies VICTORIOS-BOOT-003-02
void clearAllPciBusMasters() noexcept
{
    for (uint16_t busIdx = 0U; busIdx < 256U; ++busIdx) {
        const uint8_t bus = static_cast<uint8_t>(busIdx);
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
                }
            }
        }
    }
}

#ifndef VICTORIOS_MIN_BOOT_SVN
#define VICTORIOS_MIN_BOOT_SVN 0U
#endif

/// @brief Measured `BLAKE3` digests for `kernel.elf` and `ramdisk.tar`.
/// @satisfies VICTORIOS-BOOT-003-02
struct BootArtifactDigests {
    /// @brief 32-byte `BLAKE3` digest of `kernel.elf`.
    uint8_t kernel[victorios::crypto::kBlake3OutBytes] {};
    /// @brief 32-byte `BLAKE3` digest of `ramdisk.tar` (zeroed when absent).
    uint8_t ramdisk[victorios::crypto::kBlake3OutBytes] {};
};

/// @brief Return true when a null-terminated `BootModule::name` matches `expected`.
/// @param name Module ASCII name buffer.
/// @param expected Target ASCII string literal.
/// @return True on exact match.
/// @satisfies VICTORIOS-BOOT-003-02
inline bool vbModuleNameEquals(const char* name, const char* expected) noexcept
{
    if ((name == nullptr) || (expected == nullptr)) {
        return false;
    }
    size_t i = 0U;
    while ((i < victorios::boot::kMaxModuleNameLength) && (expected[i] != '\0')) {
        if (name[i] != expected[i]) {
            return false;
        }
        ++i;
    }
    return (expected[i] == '\0') && ((i == victorios::boot::kMaxModuleNameLength) || (name[i] == '\0'));
}

/// @brief Hash loaded `kernel.elf` and boot modules, returning kernel and `ramdisk.tar` digests.
/// @param kernelPhys Physical base of loaded kernel image.
/// @param kernelBytes Kernel image byte size.
/// @param modules Loaded boot module span.
/// @param outBank Output `PCR` bank extended with artefact digests.
/// @param outDigests Output measured kernel and ramdisk digests.
/// @return True when kernel and module digests folded cleanly into `outBank`.
/// @satisfies VICTORIOS-BOOT-003-02
inline bool verifyBootArtifacts(uint64_t kernelPhys, uint64_t kernelBytes,
    victorios::types::Span<const victorios::boot::BootModule> modules, victorios::boot::PcrBankState& outBank,
    BootArtifactDigests& outDigests) noexcept
{
    if ((kernelPhys == 0ULL) || (kernelBytes == 0ULL)) {
        return false;
    }
    const uint8_t* const kPtr = addressToPointer<const uint8_t*>(kernelPhys);
    victorios::crypto::blake3Hash(
        victorios::types::Span<const uint8_t>(kPtr, static_cast<size_t>(kernelBytes)), outDigests.kernel);
    if (!victorios::boot::extendPcrDigest(outBank, 8U, outDigests.kernel)) {
        return false;
    }
    for (size_t i = 0U; i < modules.size(); ++i) {
        if ((modules[i].physicalBase == 0ULL) || (modules[i].sizeBytes == 0ULL)) {
            continue;
        }
        uint8_t modDigest[victorios::crypto::kBlake3OutBytes] {};
        const uint8_t* const mPtr = addressToPointer<const uint8_t*>(modules[i].physicalBase);
        victorios::crypto::blake3Hash(
            victorios::types::Span<const uint8_t>(mPtr, static_cast<size_t>(modules[i].sizeBytes)), modDigest);
        if (!victorios::boot::extendPcrDigest(outBank, 9U, modDigest)) {
            return false;
        }
        if (vbModuleNameEquals(modules[i].name, "ramdisk.tar")) {
            for (size_t b = 0U; b < victorios::crypto::kBlake3OutBytes; ++b) {
                outDigests.ramdisk[b] = modDigest[b];
            }
        }
    }
    return true;
}

/// @brief Packed event header matching `EFI_TCG2_EVENT_HEADER`.
/// @satisfies VICTORIOS-BOOT-003-03
struct [[gnu::packed]] EfiTcg2EventHeader {
    /// @brief Byte size of this header (`14` bytes).
    uint32_t headerSize;
    /// @brief Header structure version (`1`).
    uint16_t headerVersion;
    /// @brief Target `TPM 2.0` `PCR` index to extend.
    uint32_t pcrIndex;
    /// @brief `TCG` event type identifier (`0x0000000D`).
    uint32_t eventType;
};

static_assert(sizeof(EfiTcg2EventHeader) == 14U, "EfiTcg2EventHeader must be 14 bytes");

/// @brief Packed event buffer passed to `EFI_TCG2_PROTOCOL::HashLogExtendEvent`.
/// @satisfies VICTORIOS-BOOT-003-03
struct [[gnu::packed]] EfiTcg2Event {
    /// @brief Total event structure byte size.
    uint32_t size;
    /// @brief Packed `TCG2` event header.
    EfiTcg2EventHeader header;
    /// @brief Optional ASCII description bytes folded into the event log.
    uint8_t event[32];
};

/// @brief Subset of `EFI_TCG2_PROTOCOL` aligned to the `TCG` `EFI` Protocol specification.
/// @satisfies VICTORIOS-BOOT-003-03
struct EfiTcg2Protocol {
    /// @brief Query `TPM 2.0` protocol capabilities.
    EfiStatus(EFI_ABI* getCapability)(EfiTcg2Protocol* self, void* protocolCapability);
    /// @brief Locate firmware `TCG2` event log bounds.
    EfiStatus(EFI_ABI* getEventLog)(EfiTcg2Protocol* self, uint32_t eventLogFormat,
        EfiPhysicalAddress* eventLogLocation, EfiPhysicalAddress* eventLogLastEntry, uint8_t* eventLogTruncated);
    /// @brief Hash a physical memory range, log an event, and extend the target `PCR`.
    EfiStatus(EFI_ABI* hashLogExtendEvent)(EfiTcg2Protocol* self, uint64_t flags, EfiPhysicalAddress dataToHash,
        uint64_t dataToHashLen, EfiTcg2Event* efiTcgEvent);
    /// @brief Submit raw `TPM 2.0` command bytes.
    EfiStatus(EFI_ABI* submitCommand)(EfiTcg2Protocol* self, uint32_t inputParameterBlockSize,
        uint8_t* inputParameterBlock, uint32_t outputParameterBlockSize, uint8_t* outputParameterBlock);
    /// @brief Query active `TPM 2.0` `PCR` banks.
    EfiStatus(EFI_ABI* getActivePcrBanks)(EfiTcg2Protocol* self, uint32_t* activePcrBanks);
    /// @brief Configure active `TPM 2.0` `PCR` banks.
    EfiStatus(EFI_ABI* setActivePcrBanks)(EfiTcg2Protocol* self, uint32_t pcrBanks);
    /// @brief Query the result of the previous bank reconfiguration.
    EfiStatus(EFI_ABI* getResultOfSetActivePcrBanks)(
        EfiTcg2Protocol* self, uint32_t* operationPresent, uint32_t* response);
};

/// @brief Compile-time trusted `Ed25519` root public key placeholder (provisioned at release signing).
/// @satisfies VICTORIOS-BOOT-003-03
inline constexpr uint8_t kTrustedBootEd25519Pub[32] {};

/// @brief Open `\EFI\VICTORIOS\BOOT.MNF` on the boot volume when present.
/// @param imageHandle Loaded `BOOTX64.EFI` image handle.
/// @param bs Active `UEFI` Boot Services table.
/// @param outFile Receives the opened file handle, or `nullptr` when absent or unavailable.
/// @return True when opened cleanly or absent; false is reserved for future hard open errors.
/// @satisfies VICTORIOS-BOOT-003-03
inline bool openEspManifestFile(EfiHandle imageHandle, EfiBootServices* bs, EfiFileProtocol*& outFile) noexcept
{
    outFile = nullptr;
    if ((imageHandle == nullptr) || (bs == nullptr) || (bs->handleProtocol == nullptr)) {
        return true;
    }
    void* loadedRaw = nullptr;
    if (vbIsError(bs->handleProtocol(imageHandle, &kLoadedImageProtocolGuid, &loadedRaw)) || (loadedRaw == nullptr)) {
        return true;
    }
    auto* const loaded = static_cast<EfiLoadedImageProtocol*>(loadedRaw);
    void* fsRaw        = nullptr;
    if (vbIsError(bs->handleProtocol(loaded->deviceHandle, &kSimpleFileSystemProtocolGuid, &fsRaw))
        || (fsRaw == nullptr)) {
        return true;
    }
    EfiFileProtocol* root = nullptr;
    auto* const fs        = static_cast<EfiSimpleFileSystemProtocol*>(fsRaw);
    if (vbIsError(fs->openVolume(fs, &root)) || (root == nullptr)) {
        return true;
    }
    EfiFileProtocol* file = nullptr;
    const EfiStatus rc    = root->open(root, &file, u"\\EFI\\VICTORIOS\\BOOT.MNF", kEfiFileModeRead, 0ULL);
    (void)root->close(root);
    if (!vbIsError(rc) && (file != nullptr)) {
        outFile = file;
    }
    return true;
}

/// @brief Probe and dual-verify `\EFI\VICTORIOS\BOOT.MNF` against measured kernel and ramdisk digests.
/// @param imageHandle Loaded `BOOTX64.EFI` image handle.
/// @param bs Active `UEFI` Boot Services table.
/// @param digests Measured kernel and ramdisk digests.
/// @param outVerified Set true only when a valid manifest passed dual-signature and digest checks.
/// @return False when a manifest exists on the volume but fails size, signature, `SVN`, or digest checks.
/// @satisfies VICTORIOS-BOOT-003-03
inline bool verifyEspBootManifest(
    EfiHandle imageHandle, EfiBootServices* bs, const BootArtifactDigests& digests, bool& outVerified) noexcept
{
    outVerified           = false;
    EfiFileProtocol* file = nullptr;
    if (!openEspManifestFile(imageHandle, bs, file) || (file == nullptr)) {
        return true;
    }
    static victorios::boot::BootManifest g_manifest {};
    uint64_t fileSize = 0ULL;
    const bool sizeOk = !vbIsError(file->setPosition(file, kEfiFileEndPosition))
        && !vbIsError(file->getPosition(file, &fileSize)) && !vbIsError(file->setPosition(file, 0ULL))
        && (fileSize == sizeof(victorios::boot::BootManifest));
    uint64_t bytesRead = fileSize;
    const bool readOk  = sizeOk && !vbIsError(file->read(file, &bytesRead, &g_manifest)) && (bytesRead == fileSize);
    (void)file->close(file);
    if (!readOk) {
        return false;
    }
    static victorios::crypto::MlDsa65PublicKey g_trustedPqPub {};
    const bool sigOk = victorios::boot::verifyDualBootSignature(
        g_manifest, kTrustedBootEd25519Pub, g_trustedPqPub, VICTORIOS_MIN_BOOT_SVN);
    const bool digestOk = victorios::crypto::ctEqual(digests.kernel, g_manifest.kernelDigest, 32U)
        && victorios::crypto::ctEqual(digests.ramdisk, g_manifest.ramdiskDigest, 32U);
    if (!sigOk || !digestOk) {
        return false;
    }
    outVerified = true;
    return true;
}

/// @brief Extend one physical memory buffer into a hardware `TPM 2.0` `PCR` via `HashLogExtendEvent`.
/// @param tcg2 Active firmware `EFI_TCG2_PROTOCOL` instance.
/// @param pcrIndex Target `PCR` register index (`8` for kernel, `9` for modules).
/// @param physBase Physical base address of the measured artefact.
/// @param byteLen Exact byte length of the measured artefact.
/// @return True when firmware extended the `PCR` without error.
/// @satisfies VICTORIOS-BOOT-003-03
inline bool extendTpm2Pcr(EfiTcg2Protocol* tcg2, uint32_t pcrIndex, uint64_t physBase, uint64_t byteLen) noexcept
{
    if ((tcg2 == nullptr) || (tcg2->hashLogExtendEvent == nullptr) || (physBase == 0ULL) || (byteLen == 0ULL)) {
        return false;
    }
    EfiTcg2Event ev {};
    ev.size                 = static_cast<uint32_t>(sizeof(EfiTcg2Event));
    ev.header.headerSize    = static_cast<uint32_t>(sizeof(EfiTcg2EventHeader));
    ev.header.headerVersion = 1U;
    ev.header.pcrIndex      = pcrIndex;
    ev.header.eventType     = 0x0000000DU;
    return !vbIsError(tcg2->hashLogExtendEvent(tcg2, 0ULL, physBase, byteLen, &ev));
}

/// @brief Measure `kernel.elf` and boot modules into hardware `TPM 2.0` `PCR` banks when present.
/// @param bs Active `UEFI` Boot Services table.
/// @param kernelPhys Physical base of loaded kernel image.
/// @param kernelBytes Kernel image byte size.
/// @param modules Loaded boot module span.
/// @param outTpm2Measured Set true only when hardware `TPM 2.0` extended every artefact cleanly.
/// @satisfies VICTORIOS-BOOT-003-03
inline void measureIntoTpm2(EfiBootServices* bs, uint64_t kernelPhys, uint64_t kernelBytes,
    victorios::types::Span<const victorios::boot::BootModule> modules, bool& outTpm2Measured) noexcept
{
    outTpm2Measured = false;
    if ((bs == nullptr) || (bs->hdr.headerSize < 328U) || (bs->locateProtocol == nullptr)) {
        return;
    }
    void* tcg2Raw = nullptr;
    if (vbIsError(bs->locateProtocol(&kTcg2ProtocolGuid, nullptr, &tcg2Raw)) || (tcg2Raw == nullptr)) {
        return;
    }
    auto* const tcg2 = static_cast<EfiTcg2Protocol*>(tcg2Raw);
    if (!extendTpm2Pcr(tcg2, 8U, kernelPhys, kernelBytes)) {
        return;
    }
    for (size_t i = 0U; i < modules.size(); ++i) {
        if ((modules[i].physicalBase != 0ULL) && (modules[i].sizeBytes != 0ULL)
            && !extendTpm2Pcr(tcg2, 9U, modules[i].physicalBase, modules[i].sizeBytes)) {
            return;
        }
    }
    outTpm2Measured = true;
}

/// @brief Verify an `ironduke.boot` wire buffer and extract its `32 B` root digest.
/// @param systemTable Active `UEFI` System Table pointer.
/// @param wirePtr Physical pointer to the `4096 B` `ironduke.boot` buffer.
/// @param outDigest Output `32 B` root digest array.
/// @return True when header, padding, and trailing digest passed verification.
/// @satisfies VICTORIOS-IRONDUKE-004-04
static bool decodeIronDukeRootDigest(
    EfiSystemTable* systemTable, const uint8_t* wirePtr, uint8_t outDigest[victorios::crypto::kBlake3OutBytes]) noexcept
{
#if defined(VICTORIOS_ENABLE_IRONDUKE)
    static ironduke::boot::BootModuleWire g_idWire {};
    memcpy(g_idWire.bytes, wirePtr, sizeof(g_idWire.bytes));
    ironduke::boot::RootfsHandoffDescriptor desc {};
    if (ironduke::boot::decodeHandoff(g_idWire, desc) != ironduke::boot::HandoffStatus::Ok) {
        vbPrint(systemTable, u"[VICTORIOS-UEFI] Verified boot: FAIL-CLOSED halt (corrupt ironduke.boot)\r\n");
        return false;
    }
    memcpy(outDigest, desc.rootDigest.bytes, victorios::crypto::kBlake3OutBytes);
    return true;
#else
    uint32_t magic = 0U;
    uint32_t ver   = 0U;
    memcpy(&magic, wirePtr, sizeof(magic));
    memcpy(&ver, wirePtr + 4U, sizeof(ver));
    if ((magic != 0x4944424DU) || (ver != 1U)) {
        vbPrint(systemTable, u"[VICTORIOS-UEFI] Verified boot: FAIL-CLOSED halt (bad ironduke.boot header)\r\n");
        return false;
    }
    memcpy(outDigest, wirePtr + 64U, victorios::crypto::kBlake3OutBytes);
    return true;
#endif
}

/// @brief Extend hardware `TPM 2.0` `PCR 10` with the Iron Duke root digest when active.
/// @param bs Active `UEFI` Boot Services table.
/// @param digestPhys Physical address of the `32 B` root digest inside `ironduke.boot`.
/// @param outTpm2Measured Cleared if hardware `TPM 2.0` fails to extend `PCR 10`.
/// @satisfies VICTORIOS-IRONDUKE-004-04
static void extendIronDukeTpm2Pcr10(EfiBootServices* bs, uint64_t digestPhys, bool& outTpm2Measured) noexcept
{
    if (!outTpm2Measured || (bs == nullptr) || (bs->hdr.headerSize < 328U) || (bs->locateProtocol == nullptr)) {
        return;
    }
    void* tcg2Raw = nullptr;
    if (!vbIsError(bs->locateProtocol(&kTcg2ProtocolGuid, nullptr, &tcg2Raw)) && (tcg2Raw != nullptr)) {
        auto* const tcg2 = static_cast<EfiTcg2Protocol*>(tcg2Raw);
        if (!extendTpm2Pcr(tcg2, 10U, digestPhys, 32ULL)) {
            outTpm2Measured = false;
        }
    }
}

/// @brief Measure the optional `4096 B` `ironduke.boot` root digest into `PCR 10` before `ExitBootServices`.
/// @param systemTable Active `UEFI` System Table pointer.
/// @param bs Active `UEFI` Boot Services table.
/// @param modules Loaded boot module span.
/// @param pcrBank Mutable software `PCR` bank extended with the root digest.
/// @param outTpm2Measured Cleared if hardware `TPM 2.0` fails to extend `PCR 10`.
/// @return False when `ironduke.boot` is present but fails integrity verification.
/// @satisfies VICTORIOS-IRONDUKE-004-04
static bool measureIronDukeBootHandoff(EfiSystemTable* systemTable, EfiBootServices* bs,
    victorios::types::Span<const victorios::boot::BootModule> modules, victorios::boot::PcrBankState& pcrBank,
    bool& outTpm2Measured) noexcept
{
    for (size_t i = 0U; i < modules.size(); ++i) {
        if (!vbModuleNameEquals(modules[i].name, "ironduke.boot")) {
            continue;
        }
        if ((modules[i].physicalBase == 0ULL) || (modules[i].sizeBytes != 4096ULL)) {
            vbPrint(systemTable, u"[VICTORIOS-UEFI] Verified boot: FAIL-CLOSED halt (bad ironduke.boot size)\r\n");
            return false;
        }
        const uint8_t* const wirePtr = addressToPointer<const uint8_t*>(modules[i].physicalBase);
        uint8_t rootDigest[victorios::crypto::kBlake3OutBytes] {};
        if (!decodeIronDukeRootDigest(systemTable, wirePtr, rootDigest)
            || !victorios::boot::extendPcrDigest(pcrBank, 10U, rootDigest)) {
            return false;
        }
        extendIronDukeTpm2Pcr10(bs, modules[i].physicalBase + 64ULL, outTpm2Measured);
        vbPrint(systemTable, u"[VICTORIOS-UEFI] Verified boot: Iron Duke root digest measured (PCR 10)\r\n");
        return true;
    }
    return true;
}

/// @brief Execute the pre-exit verified boot gate: clear `PCI` `BusMaster`, measure artefacts, and apply posture.
/// @param imageHandle Loaded `BOOTX64.EFI` image handle.
/// @param systemTable Active `UEFI` System Table pointer.
/// @param kernelPhys Physical base of loaded kernel image.
/// @param kernelBytes Kernel image byte size.
/// @param modules Loaded boot module span.
/// @return `kEfiSuccess` to continue boot, or `kEfiErrorMask` when verification fails closed.
/// @satisfies VICTORIOS-BOOT-003-03
EfiStatus runVerifiedBootGate(EfiHandle imageHandle, EfiSystemTable* systemTable, uint64_t kernelPhys,
    uint64_t kernelBytes, victorios::types::Span<const victorios::boot::BootModule> modules) noexcept
{
    EfiBootServices* const bs = (systemTable != nullptr) ? systemTable->bootServices : nullptr;
    static victorios::boot::PcrBankState g_bootPcrBank {};
    g_bootPcrBank.reset();

    clearAllPciBusMasters();
    vbPrint(systemTable, u"[VICTORIOS-UEFI] Verified boot: PCI BusMaster cleared\r\n");

    BootArtifactDigests digests {};
    if (!verifyBootArtifacts(kernelPhys, kernelBytes, modules, g_bootPcrBank, digests)) {
        vbPrint(systemTable, u"[VICTORIOS-UEFI] Verified boot: artefact hash failed\r\n");
        return kEfiErrorMask;
    }

    bool manifestVerified = false;
    if (!verifyEspBootManifest(imageHandle, bs, digests, manifestVerified)) {
        vbPrint(systemTable, u"[VICTORIOS-UEFI] Verified boot: FAIL-CLOSED halt (manifest invalid)\r\n");
        return kEfiErrorMask;
    }

    bool tpm2Measured = false;
    measureIntoTpm2(bs, kernelPhys, kernelBytes, modules, tpm2Measured);
    if (!measureIronDukeBootHandoff(systemTable, bs, modules, g_bootPcrBank, tpm2Measured)) {
        return kEfiErrorMask;
    }

    const victorios::sys::PosturePolicy policy      = victorios::sys::SecurityPostureParser::compileTimePolicy();
    const bool requireManifest                      = policy.requireSignedExec || policy.requireTpm2;
    const victorios::boot::BootTpmDecision decision = victorios::boot::evaluateBootFallbackPolicy(
        tpm2Measured, policy.requireTpm2, manifestVerified, requireManifest);
    if (decision == victorios::boot::BootTpmDecision::FailClosedHalt) {
        vbPrint(systemTable, u"[VICTORIOS-UEFI] Verified boot: FAIL-CLOSED halt (policy requirement unmet)\r\n");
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
