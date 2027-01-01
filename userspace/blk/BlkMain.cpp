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

/// @brief Return the singleton `AHCI` block device driver owned by `blk.elf`.
/// @return Mutable reference to the block driver instance.
/// @satisfies VICTORIOS-SRV-BLK-001-01
static AhciController& ahciDriver() noexcept
{
    static AhciController driver;
    return driver;
}

/// @brief Map `AHCI` `MMIO` and `DMA` regions and initialise the block controller.
/// @return True when the `AHCI` controller initialised cleanly.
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
    uint8_t* dmaVirt       = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(victorios::ipc::kBlkDmaAddr));
    const int64_t mmioSize = victorios::user::sysQueryFrameSize(3U);
    const uint32_t apertureLen
        = (mmioSize > 0LL) ? static_cast<uint32_t>(mmioSize) : storage::intel::c610_ahci::kStdAbarBytes;
    if (ahciDriver().initializeFirstAvailable(static_cast<uintptr_t>(victorios::ipc::kBlkMmioAddr), apertureLen,
            dmaVirt, static_cast<uint64_t>(dmaPhys), 1U)
        != storage::intel::c610_ahci::AhciStatus::Ok) {
        return false;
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
    if (activeVolumeKeyStore().active) {
        return transferEncryptedSectors(ahci, blkBuf, lba, count, isWrite);
    }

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
        wipeActiveVolumeKeys();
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

/// @brief Fault-injection and standby promotion state tracked by `blk.elf`.
/// @satisfies VICTORIOS-REDUND-006-05
struct BlkServerState {
    /// @brief Fault-injection stall mode (`0` none, `1` idle stall, `2` in-flight stall).
    uint8_t faultStallMode { 0U };
    /// @brief True once this replica promoted from Hot-Standby after `-EINTR`.
    bool promotedFromStandby { false };
    /// @brief True once the one-shot stall fault injection triggered.
    bool stallTriggered { false };
};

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
    if (ahciDriver().isInitialized() || (victorios::user::sysQueryFramePhys(4U) <= 0LL)) {
        return;
    }
    state.promotedFromStandby = true;
    if (!initializeAhciController()) {
        victorios::user::sysExit(3LL);
    }
}

/// @brief Execute the `blk.elf` IPC loop with hybrid heartbeat refresh and promotion handling.
/// @param blkBuf Mapped shared `IPC` buffer between `vfs.elf` and `blk.elf`.
/// @param state Block server fault-injection and promotion state.
/// @satisfies VICTORIOS-REDUND-006-05
[[noreturn]] static void runBlkLoop(victorios::ipc::SharedIpcBuffer& blkBuf, BlkServerState& state) noexcept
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
        pendingRep      = dispatchBlkRequest(blkBuf, req);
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

    victorios::ipc::SharedIpcBuffer* blkBuf
        = __builtin_bit_cast(victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kVfsBlkBufAddr));
    BlkServerState state {};
    state.faultStallMode = parseBlkStallMode();
    if (!unsealBlkVolumeKey()) {
        wipeActiveVolumeKeys();
        victorios::user::sysExit(4LL);
    }
    if ((victorios::user::sysQueryFramePhys(4U) > 0LL) && !initializeAhciController()) {
        wipeActiveVolumeKeys();
        victorios::user::sysExit(3LL);
    }
    runBlkLoop(*blkBuf, state);
}
