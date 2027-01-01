#include "SyscallStubs.hpp"
#include "storage/intel/c610_ahci/C610AhciDriver.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/crypto/KdfHmacArgon2.hpp"
#include "victorios/fs/BlkCryptoVolume.hpp"
#include "victorios/fs/TarArchive.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/sys/SecurityPosture.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Alias for the `C610` `AHCI` `SATA` block controller driver type.
using AhciController = storage::intel::c610_ahci::C610AhciDriver<victorios::hal::VolatileMmio>;

/// @brief Authenticated sector ceiling covered by the in-memory Merkle tag table (`4 MB`).
inline constexpr uint64_t kMaxAuthenticatedSectors = 8192ULL;

/// @brief Trivial freestanding storage for active block volume keys avoiding `__cxa_atexit`.
/// @satisfies VICTORIOS-BLK-002-02
struct BlkActiveKeyStore {
    /// @brief Primary `AES`-256 data-encryption key bytes.
    uint8_t dataKey[32] {};
    /// @brief Secondary `AES`-256 tweak-encryption key bytes.
    uint8_t tweakKey[32] {};
    /// @brief Keyed `BLAKE3` sector authentication key bytes.
    uint8_t merkleKey[32] {};
    /// @brief Per-sector keyed `BLAKE3` tags for authenticated `XTS-AES-256` storage I/O.
    uint8_t sectorMerkleTags[kMaxAuthenticatedSectors][victorios::fs::kBlkMerkleTagBytes] {};
    /// @brief Bitmask recording which sectors hold a valid written Merkle tag.
    uint8_t sectorTagValid[kMaxAuthenticatedSectors / 8U] {};
    /// @brief True while unsealed volume key material resides in memory.
    bool active { false };
};

/// @brief Return the singleton active block volume key store owned by `blk.elf`.
/// @return Mutable reference to the process-wide `BlkActiveKeyStore`.
/// @satisfies VICTORIOS-BLK-002-02
static BlkActiveKeyStore& activeVolumeKeyStore() noexcept
{
    static BlkActiveKeyStore store {};
    return store;
}

/// @brief Unseal the block volume key under active posture policy (`TPM 2.0` or fallback).
/// @return True when key sealing succeeded or unencrypted legacy mode is allowed.
/// @satisfies VICTORIOS-BLK-002-02
static bool unsealBlkVolumeKey() noexcept
{
    const victorios::sys::PosturePolicy policy = victorios::sys::SecurityPostureParser::compileTimePolicy();
    if (!policy.requireSignedExec && !policy.requireTpm2) {
        return true;
    }
    uint8_t seed[32] {};
    if (victorios::user::sysGetEntropy(seed, sizeof(seed)) < 0LL) {
        return false;
    }
    uint8_t k1[32] {};
    uint8_t k2[32] {};
    uint8_t mk[32] {};
    static constexpr uint8_t kK1Label[10] { 'b', 'l', 'k', '-', 'x', 't', 's', '-', 'k', '1' };
    static constexpr uint8_t kK2Label[10] { 'b', 'l', 'k', '-', 'x', 't', 's', '-', 'k', '2' };
    static constexpr uint8_t kMkLabel[10] { 'b', 'l', 'k', '-', 'm', 'e', 'r', 'k', 'l', 'e' };
    const victorios::types::Span<const uint8_t> prk(seed, sizeof(seed));
    const bool derived
        = victorios::crypto::hkdfExpand(prk, victorios::types::Span<const uint8_t>(kK1Label, sizeof(kK1Label)), k1)
        && victorios::crypto::hkdfExpand(prk, victorios::types::Span<const uint8_t>(kK2Label, sizeof(kK2Label)), k2)
        && victorios::crypto::hkdfExpand(prk, victorios::types::Span<const uint8_t>(kMkLabel, sizeof(kMkLabel)), mk);
    victorios::mm::zeroizeBytes(seed, sizeof(seed));
    victorios::fs::VolumeKeySlot slot;
    const bool loaded = derived && slot.load(k1, k2, mk);
    if (loaded) {
        BlkActiveKeyStore& store = activeVolumeKeyStore();
        for (size_t i = 0U; i < 32U; ++i) {
            store.dataKey[i]   = slot.dataKey[i];
            store.tweakKey[i]  = slot.tweakKey[i];
            store.merkleKey[i] = slot.merkleKey[i];
        }
        store.active = true;
    }
    victorios::fs::zeroiseVolumeKey(slot);
    victorios::mm::zeroizeBytes(k1, sizeof(k1));
    victorios::mm::zeroizeBytes(k2, sizeof(k2));
    victorios::mm::zeroizeBytes(mk, sizeof(mk));
    return loaded;
}

/// @brief Wipe all active block volume key material before server shutdown or exit.
/// @satisfies VICTORIOS-BLK-002-02
static void wipeActiveVolumeKeys() noexcept
{
    BlkActiveKeyStore& store = activeVolumeKeyStore();
    victorios::mm::zeroizeBytes(store.dataKey, sizeof(store.dataKey));
    victorios::mm::zeroizeBytes(store.tweakKey, sizeof(store.tweakKey));
    victorios::mm::zeroizeBytes(store.merkleKey, sizeof(store.merkleKey));
    store.active = false;
}

/// @brief Maximum concurrent `AHCI` controller port slots owned by `blk.elf`.
/// @satisfies VICTORIOS-IRONDUKE-002-02
inline constexpr size_t kMaxBlkAhciSlots = 3U;

/// @brief Paired `AHCI` driver slot tracking its bound hardware port index.
/// @satisfies VICTORIOS-IRONDUKE-002-02
struct BlkAhciSlot {
    /// @brief Underlying `C610` `AHCI` driver instance.
    AhciController driver {};
    /// @brief Bound `SATA` port index when `driver` is initialised.
    uint8_t portIndex { 0U };

    /// @brief Attempt to initialise this slot on `port` using the slot's `DMA` slice.
    /// @param apertureLen Mapped `AHCI` `ABAR` byte length.
    /// @param slotIdx Zero-based slot index selecting the `DMA` slice.
    /// @param port Candidate `SATA` port index.
    /// @return True when initialisation succeeded cleanly.
    bool tryInit(uint32_t apertureLen, size_t slotIdx, uint8_t port) noexcept
    {
        constexpr uint64_t kSlotDmaBytes = static_cast<uint64_t>(victorios::hal::kAhciDmaPages) * 4096ULL;
        const int64_t dmaPhysBase        = victorios::user::sysQueryFramePhys(4U);

        uint8_t* const dmaVirtBase = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(victorios::ipc::kBlkDmaAddr));
        const uint64_t offset      = static_cast<uint64_t>(slotIdx) * kSlotDmaBytes;
        if (driver.initialize(static_cast<uintptr_t>(victorios::ipc::kBlkMmioAddr), apertureLen, dmaVirtBase + offset,
                static_cast<uint64_t>(dmaPhysBase) + offset, port)
            != storage::intel::c610_ahci::AhciStatus::Ok) {
            return false;
        }
        portIndex = port;
        return true;
    }

    /// @brief Scan `[startPort, maxPorts)` for the first unbound `SATA` port and initialise it.
    /// @param apertureLen Mapped `AHCI` `ABAR` byte length.
    /// @param slotIdx Zero-based slot index selecting the `DMA` slice.
    /// @param startPort First candidate `SATA` port index.
    /// @param maxPorts Exclusive upper bound of candidate `SATA` ports.
    /// @param boundMask Bitmask of already-bound `SATA` ports.
    /// @return True when a port initialised cleanly inside this slot.
    bool tryScanRange(
        uint32_t apertureLen, size_t slotIdx, uint8_t startPort, uint8_t maxPorts, uint32_t boundMask) noexcept
    {
        for (uint8_t port = startPort; port < maxPorts; ++port) {
            const uint32_t portBit = 1U << static_cast<uint32_t>(port);
            if (((port < 32U) && ((boundMask & portBit) != 0U)) || ((slotIdx == 0U) && (port == 1U))) {
                continue;
            }
            if (tryInit(apertureLen, slotIdx, port)) {
                return true;
            }
        }
        return false;
    }
};

/// @brief Return the fixed array of `AHCI` port slots owned by `blk.elf`.
/// @return Mutable pointer to the `kMaxBlkAhciSlots` driver slots.
/// @satisfies VICTORIOS-IRONDUKE-002-02
static BlkAhciSlot* ahciSlots() noexcept
{
    static BlkAhciSlot slots[kMaxBlkAhciSlots];
    return slots;
}

/// @brief Return the primary `AHCI` block device driver owned by `blk.elf`.
/// @return Mutable reference to the primary block driver instance.
/// @satisfies VICTORIOS-SRV-BLK-001-01
static AhciController& ahciDriver() noexcept
{
    return ahciSlots()[0].driver;
}

/// @brief Initialise one `BlkAhciSlot` on the first unbound active `SATA` port.
/// @param slot Target `AHCI` slot receiving the driver and port index.
/// @param apertureLen Mapped `AHCI` `ABAR` byte length.
/// @param slotIdx Zero-based slot index selecting the `DMA` buffer slice.
/// @param boundMask Bitmask of `SATA` ports already bound to earlier slots.
/// @return True when a port initialised cleanly inside `slot`.
/// @satisfies VICTORIOS-IRONDUKE-002-02
static bool initAhciSlotScan(BlkAhciSlot& slot, uint32_t apertureLen, size_t slotIdx, uint32_t boundMask) noexcept
{
    const uint8_t maxPorts = storage::intel::c610_ahci::maxPortsForAperture(apertureLen);
    if ((slotIdx == 0U) && (maxPorts > 1U) && ((boundMask & 2U) == 0U) && slot.tryInit(apertureLen, slotIdx, 1U)) {
        return true;
    }
    const uint8_t firstStart = (slotIdx > 0U) ? static_cast<uint8_t>(2U) : static_cast<uint8_t>(0U);
    if (slot.tryScanRange(apertureLen, slotIdx, firstStart, maxPorts, boundMask)) {
        return true;
    }
    return (firstStart > 0U) && slot.tryScanRange(apertureLen, slotIdx, 0U, maxPorts, boundMask);
}

/// @brief Map `AHCI` `MMIO` and `DMA` regions and initialise primary and optional secondary ports.
/// @return True when the primary `AHCI` controller initialised cleanly.
/// @satisfies VICTORIOS-SRV-BLK-001-01
static bool initializeAhciController() noexcept
{
    const int64_t dmaPhys = victorios::user::sysQueryFramePhys(4U);
    if (dmaPhys <= 0LL)
        return false;
    if ((victorios::user::sysMapFrame(3U, victorios::ipc::kBlkMmioAddr, true) != 0LL)
        || (victorios::user::sysMapFrame(4U, victorios::ipc::kBlkDmaAddr, true) != 0LL)) {
        return false;
    }
    const int64_t mmioSize = victorios::user::sysQueryFrameSize(3U);
    const uint32_t apertureLen
        = (mmioSize > 0LL) ? static_cast<uint32_t>(mmioSize) : storage::intel::c610_ahci::kStdAbarBytes;
    BlkAhciSlot* const slots = ahciSlots();
    uint32_t boundMask       = 0U;
    if (!initAhciSlotScan(slots[0], apertureLen, 0U, boundMask)) {
        return false;
    }
    boundMask |= (1U << static_cast<uint32_t>(slots[0].portIndex));
    constexpr uint64_t kSlotDmaBytes = static_cast<uint64_t>(victorios::hal::kAhciDmaPages) * 4096ULL;
    const int64_t dmaSpan            = victorios::user::sysQueryFrameSize(4U);
    for (size_t slotIdx = 1U; slotIdx < kMaxBlkAhciSlots; ++slotIdx) {
        if (dmaSpan < static_cast<int64_t>((slotIdx + 1U) * kSlotDmaBytes)) {
            break;
        }
        if (initAhciSlotScan(slots[slotIdx], apertureLen, slotIdx, boundMask) && (slots[slotIdx].portIndex < 32U)) {
            boundMask |= (1U << static_cast<uint32_t>(slots[slotIdx].portIndex));
        }
    }
    static const char kBlkOk[] = "[VICTORIOS] Blk AHCI: OK\n";
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
    (void)victorios::user::sysWriteDebug(kBlkOk, sizeof(kBlkOk) - 1U);
    static const char kC610Ok[] = "[VICTORIOS] Blk c610_ahci: OK\n";
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort debug log notification
    (void)victorios::user::sysWriteDebug(kC610Ok, sizeof(kC610Ok) - 1U);
    return true;
}

/// @brief Return true when sector `lba` has a valid recorded authentication tag.
/// @param lba Sector logical block address strictly below `kMaxAuthenticatedSectors`.
/// @return True when written and tagged.
/// @satisfies VICTORIOS-BLK-002-02
static bool isSectorTagValid(uint64_t lba) noexcept
{
    const BlkActiveKeyStore& store = activeVolumeKeyStore();
    return (static_cast<unsigned int>(store.sectorTagValid[lba >> 3U]) & (1U << (lba & 7U))) != 0U;
}

/// @brief Mark sector `lba` as holding a valid recorded authentication tag.
/// @param lba Sector logical block address strictly below `kMaxAuthenticatedSectors`.
/// @satisfies VICTORIOS-BLK-002-02
static void setSectorTagValid(uint64_t lba) noexcept
{
    BlkActiveKeyStore& store = activeVolumeKeyStore();
    store.sectorTagValid[lba >> 3U]
        = static_cast<uint8_t>(static_cast<unsigned int>(store.sectorTagValid[lba >> 3U]) | (1U << (lba & 7U)));
}

/// @brief Execute authenticated `XTS-AES-256` sector read or write transfers.
/// @param ahci Initialised `AHCI` controller instance.
/// @param blkBuf Shared `IPC` page carrying plaintext bytes.
/// @param lba Starting logical block address.
/// @param count Number of 512-byte sectors requested.
/// @param isWrite True to encrypt-then-tag before writing; false to verify-then-decrypt after reading.
/// @return Transferred sector count on success, or negative error code cast to `uint64_t`.
/// @satisfies VICTORIOS-BLK-002-02
static uint64_t transferEncryptedSectors(
    AhciController& ahci, victorios::ipc::SharedIpcBuffer& blkBuf, uint64_t lba, uint32_t count, bool isWrite) noexcept
{
    if ((lba > kMaxAuthenticatedSectors) || (count > (kMaxAuthenticatedSectors - lba))) {
        return static_cast<uint64_t>(victorios::abi::kErrIo);
    }
    BlkActiveKeyStore& store = activeVolumeKeyStore();
    victorios::fs::VolumeKeySlot slot;
    if (!slot.load(store.dataKey, store.tweakKey, store.merkleKey)) {
        return static_cast<uint64_t>(victorios::abi::kErrIo);
    }
    uint8_t cipher[victorios::fs::kBlkCryptoSectorBytes] {};
    uint8_t tag[victorios::fs::kBlkMerkleTagBytes] {};
    for (uint32_t s = 0U; s < count; ++s) {
        const uint64_t curLba = lba + static_cast<uint64_t>(s);
        uint8_t* const plain  = blkBuf.data + (static_cast<size_t>(s) * victorios::fs::kBlkCryptoSectorBytes);
        if (isWrite) {
            if (!victorios::fs::xtsEncryptAndTagSector(slot, curLba, plain, cipher, tag)
                || (ahci.writeSectors(curLba, 1U, victorios::types::Span<const uint8_t>(cipher, sizeof(cipher)))
                    != storage::intel::c610_ahci::AhciStatus::Ok)) {
                victorios::mm::zeroizeBytes(cipher, sizeof(cipher));
                victorios::mm::zeroizeBytes(tag, sizeof(tag));
                return static_cast<uint64_t>(victorios::abi::kErrIo);
            }
            for (size_t i = 0U; i < sizeof(tag); ++i) {
                store.sectorMerkleTags[curLba][i] = tag[i];
            }
            setSectorTagValid(curLba);
            continue;
        }
        if (!isSectorTagValid(curLba)
            || (ahci.readSectors(curLba, 1U, victorios::types::Span<uint8_t>(cipher, sizeof(cipher)))
                != storage::intel::c610_ahci::AhciStatus::Ok)
            || !victorios::fs::xtsVerifyAndDecryptSector(slot, curLba, cipher, store.sectorMerkleTags[curLba], plain)) {
            victorios::mm::zeroizeBytes(blkBuf.data, static_cast<size_t>(count) * victorios::fs::kBlkCryptoSectorBytes);
            victorios::mm::zeroizeBytes(cipher, sizeof(cipher));
            return static_cast<uint64_t>(victorios::abi::kErrIo);
        }
    }
    victorios::mm::zeroizeBytes(cipher, sizeof(cipher));
    victorios::mm::zeroizeBytes(tag, sizeof(tag));
    return static_cast<uint64_t>(count);
}

/// @brief Select the isolated shared `IPC` buffer for an authenticated caller badge.
/// @param badge Immutable kernel-stamped endpoint badge on the request.
/// @param vfsBuf Shared `8192 B` buffer mapped for `vfs.elf`.
/// @param ironDukeBuf Optional shared `8192 B` buffer mapped for `ironduke.elf`.
/// @param outIsIronDuke Receives true when the caller is `ironduke.elf`.
/// @return Caller buffer pointer, or `nullptr` when the badge is unauthorised or unmapped.
/// @satisfies VICTORIOS-IRONDUKE-002-02
static victorios::ipc::SharedIpcBuffer* selectCallerBlkContext(uint64_t badge, victorios::ipc::SharedIpcBuffer& vfsBuf,
    victorios::ipc::SharedIpcBuffer* ironDukeBuf, bool& outIsIronDuke) noexcept
{
    if (badge == victorios::ipc::kBlkClientIronDukeBadge) {
        outIsIronDuke = true;
        return ironDukeBuf;
    }
    if ((badge == victorios::ipc::kBlkClientVfsBadge) || (badge == 0ULL)) {
        outIsIronDuke = false;
        return &vfsBuf;
    }
    outIsIronDuke = false;
    return nullptr;
}

/// @brief Select the target initialised `AHCI` port slot for a caller request.
/// @param portSelector Zero for caller default, or `portIndex + 1` for an explicit `AHCI` port.
/// @param isIronDuke True when the request originates from `ironduke.elf`.
/// @return Matching initialised `BlkAhciSlot*`, or `nullptr` when unavailable.
/// @satisfies VICTORIOS-IRONDUKE-002-02
static BlkAhciSlot* selectTargetAhciPort(uint64_t portSelector, bool isIronDuke) noexcept
{
    BlkAhciSlot* const slots = ahciSlots();
    if (portSelector == 0ULL) {
        if (isIronDuke && slots[1].driver.isInitialized()) {
            return &slots[1];
        }
        return slots[0].driver.isInitialized() ? &slots[0] : nullptr;
    }
    const uint64_t want = portSelector - 1ULL;
    for (size_t i = 0U; i < kMaxBlkAhciSlots; ++i) {
        if (slots[i].driver.isInitialized() && (static_cast<uint64_t>(slots[i].portIndex) == want)) {
            return &slots[i];
        }
    }
    return nullptr;
}

/// @brief Caller-scoped block transfer parameters keeping `handleSectorTransfer` compact.
/// @satisfies VICTORIOS-IRONDUKE-002-02
struct BlkTransferCtx {
    /// @brief Target initialised `AHCI` port driver.
    AhciController* ahci { nullptr };
    /// @brief Caller-isolated shared `IPC` buffer.
    victorios::ipc::SharedIpcBuffer* buf { nullptr };
    /// @brief True to bypass `BlkCryptoVolume` for raw Iron Duke sectors.
    bool bypassCrypto { false };
    /// @brief True for write transfers; false for reads.
    bool isWrite { false };
};

/// @brief Execute a bounded sector read or write transfer against the selected `AHCI` port.
/// @param ctx Validated transfer context containing driver, buffer, and direction flags.
/// @param lba Starting logical block address.
/// @param count Number of 512-byte sectors requested.
/// @return Transferred sector count on success, or a negative error code cast to `uint64_t`.
/// @satisfies VICTORIOS-SRV-BLK-001-01
static uint64_t handleSectorTransfer(const BlkTransferCtx& ctx, uint64_t lba, uint32_t count) noexcept
{
    constexpr uint32_t kMaxIpcSectors
        = static_cast<uint32_t>(victorios::ipc::kIpcDataMax / victorios::hal::kAhciSectorSize);
    if ((ctx.ahci == nullptr) || (ctx.buf == nullptr) || !ctx.ahci->isInitialized())
        return static_cast<uint64_t>(victorios::abi::kErrNoDev);
    if ((count == 0U) || (count > kMaxIpcSectors))
        return static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
    if (!ctx.bypassCrypto && activeVolumeKeyStore().active) {
        return transferEncryptedSectors(*ctx.ahci, *ctx.buf, lba, count, ctx.isWrite);
    }

    const size_t bytes                             = static_cast<size_t>(count) * victorios::hal::kAhciSectorSize;
    const storage::intel::c610_ahci::AhciStatus st = ctx.isWrite
        ? ctx.ahci->writeSectors(lba, count, victorios::types::Span<const uint8_t>(ctx.buf->data, bytes))
        : ctx.ahci->readSectors(lba, count, victorios::types::Span<uint8_t>(ctx.buf->data, bytes));
    return (st == storage::intel::c610_ahci::AhciStatus::Ok) ? static_cast<uint64_t>(count)
                                                             : static_cast<uint64_t>(victorios::abi::kErrIo);
}

/// @brief Flush every initialised `AHCI` port owned by `blk.elf`.
/// @satisfies VICTORIOS-IRONDUKE-002-02
static void flushAllAhciPorts() noexcept
{
    BlkAhciSlot* const slots = ahciSlots();
    for (size_t i = 0U; i < kMaxBlkAhciSlots; ++i) {
        if (slots[i].driver.isInitialized()) {
            (void)slots[i].driver.flush();
        }
    }
}

/// @brief Populate a `BlkOp::Info` reply for an optional `AHCI` port slot.
/// @param slot Matching `BlkAhciSlot` or `nullptr` when unavailable.
/// @param rep Outgoing reply message populated in place.
/// @satisfies VICTORIOS-IRONDUKE-002-02
static void fillBlkInfoReply(const BlkAhciSlot* slot, victorios::ipc::IpcMessage& rep) noexcept
{
    if (slot == nullptr) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoDev);
        return;
    }
    rep.regs[0] = 0ULL;
    rep.regs[1] = slot->driver.sectorCount();
    rep.regs[2] = victorios::hal::kAhciSectorSize;
    rep.regs[3] = static_cast<uint64_t>(slot->portIndex);
}

/// @brief Execute a `BlkOp::Flush` request on `slot` and encode its reply status.
/// @param slot Matching `BlkAhciSlot` or `nullptr` when unavailable.
/// @return Zero on success, or negative errno cast to `uint64_t`.
/// @satisfies VICTORIOS-IRONDUKE-002-02
static uint64_t executeBlkFlush(const BlkAhciSlot* slot) noexcept
{
    if (slot == nullptr) {
        return static_cast<uint64_t>(victorios::abi::kErrNoDev);
    }
    return (slot->driver.flush() == storage::intel::c610_ahci::AhciStatus::Ok)
        ? 0ULL
        : static_cast<uint64_t>(victorios::abi::kErrIo);
}

/// @brief Dispatch one block storage `IPC` request and construct its reply.
/// @param vfsBuf Shared `IPC` page between `vfs.elf` and `blk.elf`.
/// @param ironDukeBuf Optional shared `IPC` page between `ironduke.elf` and `blk.elf`.
/// @param req Incoming `IPC` request message.
/// @return Reply message to return to the caller.
/// @satisfies VICTORIOS-SRV-BLK-001-01
static victorios::ipc::IpcMessage dispatchBlkRequest(victorios::ipc::SharedIpcBuffer& vfsBuf,
    victorios::ipc::SharedIpcBuffer* ironDukeBuf, const victorios::ipc::IpcMessage& req) noexcept
{
    using victorios::ipc::BlkOp;

    victorios::ipc::IpcMessage rep {};
    rep.label       = req.label;
    bool isIronDuke = false;
    victorios::ipc::SharedIpcBuffer* const callerBuf
        = selectCallerBlkContext(req.badge, vfsBuf, ironDukeBuf, isIronDuke);
    if (callerBuf == nullptr) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return rep;
    }
    const BlkOp op          = static_cast<BlkOp>(req.label);
    const uint64_t pSel     = ((op == BlkOp::Info) || (op == BlkOp::Flush)) ? req.regs[0] : req.regs[2];
    BlkAhciSlot* const slot = selectTargetAhciPort(pSel, isIronDuke);
    AhciController* driver  = (slot != nullptr) ? &slot->driver : nullptr;

    switch (op) {
    case BlkOp::Info:
        fillBlkInfoReply(slot, rep);
        break;
    case BlkOp::ReadSectors:
        rep.regs[0] = handleSectorTransfer(
            BlkTransferCtx { driver, callerBuf, isIronDuke, false }, req.regs[0], static_cast<uint32_t>(req.regs[1]));
        break;
    case BlkOp::WriteSectors:
        rep.regs[0] = handleSectorTransfer(
            BlkTransferCtx { driver, callerBuf, isIronDuke, true }, req.regs[0], static_cast<uint32_t>(req.regs[1]));
        break;
    case BlkOp::Flush:
        rep.regs[0] = executeBlkFlush(slot);
        break;
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case BlkOp::Shutdown:
        wipeActiveVolumeKeys();
        flushAllAhciPorts();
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

/// @brief Fault-injection and standby promotion state tracked by `blk.elf`.
/// @satisfies VICTORIOS-REDUND-006-05
struct BlkServerState {
    /// @brief Fault-injection stall mode (`0` none, `1` idle stall, `2` in-flight stall).
    uint8_t faultStallMode { 0U };
    /// @brief True once this replica promoted from Hot-Standby after `-EINTR`.
    bool promotedFromStandby { false };
    /// @brief True once the one-shot stall fault injection triggered.
    bool stallTriggered { false };
    /// @brief True once the initial `AHCI` probe ran for the active replica.
    bool ahciProbeAttempted { false };
};

/// @brief Emit a soft-fail diagnostic marker when `AHCI` storage is unavailable.
/// @satisfies VICTORIOS-SRV-BLK-001-01
static void logBlkAhciUnavailable() noexcept
{
    static const char kUnavailable[] = "[VICTORIOS] Blk AHCI: unavailable\n";
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort boot marker log
    (void)victorios::user::sysWriteDebug(kUnavailable, sizeof(kUnavailable) - 1U);
}

/// @brief Return true when `buf` contains the null-terminated ASCII token `needle`.
/// @param buf Source buffer pointer.
/// @param len Valid byte length of `buf`.
/// @param needle Null-terminated ASCII literal to match.
/// @return True when `needle` appears within `[0, len)`.
/// @satisfies VICTORIOS-REDUND-006-05
static bool blkBufferContainsLiteral(const uint8_t* buf, size_t len, const char* needle) noexcept
{
    size_t nlen = 0U;
    while (needle[nlen] != '\0') {
        ++nlen;
    }
    if ((buf == nullptr) || (nlen == 0U) || (len < nlen)) {
        return false;
    }
    for (size_t i = 0U; i <= len - nlen; ++i) {
        size_t j = 0U;
        while ((j < nlen) && (static_cast<char>(buf[i + j]) == needle[j])) {
            ++j;
        }
        if (j == nlen) {
            return true;
        }
    }
    return false;
}

/// @brief Parse optional `blk_idle_stall` or `blk_inflight_stall` mode from `ramdisk.tar` and drop slot `5`.
/// @return Stall mode (`0` none, `1` idle stall, `2` in-flight stall).
/// @satisfies VICTORIOS-REDUND-006-05
static uint8_t parseBlkStallMode() noexcept
{
    const int64_t bytes = victorios::user::sysQueryFrameSize(5U);
    uint8_t mode        = 0U;
    if ((bytes > 0LL) && (victorios::user::sysMapFrame(5U, victorios::ipc::kDrvRamdiskAddr, false) == 0LL)) {
        const uint8_t* const tarPtr
            = __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(victorios::ipc::kDrvRamdiskAddr));
        victorios::fs::TarEntryView entry {};
        const victorios::types::Span<const uint8_t> tarSpan(tarPtr, static_cast<size_t>(bytes));
        if (victorios::fs::TarArchive::findEntry(tarSpan, "etc/edac_fault_inject", entry)) {
            if (blkBufferContainsLiteral(entry.data.data(), entry.data.size(), "blk_inflight_stall")) {
                mode = 2U;
            } else if (blkBufferContainsLiteral(entry.data.data(), entry.data.size(), "blk_idle_stall")) {
                mode = 1U;
            } else {
                mode = 0U;
            }
        }
    }
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - drop read-only ramdisk cap after parsing
    (void)victorios::user::sysCapRevoke(5U);
    return mode;
}

/// @brief Refresh the kernel redundancy heartbeat and return the recommended idle receive timeout.
/// @return Receive timeout in scheduler ticks, or `0` when unmanaged.
/// @satisfies VICTORIOS-REDUND-006-05
static uint64_t refreshBlkHeartbeat() noexcept
{
    const int64_t wakeTicks = victorios::user::sysRedundancyHeartbeat();
    return wakeTicks > 0LL ? static_cast<uint64_t>(wakeTicks) : 0ULL;
}

/// @brief Reply to the previous caller and wait for the next `blk.elf` request with optional timeout.
/// @param hasPendingReply True when `pendingRep` holds a valid reply.
/// @param pendingRep Previous reply message.
/// @param req Output next incoming request message.
/// @param timeoutTicks Idle receive deadline in ticks (`0` blocks indefinitely).
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-006-05
static int64_t replyAndReceiveBlk(bool hasPendingReply, const victorios::ipc::IpcMessage& pendingRep,
    victorios::ipc::IpcMessage& req, uint64_t timeoutTicks) noexcept
{
    if (!hasPendingReply) {
        return victorios::user::sysIpcReceiveTimeout(1U, &req, timeoutTicks);
    }
    if (timeoutTicks == 0ULL) {
        return victorios::user::sysIpcReplyRecvFast(1U, &pendingRep, &req);
    }
    if (victorios::user::sysIpcReply(&pendingRep) != 0LL) {
        return victorios::abi::kErrIo;
    }
    return victorios::user::sysIpcReceiveTimeout(1U, &req, timeoutTicks);
}

/// @brief Return true when the incoming block request arms a one-shot watchdog stall.
/// @param state Active block server state.
/// @param req Incoming block request message.
/// @return True once on `BlkOp::WriteSectors` when stall injection is armed.
/// @satisfies VICTORIOS-REDUND-006-05
static bool shouldTriggerBlkStall(const BlkServerState& state, const victorios::ipc::IpcMessage& req) noexcept
{
    return (state.faultStallMode != 0U) && !state.promotedFromStandby && !state.stallTriggered
        && (static_cast<victorios::ipc::BlkOp>(req.label) == victorios::ipc::BlkOp::WriteSectors);
}

/// @brief Spin indefinitely to simulate a wedged Primary `blk.elf` replica.
/// @satisfies VICTORIOS-REDUND-006-05
[[noreturn]] static void spinForeverForBlkStall() noexcept
{
    for (;;) {
        asm volatile("pause");
    }
}

/// @brief Initialise `AHCI` once hardware capabilities appear after promotion, exiting on failure.
/// @param state Block server fault-injection and promotion state.
/// @satisfies VICTORIOS-REDUND-006-05
static void ensurePromotedAhciReady(BlkServerState& state) noexcept
{
    if (ahciDriver().isInitialized() || state.ahciProbeAttempted || (victorios::user::sysQueryFramePhys(4U) <= 0LL)) {
        return;
    }
    state.promotedFromStandby = true;
    state.ahciProbeAttempted  = true;
    if (!initializeAhciController()) {
        logBlkAhciUnavailable();
    }
}

/// @brief Execute the `blk.elf` IPC loop with hybrid heartbeat refresh and promotion handling.
/// @param vfsBuf Mapped shared `IPC` buffer between `vfs.elf` and `blk.elf`.
/// @param ironDukeBuf Optional mapped shared `IPC` buffer between `ironduke.elf` and `blk.elf`.
/// @param state Block server fault-injection and promotion state.
/// @satisfies VICTORIOS-REDUND-006-05
[[noreturn]] static void runBlkLoop(victorios::ipc::SharedIpcBuffer& vfsBuf,
    victorios::ipc::SharedIpcBuffer* ironDukeBuf, BlkServerState& state) noexcept
{
    uint64_t idleTimeoutTicks = refreshBlkHeartbeat();
    bool hasPendingReply      = false;
    victorios::ipc::IpcMessage pendingRep {};
    for (;;) {
        victorios::ipc::IpcMessage req {};
        const int64_t rc = replyAndReceiveBlk(hasPendingReply, pendingRep, req, idleTimeoutTicks);
        if ((rc == victorios::abi::kErrTimedOut) || (rc == victorios::abi::kErrIntr)) {
            hasPendingReply = false;
            if (rc == victorios::abi::kErrIntr) {
                idleTimeoutTicks          = refreshBlkHeartbeat();
                state.promotedFromStandby = true;
                state.ahciProbeAttempted  = false;
            }
            ensurePromotedAhciReady(state);
            idleTimeoutTicks = refreshBlkHeartbeat();
            continue;
        }
        if (rc != 0LL) {
            victorios::user::sysExit(2LL);
        }
        ensurePromotedAhciReady(state);
        const bool hitStall = shouldTriggerBlkStall(state, req);
        if (hitStall && (state.faultStallMode == 2U)) {
            state.stallTriggered = true;
            spinForeverForBlkStall();
        }
        pendingRep      = dispatchBlkRequest(vfsBuf, ironDukeBuf, req);
        hasPendingReply = true;
        if (idleTimeoutTicks != 0ULL) {
            idleTimeoutTicks = refreshBlkHeartbeat();
        }
        if (hitStall && (state.faultStallMode == 1U)) {
            state.stallTriggered = true;
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - reply before intentional idle stall
            (void)victorios::user::sysIpcReply(&pendingRep);
            spinForeverForBlkStall();
        }
    }
}

/// @brief Ring-3 entry point for the `AHCI` persistent block storage server (`blk.elf`).
/// @satisfies VICTORIOS-SRV-BLK-001-01
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void blkServerEntry()
{
    victorios::user::initServerStackGuard();

    if (victorios::user::sysMapFrame(2U, victorios::ipc::kVfsBlkBufAddr, true) != 0LL)
        victorios::user::sysExit(1LL);

    victorios::ipc::SharedIpcBuffer* vfsBuf
        = __builtin_bit_cast(victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kVfsBlkBufAddr));
    victorios::ipc::SharedIpcBuffer* ironDukeBuf = nullptr;
    if ((victorios::user::sysQueryFrameSize(6U) >= static_cast<int64_t>(sizeof(victorios::ipc::SharedIpcBuffer)))
        && (victorios::user::sysMapFrame(6U, victorios::ipc::kIronDukeBlkBufAddr, true) == 0LL)) {
        ironDukeBuf = __builtin_bit_cast(
            victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kIronDukeBlkBufAddr));
    }
    BlkServerState state {};
    state.faultStallMode = parseBlkStallMode();
    if (!unsealBlkVolumeKey()) {
        wipeActiveVolumeKeys();
        victorios::user::sysExit(4LL);
    }
    if (victorios::user::sysQueryFramePhys(4U) > 0LL) {
        state.ahciProbeAttempted = true;
        if (!initializeAhciController()) {
            logBlkAhciUnavailable();
        }
    }
    runBlkLoop(*vfsBuf, ironDukeBuf, state);
}
