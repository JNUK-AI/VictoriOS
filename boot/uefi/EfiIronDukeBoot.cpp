#include "UefiTypes.hpp"

#if defined(VICTORIOS_ENABLE_IRONDUKE)
#include "ironduke/boot/BootEnvironmentSelector.hpp"
#include "ironduke/boot/GptPartitionLocator.hpp"
#include "ironduke/boot/RootfsHandoffWire.hpp"
#include "ironduke/boot/UefiBlockAdapter.hpp"
#include "ironduke/boot/VerifiedBootLoader.hpp"
#include "ironduke/cow/ShadowBTree.hpp"
#include "ironduke/cow/SubvolumeRootTree.hpp"

/// @brief UEFI bootloader namespace.
namespace uefi {
/// @brief Read-only Iron Duke GPT discovery, Boot Environment fallback, and handoff encoding.
namespace detail {

/// @brief Maximum `EFI_BLOCK_IO_PROTOCOL` handles inspected during `GPT` discovery.
/// @satisfies VICTORIOS-IRONDUKE-004-02
inline constexpr uint64_t kMaxIronDukeBlockHandles = 64ULL;

/// @brief Parsed configuration fields from `\EFI\VICTORIOS\ironduke.cfg`.
/// @satisfies VICTORIOS-IRONDUKE-004-02
struct IronDukeCfg {
    /// @brief Optional one-shot trial subvolume identifier.
    uint64_t trialSubvol { 0ULL };
    /// @brief Primary active boot subvolume identifier.
    uint64_t activeSubvol { 0ULL };
    /// @brief Optional fallback boot subvolume identifier.
    uint64_t fallbackSubvol { 0ULL };
    /// @brief True when the trial slot is armed for this boot.
    bool trialArmed { false };
    /// @brief True when `guid=` restricts matching to one `GPT` partition unique `GUID`.
    bool hasPartitionGuid { false };
    /// @brief Optional `16 B` `GPT` partition unique `GUID` filter.
    ironduke::boot::GptGuid partitionGuid {};

    /// @brief Parse an ASCII unsigned decimal `64`-bit integer with overflow checks.
    /// @param text Source byte slice.
    /// @param len Byte length of `text`.
    /// @param outVal Output parsed integer.
    /// @return True when `text` contains one or more decimal digits without overflow.
    static bool parseUint64(const uint8_t* text, size_t len, uint64_t& outVal) noexcept
    {
        if ((text == nullptr) || (len == 0U)) {
            return false;
        }
        uint64_t value = 0ULL;
        for (size_t i = 0U; i < len; ++i) {
            if ((text[i] < static_cast<uint8_t>('0')) || (text[i] > static_cast<uint8_t>('9'))) {
                return false;
            }
            const uint64_t digit = static_cast<uint64_t>(text[i] - static_cast<uint8_t>('0'));
            if (value > ((UINT64_MAX - digit) / 10ULL)) {
                return false;
            }
            value = (value * 10ULL) + digit;
        }
        outVal = value;
        return true;
    }

    /// @brief Decode one ASCII hexadecimal digit nibble.
    /// @param ch Input byte character.
    /// @param outNibble Output value in `[0, 15]`.
    /// @return True when `ch` is a valid hexadecimal digit.
    static bool parseHexNibble(uint8_t ch, uint8_t& outNibble) noexcept
    {
        if ((ch >= static_cast<uint8_t>('0')) && (ch <= static_cast<uint8_t>('9'))) {
            outNibble = static_cast<uint8_t>(ch - static_cast<uint8_t>('0'));
            return true;
        }
        if ((ch >= static_cast<uint8_t>('a')) && (ch <= static_cast<uint8_t>('f'))) {
            outNibble = static_cast<uint8_t>((ch - static_cast<uint8_t>('a')) + 10U);
            return true;
        }
        if ((ch >= static_cast<uint8_t>('A')) && (ch <= static_cast<uint8_t>('F'))) {
            outNibble = static_cast<uint8_t>((ch - static_cast<uint8_t>('A')) + 10U);
            return true;
        }
        return false;
    }

    /// @brief Compare a byte slice against an ASCII string literal.
    /// @param text Source byte slice.
    /// @param len Byte length of `text`.
    /// @param lit Null-terminated ASCII literal.
    /// @return True on exact match.
    static bool keyEquals(const uint8_t* text, size_t len, const char* lit) noexcept
    {
        size_t i = 0U;
        while ((i < len) && (lit[i] != '\0')) {
            if (text[i] != static_cast<uint8_t>(lit[i])) {
                return false;
            }
            ++i;
        }
        return (i == len) && (lit[i] == '\0');
    }

    /// @brief Apply one trimmed `key=value` pair into `cfg`.
    /// @param key Key byte slice.
    /// @param keyLen Byte length of `key`.
    /// @param val Value byte slice.
    /// @param valLen Byte length of `val`.
    /// @param cfg Destination configuration structure.
    /// @return True when key and value are valid.
    static bool applyEntry(
        const uint8_t* key, size_t keyLen, const uint8_t* val, size_t valLen, IronDukeCfg& cfg) noexcept
    {
        if (keyEquals(key, keyLen, "active")) {
            return parseUint64(val, valLen, cfg.activeSubvol);
        }
        if (keyEquals(key, keyLen, "trial")) {
            return parseUint64(val, valLen, cfg.trialSubvol);
        }
        if (keyEquals(key, keyLen, "fallback")) {
            return parseUint64(val, valLen, cfg.fallbackSubvol);
        }
        if (keyEquals(key, keyLen, "trial_armed")) {
            uint64_t flag = 0ULL;
            if (!parseUint64(val, valLen, flag) || (flag > 1ULL)) {
                return false;
            }
            cfg.trialArmed = (flag == 1ULL);
            return true;
        }
        if (!keyEquals(key, keyLen, "guid") || (valLen != 32U)) {
            return false;
        }
        for (size_t i = 0U; i < 16U; ++i) {
            uint8_t hi = 0U;
            uint8_t lo = 0U;
            if (!parseHexNibble(val[i * 2U], hi) || !parseHexNibble(val[(i * 2U) + 1U], lo)) {
                return false;
            }
            cfg.partitionGuid.bytes[i] = static_cast<uint8_t>((hi << 4U) | lo);
        }
        cfg.hasPartitionGuid = true;
        return true;
    }

    /// @brief Check whether a byte is ASCII horizontal whitespace.
    /// @param ch Input byte.
    /// @return True for space or tab.
    static bool isSpace(uint8_t ch) noexcept
    {
        return (ch == static_cast<uint8_t>(' ')) || (ch == static_cast<uint8_t>('\t'));
    }

    /// @brief Emit a `UTF-16` diagnostic line to the `UEFI` console when available.
    /// @param systemTable Active `UEFI` System Table pointer.
    /// @param msg Null-terminated `UTF-16` string literal.
    static void log(EfiSystemTable* systemTable, const char16_t* msg) noexcept
    {
        if ((systemTable != nullptr) && (systemTable->conOut != nullptr)) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort diagnostic console output
            (void)systemTable->conOut->outputString(systemTable->conOut, msg);
        }
    }

    /// @brief Open `\EFI\VICTORIOS\ironduke.cfg` on the boot `ESP` volume when present.
    /// @param imageHandle Loaded `BOOTX64.EFI` image handle.
    /// @param bs Active `UEFI` Boot Services table.
    /// @param outFile Receives opened file handle, or `nullptr` when absent.
    /// @return True when open succeeded or the file was absent.
    static bool openCfgFile(EfiHandle imageHandle, EfiBootServices* bs, EfiFileProtocol*& outFile) noexcept
    {
        outFile = nullptr;
        if ((imageHandle == nullptr) || (bs == nullptr) || (bs->handleProtocol == nullptr)) {
            return true;
        }
        void* loadedRaw = nullptr;
        if (((bs->handleProtocol(imageHandle, &kLoadedImageProtocolGuid, &loadedRaw) & kEfiErrorMask) != 0ULL)
            || (loadedRaw == nullptr)) {
            return true;
        }
        auto* const loaded = static_cast<EfiLoadedImageProtocol*>(loadedRaw);
        void* fsRaw        = nullptr;
        if (((bs->handleProtocol(loaded->deviceHandle, &kSimpleFileSystemProtocolGuid, &fsRaw) & kEfiErrorMask) != 0ULL)
            || (fsRaw == nullptr)) {
            return true;
        }
        EfiFileProtocol* root = nullptr;
        auto* const fs        = static_cast<EfiSimpleFileSystemProtocol*>(fsRaw);
        if (((fs->openVolume(fs, &root) & kEfiErrorMask) != 0ULL) || (root == nullptr)) {
            return true;
        }
        EfiFileProtocol* file = nullptr;
        const EfiStatus rc    = root->open(root, &file, kIronDukeCfgPath, kEfiFileModeRead, 0ULL);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort directory handle release
        (void)root->close(root);
        if (((rc & kEfiErrorMask) == 0ULL) && (file != nullptr)) {
            outFile = file;
        }
        return true;
    }

    /// @brief Check whether a `BootEnvironment` subvolume entry exists and passes root node verification.
    /// @param tree Subvolume root directory backed by read-only `UEFI` reads.
    /// @param store Read-only shadow block store holding the `UEFI` read callback.
    /// @param id Candidate subvolume identifier.
    /// @param scratchNode Reusable `BTreeNode` buffer avoiding stack allocation.
    /// @return True when the root record and root node digest pass verification.
    static bool isSubvolHealthy(const ironduke::cow::SubvolumeRootTree& tree,
        const ironduke::cow::ShadowBlockStore& store, ironduke::cow::SubvolumeId id,
        ironduke::cow::BTreeNode& scratchNode) noexcept
    {
        if (id.value == 0ULL) {
            return false;
        }
        ironduke::cow::SubvolumeRootEntry entry {};
        if (ironduke::cow::findRoot(tree, id, entry) != ironduke::cow::SubvolumeStatus::Ok) {
            return false;
        }
        const ironduke::cow::BTreeChildPtr ptr { entry.rootBlockIdx, entry.generation, entry.rootDigest };
        return (ironduke::cow::readVerifiedTreeNode(store, ptr, scratchNode) == ironduke::cow::TreeStatus::Ok)
            && (scratchNode.header.subvolumeId == id.value);
    }

    /// @brief Build a validated `FirmwareMediaDescriptor` for a discovered `GPT` partition.
    /// @param proto Active read-only `EFI_BLOCK_IO_PROTOCOL` instance.
    /// @param span Validated `GPT` partition span.
    /// @return Populated `FirmwareMediaDescriptor`.
    static ironduke::boot::FirmwareMediaDescriptor makeMedia(
        const EfiBlockIoProtocol* proto, const ironduke::boot::GptPartitionSpan& span) noexcept
    {
        return ironduke::boot::FirmwareMediaDescriptor {
            .mediaBlockBytes   = proto->media->blockSize,
            .partitionFirstLba = span.firstLba,
            .partitionLastLba  = span.lastLba,
            .mediaPresent      = proto->media->mediaPresent != 0U,
        };
    }

    /// @brief Trim leading and trailing ASCII whitespace and carriage returns from a slice.
    /// @param line Source byte slice.
    /// @param ioStart Inclusive start index updated in place.
    /// @param ioEnd Exclusive end index updated in place.
    static void trimRange(const uint8_t* line, size_t& ioStart, size_t& ioEnd) noexcept
    {
        while ((ioStart < ioEnd) && isSpace(line[ioStart])) {
            ++ioStart;
        }
        while ((ioEnd > ioStart) && (isSpace(line[ioEnd - 1U]) || (line[ioEnd - 1U] == static_cast<uint8_t>('\r')))) {
            --ioEnd;
        }
    }

    /// @brief Parse and apply one raw line slice from `ironduke.cfg`.
    /// @param line Start of line bytes.
    /// @param lineLen Byte length of line slice.
    /// @param outCfg Destination configuration structure.
    /// @return True when empty, comment, or valid `key=value` entry.
    static bool parseLine(const uint8_t* line, size_t lineLen, IronDukeCfg& outCfg) noexcept
    {
        size_t l = 0U;
        size_t r = lineLen;
        trimRange(line, l, r);
        if ((l == r) || (line[l] == static_cast<uint8_t>('#'))) {
            return true;
        }
        size_t eq = l;
        while ((eq < r) && (line[eq] != static_cast<uint8_t>('='))) {
            ++eq;
        }
        if ((eq == l) || (eq >= r)) {
            return false;
        }
        size_t kl = l;
        size_t kr = eq;
        trimRange(line, kl, kr);
        size_t vl = eq + 1U;
        size_t vr = r;
        trimRange(line, vl, vr);
        return applyEntry(&line[kl], kr - kl, &line[vl], vr - vl, outCfg);
    }

    /// @brief Read up to `bufCap` bytes from an open `ironduke.cfg` handle and close it.
    /// @param file Open `UEFI` file protocol handle.
    /// @param buf Destination buffer for configuration bytes.
    /// @param bufCap Byte capacity of `buf`.
    /// @param outSize Output byte count read on success.
    /// @return True when the entire file fit inside `buf` and was read cleanly.
    static bool readCfgBytes(EfiFileProtocol* file, uint8_t* buf, size_t bufCap, uint64_t& outSize) noexcept
    {
        outSize           = 0ULL;
        const bool seekOk = ((file->setPosition(file, kEfiFileEndPosition) & kEfiErrorMask) == 0ULL)
            && ((file->getPosition(file, &outSize) & kEfiErrorMask) == 0ULL)
            && ((file->setPosition(file, 0ULL) & kEfiErrorMask) == 0ULL) && (outSize <= bufCap);
        uint64_t bytesRead = outSize;
        const bool readOk
            = seekOk && ((file->read(file, &bytesRead, buf) & kEfiErrorMask) == 0ULL) && (bytesRead == outSize);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort config file close
        (void)file->close(file);
        return readOk;
    }

    /// @brief Copy ASCII module name into a fixed `BootModule::name` buffer.
    /// @param dst Destination name buffer.
    /// @param cap Capacity of `dst` in bytes.
    /// @param src Null-terminated ASCII source literal.
    static void copyName(char* dst, size_t cap, const char* src) noexcept
    {
        size_t i = 0U;
        while ((i + 1U < cap) && (src[i] != '\0')) {
            dst[i] = src[i];
            ++i;
        }
        dst[i] = '\0';
    }
};

/// @brief Strictly read-only `UEFI` firmware block reader satisfying `FirmwareBlockReader`.
/// @satisfies VICTORIOS-IRONDUKE-004-02
class EfiReadOnlyBlockReader final {
public:
    /// @brief Construct a read-only adapter wrapping a firmware `EFI_BLOCK_IO_PROTOCOL` pointer.
    /// @param proto Read-only firmware Block I/O protocol pointer.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - wraps mutable UEFI protocol handle for readBlocks calls
    explicit EfiReadOnlyBlockReader(EfiBlockIoProtocol* proto) noexcept
        : m_proto(proto)
    {
    }

    /// @brief Return the logical media block size in bytes, or zero when unavailable.
    /// @return Media block size in bytes (`512` or `4096`).
    uint32_t blockBytes() const noexcept
    {
        return ((m_proto != nullptr) && (m_proto->media != nullptr)) ? m_proto->media->blockSize : 0U;
    }

    /// @brief Report whether the underlying firmware block device has media present.
    /// @return True when protocol, `readBlocks`, media, and `mediaPresent` are valid.
    bool isPresent() const noexcept
    {
        return (m_proto != nullptr) && (m_proto->readBlocks != nullptr) && (m_proto->media != nullptr)
            && (m_proto->media->mediaPresent != 0U);
    }

    /// @brief Read `blockCount` logical firmware blocks into `outBytes` without write access.
    /// @param startLba Starting firmware logical block address.
    /// @param blockCount Number of logical firmware blocks to read.
    /// @param outBytes Destination buffer sized at least `blockCount * blockBytes()`.
    /// @return True when firmware returned `kEfiSuccess`.
    bool readFirmwareBlocks(uint64_t startLba, size_t blockCount, uint8_t* outBytes) const noexcept
    {
        if (!isPresent() || (blockCount == 0U) || (outBytes == nullptr)) {
            return false;
        }
        const uint64_t blkSz = static_cast<uint64_t>(m_proto->media->blockSize);
        if ((blkSz == 0ULL) || (static_cast<uint64_t>(blockCount) > (UINT64_MAX / blkSz))) {
            return false;
        }
        const uint64_t bytes = static_cast<uint64_t>(blockCount) * blkSz;
        const EfiStatus rc   = m_proto->readBlocks(m_proto, m_proto->media->mediaId, startLba, bytes, outBytes);
        return (rc & kEfiErrorMask) == 0ULL;
    }

private:
    /// @brief Read-only `EFI_BLOCK_IO_PROTOCOL` instance owned by firmware.
    EfiBlockIoProtocol* m_proto { nullptr };
};

static_assert(ironduke::boot::FirmwareBlockReader<EfiReadOnlyBlockReader>);

/// @brief Context passed into `ShadowBlockStore::deviceRead` during `UEFI` Merkle checks.
/// @satisfies VICTORIOS-IRONDUKE-004-02
struct IronDukeReadCtx {
    /// @brief Active read-only firmware block reader.
    const EfiReadOnlyBlockReader* reader { nullptr };
    /// @brief Partition-bounded firmware media descriptor.
    const ironduke::boot::FirmwareMediaDescriptor* media { nullptr };
};

/// @brief Static scratch buffers preventing large stack frames inside `BOOTX64.EFI`.
/// @satisfies VICTORIOS-IRONDUKE-004-02
struct IronDukeUefiScratch {
    /// @brief Raw bytes read from `\EFI\VICTORIOS\ironduke.cfg`.
    uint8_t cfgBuf[512] {};
    /// @brief Buffer receiving `GPT` header block at `LBA 1`.
    uint8_t gptHeader[4096] {};
    /// @brief Buffer receiving `GPT` partition entry array (`128 * 128 B`).
    uint8_t gptEntries[16384] {};
    /// @brief Read-only `ShadowBlockStore` forwarding node reads to `UEFI`.
    ironduke::cow::ShadowBlockStore blockStore {};
    /// @brief Read-only `ShadowMutationContext` wrapper required by `SubvolumeRootTree`.
    ironduke::cow::ShadowMutationContext mutCtx {};
    /// @brief Subvolume directory backed by the verified `B+tree` root.
    ironduke::cow::SubvolumeRootTree subTree {};
    /// @brief Reusable decoded `B+tree` node buffer for Merkle verification.
    ironduke::cow::BTreeNode verifyNode {};
    /// @brief Reusable `4096 B` `ironduke.boot` handoff wire buffer.
    ironduke::boot::BootModuleWire handoffWire {};

    /// @brief Return the singleton scratch buffer instance.
    /// @return Mutable reference to static `.bss` storage.
    static IronDukeUefiScratch& instance() noexcept
    {
        static IronDukeUefiScratch scratch {};
        return scratch;
    }

    /// @brief Probe one `EFI_BLOCK_IO_PROTOCOL` handle for a valid Iron Duke `GPT` partition.
    /// @param bs Active `UEFI` Boot Services table.
    /// @param handle Candidate block device handle.
    /// @param cfg Parsed configuration supplying optional `GUID` filter.
    /// @param outProto Receives the matching read-only `EFI_BLOCK_IO_PROTOCOL*`.
    /// @param outSpan Receives the validated `GPT` partition span.
    /// @return True when `handle` contains a matching `CRC32`-valid `GPT` partition.
    static bool probeHandle(EfiBootServices* bs, EfiHandle handle, const IronDukeCfg& cfg,
        EfiBlockIoProtocol*& outProto, ironduke::boot::GptPartitionSpan& outSpan) noexcept;
};

/// @brief Callback bridging `ShadowBlockStore::deviceRead` to `readPartitionBlock`.
/// @param ctx Opaque `IronDukeReadCtx*` context pointer.
/// @param blockIdx Logical `4096 B` filesystem block index.
/// @param outBlock Destination `4096 B` block buffer.
/// @return True when the block read succeeded cleanly.
/// @satisfies VICTORIOS-IRONDUKE-004-02
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - matches ShadowBlockStore::ReadBlockFn callback signature
static bool readUefiBlockCb(void* ctx, uint64_t blockIdx, ironduke::disk::BlockBuffer& outBlock) noexcept
{
    const IronDukeReadCtx* const rCtx = static_cast<const IronDukeReadCtx*>(ctx);
    if ((rCtx == nullptr) || (rCtx->reader == nullptr) || (rCtx->media == nullptr)) {
        return false;
    }
    return ironduke::boot::readPartitionBlock(*rCtx->reader, *rCtx->media, blockIdx, outBlock)
        == ironduke::boot::UefiReadStatus::Ok;
}

/// @brief Parse ASCII `key=value` entries from `\EFI\VICTORIOS\ironduke.cfg`.
/// @param data Raw configuration file bytes.
/// @param len Byte length of `data`.
/// @param outCfg Output parsed configuration struct.
/// @return True when all entries are well-formed and pins are valid.
/// @satisfies VICTORIOS-IRONDUKE-004-02
static bool parseIronDukeCfg(const uint8_t* data, size_t len, IronDukeCfg& outCfg) noexcept
{
    outCfg = IronDukeCfg {};
    if (data == nullptr) {
        return false;
    }
    size_t pos = 0U;
    while (pos < len) {
        size_t end = pos;
        while ((end < len) && (data[end] != static_cast<uint8_t>('\n'))) {
            ++end;
        }
        if (!IronDukeCfg::parseLine(&data[pos], end - pos, outCfg)) {
            return false;
        }
        pos = (end < len) ? (end + 1U) : len;
    }
    return !(outCfg.trialArmed && (outCfg.trialSubvol == 0ULL));
}

/// @brief Probe one `EFI_BLOCK_IO_PROTOCOL` handle for a valid Iron Duke `GPT` partition.
/// @satisfies VICTORIOS-IRONDUKE-004-02
bool IronDukeUefiScratch::probeHandle(EfiBootServices* bs, EfiHandle handle, const IronDukeCfg& cfg,
    EfiBlockIoProtocol*& outProto, ironduke::boot::GptPartitionSpan& outSpan) noexcept
{
    void* raw = nullptr;
    if (((bs->handleProtocol(handle, &kEfiBlockIoProtocolGuid, &raw) & kEfiErrorMask) != 0ULL) || (raw == nullptr)) {
        return false;
    }
    auto* const blk = static_cast<EfiBlockIoProtocol*>(raw);
    if ((blk->media == nullptr) || (blk->media->mediaPresent == 0U) || (blk->media->logicalPartition != 0U)) {
        return false;
    }
    const uint32_t blkSz = blk->media->blockSize;
    if ((blkSz != 512U) && (blkSz != 4096U)) {
        return false;
    }
    IronDukeUefiScratch& scratch = instance();
    const EfiReadOnlyBlockReader reader(blk);
    const size_t entryBlocks = sizeof(scratch.gptEntries) / static_cast<size_t>(blkSz);
    if (!reader.readFirmwareBlocks(1ULL, 1U, scratch.gptHeader)
        || !reader.readFirmwareBlocks(2ULL, entryBlocks, scratch.gptEntries)) {
        return false;
    }
    const ironduke::boot::GptGuid* const filter = cfg.hasPartitionGuid ? &cfg.partitionGuid : nullptr;
    if (ironduke::boot::locateIronDukePartition(
            scratch.gptHeader, scratch.gptEntries, sizeof(scratch.gptEntries), filter, outSpan, blkSz)
        != ironduke::boot::GptLocatorStatus::Ok) {
        return false;
    }
    outProto = blk;
    return true;
}

/// @brief Scan raw disk `EFI_BLOCK_IO_PROTOCOL` handles for a valid Iron Duke `GPT` partition.
/// @param bs Active `UEFI` Boot Services table.
/// @param cfg Parsed configuration supplying optional `GUID` filter.
/// @param outProto Receives the matching read-only `EFI_BLOCK_IO_PROTOCOL*`.
/// @param outSpan Receives the validated `GPT` partition span.
/// @return True when a matching `CRC32`-valid `GPT` partition was found.
/// @satisfies VICTORIOS-IRONDUKE-004-02
static bool locateIronDukePartition(EfiBootServices* bs, const IronDukeCfg& cfg, EfiBlockIoProtocol*& outProto,
    ironduke::boot::GptPartitionSpan& outSpan) noexcept
{
    outProto = nullptr;
    outSpan  = ironduke::boot::GptPartitionSpan {};
    if ((bs == nullptr) || (bs->locateHandleBuffer == nullptr) || (bs->handleProtocol == nullptr)) {
        return false;
    }
    uint64_t handleCount = 0ULL;
    EfiHandle* handles   = nullptr;
    const EfiStatus rc
        = bs->locateHandleBuffer(kEfiLocateByProtocol, &kEfiBlockIoProtocolGuid, nullptr, &handleCount, &handles);
    if (((rc & kEfiErrorMask) != 0ULL) || (handles == nullptr)) {
        return false;
    }
    bool found           = false;
    const uint64_t limit = (handleCount < kMaxIronDukeBlockHandles) ? handleCount : kMaxIronDukeBlockHandles;
    for (uint64_t idx = 0ULL; (idx < limit) && !found; ++idx) {
        found = IronDukeUefiScratch::probeHandle(bs, handles[idx], cfg, outProto, outSpan);
    }
    if (bs->freePool != nullptr) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort UEFI pool release
        (void)bs->freePool(handles);
    }
    return found;
}

/// @brief Verify superblock, subvolume root `B+tree`, and select `Trial -> Active -> Fallback`.
/// @param reader Read-only firmware block reader bound to the Iron Duke disk.
/// @param media Partition-bounded firmware media descriptor.
/// @param cfg Parsed configuration supplying optional slot overrides.
/// @param outSelection Receives winning Boot Environment selection metadata.
/// @return True only when a Merkle-verified Boot Environment succeeded.
/// @satisfies VICTORIOS-IRONDUKE-004-02
static bool loadVerifiedBootEnvironment(const EfiReadOnlyBlockReader& reader,
    const ironduke::boot::FirmwareMediaDescriptor& media, const IronDukeCfg& cfg,
    ironduke::boot::BootSelection& outSelection) noexcept
{
    outSelection = ironduke::boot::BootSelection {};
    ironduke::disk::SuperblockHeader sbHeader {};
    ironduke::cow::ShadowTreeRoot treeRoot {};
    if ((ironduke::boot::resolveBootSuperblockAndRoot(reader, media, sbHeader, treeRoot)
            != ironduke::boot::BootLoadStatus::Ok)
        || (sbHeader.subvolumeTreeRoot == 0ULL)) {
        return false;
    }
    IronDukeUefiScratch& scratch = IronDukeUefiScratch::instance();
    IronDukeReadCtx readCtx { &reader, &media };
    memset(&scratch.blockStore, 0, sizeof(scratch.blockStore));
    scratch.blockStore.deviceCtx   = &readCtx;
    scratch.blockStore.deviceRead  = &readUefiBlockCb;
    scratch.blockStore.deviceWrite = nullptr;
    memset(&scratch.mutCtx, 0, sizeof(scratch.mutCtx));
    scratch.mutCtx.store = &scratch.blockStore;
    memset(&scratch.subTree, 0, sizeof(scratch.subTree));
    scratch.subTree.shadowCtx = &scratch.mutCtx;
    scratch.subTree.btreeRoot = treeRoot;

    ironduke::boot::BootEnvPins pins {};
    pins.activeSubvolume   = { (cfg.activeSubvol != 0ULL) ? cfg.activeSubvol : sbHeader.activeBootSubvolId };
    pins.trialSubvolume    = { cfg.trialSubvol };
    pins.fallbackSubvolume = { cfg.fallbackSubvol };
    pins.trialArmed        = cfg.trialArmed;

    const bool trialOk
        = IronDukeCfg::isSubvolHealthy(scratch.subTree, scratch.blockStore, pins.trialSubvolume, scratch.verifyNode);
    const bool activeOk
        = IronDukeCfg::isSubvolHealthy(scratch.subTree, scratch.blockStore, pins.activeSubvolume, scratch.verifyNode);
    const bool fallbackOk
        = IronDukeCfg::isSubvolHealthy(scratch.subTree, scratch.blockStore, pins.fallbackSubvolume, scratch.verifyNode);
    outSelection = ironduke::boot::selectBootSubvolume(scratch.subTree, pins, trialOk, activeOk, fallbackOk);
    return outSelection.status == ironduke::boot::BootSelectStatus::Selected;
}

/// @brief Encode the `4096 B` `ironduke.boot` handoff module into `bootModules`.
/// @param bs Active `UEFI` Boot Services table.
/// @param span Validated `GPT` partition span.
/// @param sel Winning verified Boot Environment selection.
/// @param bootModules Destination `BootModule` array bounded by `kMaxBootModules`.
/// @param moduleCount Active entry count, incremented on success.
/// @return `kEfiSuccess` on success, or `kEfiErrorMask` on failure.
/// @satisfies VICTORIOS-IRONDUKE-004-02
static EfiStatus encodeIronDukeHandoffModule(EfiBootServices* bs, const ironduke::boot::GptPartitionSpan& span,
    const ironduke::boot::BootSelection& sel, victorios::boot::BootModule* bootModules, uint32_t& moduleCount) noexcept
{
    if ((bs == nullptr) || (bootModules == nullptr) || (moduleCount >= victorios::boot::kMaxBootModules)) {
        return kEfiErrorMask;
    }
    ironduke::boot::RootfsHandoffDescriptor desc {};
    desc.partitionGuid     = span.uniqueGuid;
    desc.selectedSubvolume = sel.subvolumeId;
    desc.generation        = sel.generation;
    desc.selectedRole      = sel.chosenRole;
    desc.degradedBoot      = false;
    desc.rootDigest        = sel.rootDigest;
    ironduke::boot::stampCanonicalBootModuleName(desc.moduleName);

    IronDukeUefiScratch& scratch = IronDukeUefiScratch::instance();
    if (ironduke::boot::encodeHandoff(desc, scratch.handoffWire) != ironduke::boot::HandoffStatus::Ok) {
        return kEfiErrorMask;
    }
    EfiPhysicalAddress handoffPhys = kMaxLowPhysicalAddress;
    if ((bs->allocatePages(EfiAllocateType::AllocateMaxAddress, EfiMemoryType::LoaderData, 1ULL, &handoffPhys)
            & kEfiErrorMask)
        != 0ULL) {
        return kEfiErrorMask;
    }
    memcpy(addressToPointer<void*>(handoffPhys), scratch.handoffWire.bytes, ironduke::boot::kBootModuleBytes);
    bootModules[moduleCount].physicalBase   = handoffPhys;
    bootModules[moduleCount].virtualAddress = handoffPhys + victorios::mm::kHhdmBase;
    bootModules[moduleCount].sizeBytes      = ironduke::boot::kBootModuleBytes;
    IronDukeCfg::copyName(bootModules[moduleCount].name, victorios::boot::kMaxModuleNameLength, "ironduke.boot");
    ++moduleCount;
    return kEfiSuccess;
}

/// @brief Probe `\EFI\VICTORIOS\ironduke.cfg` and emit `4096 B` `ironduke.boot` when selected.
/// @satisfies VICTORIOS-IRONDUKE-004-02
EfiStatus tryLoadIronDukeBoot(EfiHandle imageHandle, EfiSystemTable* systemTable,
    victorios::boot::BootModule* bootModules, uint32_t& moduleCount) noexcept
{
    EfiBootServices* const bs = (systemTable != nullptr) ? systemTable->bootServices : nullptr;
    EfiFileProtocol* cfgFile  = nullptr;
    if (!IronDukeCfg::openCfgFile(imageHandle, bs, cfgFile) || (cfgFile == nullptr)) {
        return kEfiSuccess;
    }
    IronDukeUefiScratch& scratch = IronDukeUefiScratch::instance();
    uint64_t cfgSize             = 0ULL;
    const bool readOk            = IronDukeCfg::readCfgBytes(cfgFile, scratch.cfgBuf, sizeof(scratch.cfgBuf), cfgSize);
    IronDukeCfg cfg {};
    if (!readOk || !parseIronDukeCfg(scratch.cfgBuf, static_cast<size_t>(cfgSize), cfg)) {
        IronDukeCfg::log(systemTable, u"[VICTORIOS-UEFI] IronDuke boot: FAIL-CLOSED halt (invalid ironduke.cfg)\r\n");
        return kEfiErrorMask;
    }
    EfiBlockIoProtocol* blkProto = nullptr;
    ironduke::boot::GptPartitionSpan span {};
    if (!locateIronDukePartition(bs, cfg, blkProto, span)) {
        IronDukeCfg::log(systemTable, u"[VICTORIOS-UEFI] IronDuke boot: FAIL-CLOSED halt (GPT partition missing)\r\n");
        return kEfiErrorMask;
    }
    const EfiReadOnlyBlockReader reader(blkProto);
    const ironduke::boot::FirmwareMediaDescriptor media = IronDukeCfg::makeMedia(blkProto, span);
    ironduke::boot::BootSelection sel {};
    if (!loadVerifiedBootEnvironment(reader, media, cfg, sel)) {
        IronDukeCfg::log(
            systemTable, u"[VICTORIOS-UEFI] IronDuke boot: FAIL-CLOSED halt (all Boot Environments failed)\r\n");
        return kEfiErrorMask;
    }
    if ((encodeIronDukeHandoffModule(bs, span, sel, bootModules, moduleCount) & kEfiErrorMask) != 0ULL) {
        IronDukeCfg::log(systemTable, u"[VICTORIOS-UEFI] IronDuke boot: FAIL-CLOSED halt (handoff encode failed)\r\n");
        return kEfiErrorMask;
    }
    IronDukeCfg::log(systemTable, u"[VICTORIOS-UEFI] IronDuke boot: verified rootfs handoff ready\r\n");
    return kEfiSuccess;
}

} // namespace detail
} // namespace uefi

#else

/// @brief UEFI bootloader namespace.
namespace uefi {
/// @brief Disabled Iron Duke UEFI boot stub.
namespace detail {

/// @brief Stub skipping Iron Duke boot probing when disabled at build time.
/// @satisfies VICTORIOS-IRONDUKE-004-02
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stub matches enabled overload signature
EfiStatus tryLoadIronDukeBoot(EfiHandle imageHandle, EfiSystemTable* systemTable,
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stub matches enabled overload signature
    victorios::boot::BootModule* bootModules, uint32_t& moduleCount) noexcept
{
    (void)imageHandle;
    (void)systemTable;
    (void)bootModules;
    (void)moduleCount;
    return kEfiSuccess;
}

} // namespace detail
} // namespace uefi

#endif
