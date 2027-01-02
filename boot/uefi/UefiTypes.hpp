#pragma once
#include "victorios/boot/BootInfo.hpp"
#include "victorios/elf/Elf64.hpp"
#include "victorios/mm/PageTable.hpp"
#include "victorios/types/Freestanding.hpp"
#include "victorios/types/Ownership.hpp"
#include <stddef.h>
#include <stdint.h>
/// @brief Minimal freestanding Unified Extensible Firmware Interface (UEFI) 2.10 x86_64 Application Binary Interface
/// (ABI) types.
namespace uefi {
/// @brief Calling convention macro that matches the Microsoft x64 UEFI ABI.
#if defined(_WIN32) || defined(__x86_64__)
#define EFI_ABI __attribute__((ms_abi))
#else
#define EFI_ABI
#endif
/// @brief Unsigned status code that UEFI services return.
using EfiStatus = uint64_t;
/// @brief Opaque handle that identifies a UEFI image, device, or protocol instance.
using EfiHandle = void*;
/// @brief Physical memory address for UEFI page allocation and memory maps.
using EfiPhysicalAddress = uint64_t;
/// @brief Virtual memory address for UEFI memory descriptors.
using EfiVirtualAddress = uint64_t;
/// @brief Status code that shows a UEFI operation succeeded.
inline constexpr EfiStatus kEfiSuccess = 0ULL;
/// @brief High-bit mask that marks a UEFI status code as an error.
inline constexpr EfiStatus kEfiErrorMask = (1ULL << 63U);
/// @brief UEFI error code when a caller buffer is too small.
inline constexpr EfiStatus kEfiBufferTooSmall = kEfiErrorMask | 5ULL;
/// @brief Flag that opens a UEFI file in read-only mode.
inline constexpr uint64_t kEfiFileModeRead = 0x0000000000000001ULL;
/// @brief Sentinel position for SetPosition to seek to the end of a file.
inline constexpr uint64_t kEfiFileEndPosition = 0xFFFFFFFFFFFFFFFFULL;
/// @brief Search type instructing `locateHandleBuffer` to filter by protocol GUID.
/// @satisfies VICTORIOS-IRONDUKE-004-01
inline constexpr uint32_t kEfiLocateByProtocol = 2U;
/// @brief 128-bit UEFI Globally Unique Identifier (GUID).
/// @satisfies VICTORIOS-BOOT-002-05
struct EfiGuid {
    /// @brief First 32-bit field of the GUID.
    uint32_t data1;
    /// @brief Second 16-bit field of the GUID.
    uint16_t data2;
    /// @brief Third 16-bit field of the GUID.
    uint16_t data3;
    /// @brief Trailing 8-byte array of the GUID.
    uint8_t data4[8];
};
/// @brief GUID that identifies EFI_LOADED_IMAGE_PROTOCOL.
inline constexpr EfiGuid kLoadedImageProtocolGuid { 0x5B1B31A1U, 0x9562U, 0x11D2U,
    { 0x8EU, 0x3FU, 0x00U, 0xA0U, 0xC9U, 0x69U, 0x72U, 0x3BU } };
/// @brief GUID that identifies EFI_SIMPLE_FILE_SYSTEM_PROTOCOL.
inline constexpr EfiGuid kSimpleFileSystemProtocolGuid { 0x964E5B22U, 0x6459U, 0x11D2U,
    { 0x8EU, 0x39U, 0x00U, 0xA0U, 0xC9U, 0x69U, 0x72U, 0x3BU } };
/// @brief GUID that identifies the Advanced Configuration and Power Interface (ACPI) 2.0 Root System Description
/// Pointer (RSDP) table.
inline constexpr EfiGuid kAcpi20TableGuid { 0x8868E871U, 0xE4F1U, 0x11D3U,
    { 0xBCU, 0x22U, 0x00U, 0x80U, 0xC7U, 0x3CU, 0x88U, 0x81U } };
/// @brief GUID that identifies `EFI_RNG_PROTOCOL`.
inline constexpr EfiGuid kRngProtocolGuid { 0x3152BCA5U, 0xEADEU, 0x433DU,
    { 0x86U, 0x2EU, 0xC0U, 0x1CU, 0xDCU, 0x29U, 0x1FU, 0x44U } };
/// @brief GUID that identifies `EFI_GRAPHICS_OUTPUT_PROTOCOL` (`GOP`).
inline constexpr EfiGuid kGraphicsOutputProtocolGuid { 0x9042A9DEU, 0x23DCU, 0x4A38U,
    { 0x96U, 0xFBU, 0x7AU, 0xDEU, 0xD0U, 0x80U, 0x51U, 0x6AU } };
/// @brief GUID that identifies `EFI_BLOCK_IO_PROTOCOL`.
/// @satisfies VICTORIOS-IRONDUKE-004-01
inline constexpr EfiGuid kEfiBlockIoProtocolGuid { 0x964E5B21U, 0x6459U, 0x11D2U,
    { 0x8EU, 0x39U, 0x00U, 0xA0U, 0xC9U, 0x69U, 0x72U, 0x3BU } };
/// @brief Read-only media descriptor exposed by `EFI_BLOCK_IO_PROTOCOL`.
/// @satisfies VICTORIOS-IRONDUKE-004-01
struct EfiBlockIoMedia {
    /// @brief Firmware media revision identifier checked during reads.
    uint32_t mediaId;
    /// @brief Non-zero when the media is removable.
    uint8_t removableMedia;
    /// @brief Non-zero when media is currently present.
    uint8_t mediaPresent;
    /// @brief Non-zero for logical partition handles rather than raw disks.
    uint8_t logicalPartition;
    /// @brief Non-zero when firmware reports read-only media.
    uint8_t readOnly;
    /// @brief Non-zero when firmware enables write caching.
    uint8_t writeCaching;
    /// @brief Alignment padding before `blockSize`.
    uint8_t pad[3];
    /// @brief Logical block size in bytes (`512` or `4096`).
    uint32_t blockSize;
    /// @brief Required buffer alignment in bytes.
    uint32_t ioAlign;
    /// @brief Alignment padding before `lastBlock`.
    uint32_t pad2;
    /// @brief Inclusive last logical block index on the device.
    uint64_t lastBlock;
};
static_assert(offsetof(EfiBlockIoMedia, blockSize) == 12U, "UEFI BlockIoMedia blockSize offset mismatch");
static_assert(offsetof(EfiBlockIoMedia, lastBlock) == 24U, "UEFI BlockIoMedia lastBlock offset mismatch");
/// @brief Strictly read-only subset of `EFI_BLOCK_IO_PROTOCOL` omitting `writeBlocks` and `flushBlocks`.
/// @satisfies VICTORIOS-IRONDUKE-004-01
struct EfiBlockIoProtocol {
    /// @brief Protocol revision number.
    uint64_t revision;
    /// @brief Pointer to the active firmware media descriptor.
    EfiBlockIoMedia* media;
    /// @brief Reset the block device controller.
    EfiStatus(EFI_ABI* reset)(EfiBlockIoProtocol* self, bool extendedVerification);
    /// @brief Read `bufferSize` bytes starting at logical block `lba`.
    EfiStatus(EFI_ABI* readBlocks)(
        EfiBlockIoProtocol* self, uint32_t mediaId, uint64_t lba, uint64_t bufferSize, void* buffer);
};
static_assert(offsetof(EfiBlockIoProtocol, readBlocks) == 24U, "UEFI BlockIo readBlocks offset mismatch");
static_assert(sizeof(EfiBlockIoProtocol) == 32U, "Read-only EfiBlockIoProtocol must omit writeBlocks");
/// @brief Pixel format values defined by `UEFI` `GOP`.
/// @satisfies VICTORIOS-BOOT-002-05
enum class EfiGraphicsPixelFormat : uint32_t {
    /// @brief 32-bit `RGBX` linear pixel layout.
    PixelRedGreenBlueReserved8BitPerColor = 0U,
    /// @brief 32-bit `BGRX` linear pixel layout.
    PixelBlueGreenRedReserved8BitPerColor = 1U,
    /// @brief Custom bitmask pixel layout.
    PixelBitMask = 2U,
    /// @brief Block-transfer-only mode with no linear framebuffer.
    PixelBltOnly = 3U
};
/// @brief Red, green, blue, and reserved masks for custom `GOP` pixel formats.
/// @satisfies VICTORIOS-BOOT-002-05
struct EfiPixelBitmask {
    /// @brief Red channel bitmask.
    uint32_t redMask;
    /// @brief Green channel bitmask.
    uint32_t greenMask;
    /// @brief Blue channel bitmask.
    uint32_t blueMask;
    /// @brief Reserved bits mask.
    uint32_t reservedMask;
};
/// @brief Mode geometry record returned by `GOP::queryMode`.
/// @satisfies VICTORIOS-BOOT-002-05
struct EfiGraphicsOutputModeInformation {
    /// @brief Structure version (zero in `UEFI` 2.10).
    uint32_t version;
    /// @brief Visible horizontal width in pixels.
    uint32_t horizontalResolution;
    /// @brief Visible vertical height in pixels.
    uint32_t verticalResolution;
    /// @brief Linear pixel channel format.
    EfiGraphicsPixelFormat pixelFormat;
    /// @brief Optional bitmask descriptor for `PixelBitMask`.
    EfiPixelBitmask pixelInformation;
    /// @brief Scan-line stride in 32-bit pixels.
    uint32_t pixelsPerScanLine;
};
/// @brief Active `GOP` mode descriptor exposed by firmware.
/// @satisfies VICTORIOS-BOOT-002-05
struct EfiGraphicsOutputProtocolMode {
    /// @brief Total number of firmware graphics modes.
    uint32_t maxMode;
    /// @brief Zero-based index of the active graphics mode.
    uint32_t mode;
    /// @brief Pointer to mode geometry information for the active mode.
    EfiGraphicsOutputModeInformation* info;
    /// @brief Byte size of the active mode information structure.
    uint64_t sizeOfInfo;
    /// @brief Physical base address of the linear framebuffer.
    EfiPhysicalAddress frameBufferBase;
    /// @brief Byte span of the linear framebuffer aperture.
    uint64_t frameBufferSize;
};
/// @brief Subset of `EFI_GRAPHICS_OUTPUT_PROTOCOL` for framebuffer discovery.
/// @satisfies VICTORIOS-BOOT-002-05
struct EfiGraphicsOutputProtocol {
    /// @brief Query geometry metadata for a numbered graphics mode.
    EfiStatus(EFI_ABI* queryMode)(EfiGraphicsOutputProtocol* self, uint32_t modeNumber, uint64_t* sizeOfInfo,
        EfiGraphicsOutputModeInformation** info);
    /// @brief Switch firmware output to the specified graphics mode index.
    EfiStatus(EFI_ABI* setMode)(EfiGraphicsOutputProtocol* self, uint32_t modeNumber);
    /// @brief Firmware block-transfer pointer (unused).
    void* blt;
    /// @brief Active graphics mode state pointer.
    EfiGraphicsOutputProtocolMode* mode;
};
/// @brief Subset of `EFI_RNG_PROTOCOL` for boot-time hardware entropy collection.
/// @satisfies VICTORIOS-BOOT-002-05
struct EfiRngProtocol {
    /// @brief Query supported random number generation algorithms.
    EfiStatus(EFI_ABI* getInfo)(EfiRngProtocol* self, uint64_t* rngAlgorithmListSize, EfiGuid* rngAlgorithmList);
    /// @brief Fill `rngValue` with `rngValueLength` random bytes.
    EfiStatus(EFI_ABI* getRng)(
        EfiRngProtocol* self, const EfiGuid* rngAlgorithm, uint64_t rngValueLength, uint8_t* rngValue);
};
/// @brief Entry in the UEFI System Configuration Table array.
/// @satisfies VICTORIOS-BOOT-002-05
struct EfiConfigurationTable {
    /// @brief Vendor GUID that identifies the configuration table format.
    EfiGuid vendorGuid;
    /// @brief Physical pointer to the configuration table payload.
    void* vendorTable;
};
/// @brief Allocation strategy for BootServices::allocatePages.
/// @satisfies VICTORIOS-BOOT-002-05
enum class EfiAllocateType : uint32_t {
    /// @brief Allocate any available pages.
    AllocateAnyPages = 0U,
    /// @brief Allocate pages below the given physical address.
    AllocateMaxAddress = 1U,
    /// @brief Allocate pages at the exact physical address.
    AllocateAddress = 2U
};
/// @brief UEFI memory type classification values.
/// @satisfies VICTORIOS-BOOT-002-05
enum class EfiMemoryType : uint32_t {
    /// @brief Unusable firmware-reserved memory.
    ReservedMemoryType = 0U,
    /// @brief UEFI loader executable code.
    LoaderCode = 1U,
    /// @brief UEFI loader data allocations, including the loaded kernel image.
    LoaderData = 2U,
    /// @brief Boot Services code that the OS can reclaim after ExitBootServices.
    BootServicesCode = 3U,
    /// @brief Boot Services data that the OS can reclaim after ExitBootServices.
    BootServicesData = 4U,
    /// @brief Runtime Services code that stays active after boot.
    RuntimeServicesCode = 5U,
    /// @brief Runtime Services data that stays active after boot.
    RuntimeServicesData = 6U,
    /// @brief Free conventional physical Random Access Memory (RAM).
    ConventionalMemory = 7U,
    /// @brief Hardware-defective memory.
    UnusableMemory = 8U,
    /// @brief Advanced Configuration and Power Interface (ACPI) tables that the OS can reclaim after initialisation.
    AcpiReclaimMemory = 9U,
    /// @brief ACPI Non-Volatile Storage (NVS) memory.
    AcpiMemoryNvs = 10U,
    /// @brief Memory-Mapped Input/Output (MMIO) region.
    MemoryMappedIo = 11U,
    /// @brief MMIO port space.
    MemoryMappedIoPortSpace = 12U,
    /// @brief Processor Abstraction Layer (PAL) reserved memory.
    PalCode = 13U,
    /// @brief Byte-addressable persistent memory.
    PersistentMemory = 14U
};
/// @brief Standard header at the start of all UEFI specification tables.
/// @satisfies VICTORIOS-BOOT-002-06
struct EfiTableHeader {
    /// @brief 64-bit signature that identifies the table type.
    uint64_t signature;
    /// @brief UEFI specification revision of this table.
    uint32_t revision;
    /// @brief Total size of the table in bytes.
    uint32_t headerSize;
    /// @brief Cyclic Redundancy Check 32-bit (CRC32) checksum of the table.
    uint32_t crc32;
    /// @brief Reserved zero field.
    uint32_t reserved;
};
/// @brief Memory range descriptor that BootServices::getMemoryMap returns.
/// @satisfies VICTORIOS-BOOT-002-06
struct EfiMemoryDescriptor {
    /// @brief UEFI memory type classification.
    uint32_t type;
    /// @brief Explicit padding that aligns physicalStart on an 8-byte boundary.
    uint32_t pad;
    /// @brief Starting physical byte address of the descriptor.
    EfiPhysicalAddress physicalStart;
    /// @brief Starting virtual byte address of the descriptor.
    EfiVirtualAddress virtualStart;
    /// @brief Number of 4 kB pages in this descriptor.
    uint64_t numberOfPages;
    /// @brief Caching and protection attribute bitmask.
    uint64_t attribute;
};
/// @brief Subset of EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL for early loader diagnostics.
/// @satisfies VICTORIOS-BOOT-002-06
struct EfiSimpleTextOutputProtocol {
    /// @brief Function pointer that resets the console output device.
    EfiStatus(EFI_ABI* reset)(EfiSimpleTextOutputProtocol* self, bool extendedVerification);
    /// @brief Function pointer that prints a null-terminated 16-bit Unicode Transformation Format (UTF-16) string.
    EfiStatus(EFI_ABI* outputString)(EfiSimpleTextOutputProtocol* self, const char16_t* string);
};
struct EfiFileProtocol;
/// @brief Subset of EFI_FILE_PROTOCOL that opens, sizes, reads, and closes files.
/// @satisfies VICTORIOS-BOOT-002-06
struct EfiFileProtocol {
    /// @brief Protocol revision number.
    uint64_t revision;
    /// @brief Open a child file or directory relative to this handle.
    EfiStatus(EFI_ABI* open)(EfiFileProtocol* self, EfiFileProtocol** newHandle, const char16_t* fileName,
        uint64_t openMode, uint64_t attributes);
    /// @brief Close this file handle.
    EfiStatus(EFI_ABI* close)(EfiFileProtocol* self);
    /// @brief Delete and close this file handle.
    void* del;
    /// @brief Read bytes from the current position into a caller buffer.
    EfiStatus(EFI_ABI* read)(EfiFileProtocol* self, uint64_t* bufferSize, void* buffer);
    /// @brief Write bytes to the file (unused).
    void* write;
    /// @brief Query the current byte offset inside the file.
    EfiStatus(EFI_ABI* getPosition)(EfiFileProtocol* self, uint64_t* position);
    /// @brief Seek to a byte offset or kEfiFileEndPosition.
    EfiStatus(EFI_ABI* setPosition)(EfiFileProtocol* self, uint64_t position);
};
/// @brief Subset of EFI_SIMPLE_FILE_SYSTEM_PROTOCOL that gives root volume access.
/// @satisfies VICTORIOS-BOOT-002-06
struct EfiSimpleFileSystemProtocol {
    /// @brief Protocol revision number.
    uint64_t revision;
    /// @brief Open the root directory of the File Allocation Table (FAT) EFI System Partition (ESP).
    EfiStatus(EFI_ABI* openVolume)(EfiSimpleFileSystemProtocol* self, EfiFileProtocol** root);
};
struct EfiBootServices;
struct EfiSystemTable;
/// @brief Subset of EFI_LOADED_IMAGE_PROTOCOL that exposes the boot device handle.
/// @satisfies VICTORIOS-BOOT-002-06
struct EfiLoadedImageProtocol {
    /// @brief Protocol revision number.
    uint32_t revision;
    /// @brief Parent image handle.
    EfiHandle parentHandle;
    /// @brief Pointer to the UEFI system table.
    EfiSystemTable* systemTable;
    /// @brief Handle of the storage device that holds this loaded image.
    EfiHandle deviceHandle;
};
/// @brief UEFI Boot Services table aligned to the UEFI 2.10 x86_64 slot layout.
/// @satisfies VICTORIOS-BOOT-002-06
struct EfiBootServices {
    /// @brief Standard UEFI table header.
    EfiTableHeader hdr;
    /// @brief Raise task priority level.
    void* raiseTpl;
    /// @brief Restore task priority level.
    void* restoreTpl;
    /// @brief Allocate physical 4 kB pages.
    EfiStatus(EFI_ABI* allocatePages)(
        EfiAllocateType type, EfiMemoryType memoryType, uint64_t pages, EfiPhysicalAddress* memory);
    /// @brief Free previously allocated physical pages.
    EfiStatus(EFI_ABI* freePages)(EfiPhysicalAddress memory, uint64_t pages);
    /// @brief Retrieve the firmware physical memory map and current map key.
    EfiStatus(EFI_ABI* getMemoryMap)(uint64_t* memoryMapSize, EfiMemoryDescriptor* memoryMap, uint64_t* mapKey,
        uint64_t* descriptorSize, uint32_t* descriptorVersion);
    /// @brief Allocate bytes from the UEFI Boot Services memory pool.
    EfiStatus(EFI_ABI* allocatePool)(EfiMemoryType poolType, uint64_t size, void** buffer);
    /// @brief Free a UEFI pool allocation.
    EfiStatus(EFI_ABI* freePool)(void* buffer);
    /// @brief Event creation service (unused).
    void* createEvent;
    /// @brief Timer configuration service (unused).
    void* setTimer;
    /// @brief Event wait service (unused).
    void* waitForEvent;
    /// @brief Event signal service (unused).
    void* signalEvent;
    /// @brief Event close service (unused).
    void* closeEvent;
    /// @brief Event check service (unused).
    void* checkEvent;
    /// @brief Protocol installation service (unused).
    void* installProtocolInterface;
    /// @brief Protocol reinstallation service (unused).
    void* reinstallProtocolInterface;
    /// @brief Protocol uninstallation service (unused).
    void* uninstallProtocolInterface;
    /// @brief Query a protocol interface on an existing UEFI handle.
    EfiStatus(EFI_ABI* handleProtocol)(EfiHandle handle, const EfiGuid* protocol, void** interfacePtr);
    /// @brief Reserved slot in UEFI Boot Services table.
    void* reserved;
    /// @brief Protocol notification registration (unused).
    void* registerProtocolNotify;
    /// @brief Handle search service (unused).
    void* locateHandle;
    /// @brief Device path search service (unused).
    void* locateDevicePath;
    /// @brief Configuration table installation (unused).
    void* installConfigurationTable;
    /// @brief Image load service (unused).
    void* loadImage;
    /// @brief Image start service (unused).
    void* startImage;
    /// @brief Exit loaded image (unused).
    void* exit;
    /// @brief Unload image (unused).
    void* unloadImage;
    /// @brief Stop UEFI Boot Services and pass platform control to the Operating System (OS) kernel.
    EfiStatus(EFI_ABI* exitBootServices)(EfiHandle imageHandle, uint64_t mapKey);
    /// @brief Return a monotonically increasing count (unused).
    void* getNextMonotonicCount;
    /// @brief Stall processor execution (unused).
    void* stall;
    /// @brief Configure firmware watchdog timer (unused).
    void* setWatchdogTimer;
    /// @brief Connect drivers to a controller handle (unused).
    void* connectController;
    /// @brief Disconnect drivers from a controller handle (unused).
    void* disconnectController;
    /// @brief Open a protocol interface on a handle (unused).
    void* openProtocol;
    /// @brief Close a protocol interface on a handle (unused).
    void* closeProtocol;
    /// @brief Query protocol open information (unused).
    void* openProtocolInformation;
    /// @brief List protocols installed on a handle (unused).
    void* protocolsPerHandle;
    /// @brief Locate handles supporting a protocol.
    EfiStatus(EFI_ABI* locateHandleBuffer)(
        uint32_t searchType, const EfiGuid* protocol, void* searchKey, uint64_t* noHandles, EfiHandle** buffer);
    /// @brief Return the first protocol instance matching `protocol`.
    EfiStatus(EFI_ABI* locateProtocol)(const EfiGuid* protocol, void* registration, void** interfacePtr);
};
/// @brief Top-level UEFI System Table for efiMain.
/// @satisfies VICTORIOS-BOOT-002-06
struct EfiSystemTable {
    /// @brief Standard UEFI table header.
    EfiTableHeader hdr;
    /// @brief Firmware vendor UTF-16 string.
    const char16_t* firmwareVendor;
    /// @brief Firmware vendor revision.
    uint32_t firmwareRevision;
    /// @brief Console input handle.
    EfiHandle consoleInHandle;
    /// @brief Console input protocol pointer.
    void* conIn;
    /// @brief Console output handle.
    EfiHandle consoleOutHandle;
    /// @brief Standard text output protocol pointer.
    EfiSimpleTextOutputProtocol* conOut;
    /// @brief Standard error handle.
    EfiHandle standardErrorHandle;
    /// @brief Standard error text output protocol pointer.
    EfiSimpleTextOutputProtocol* stdErr;
    /// @brief UEFI Runtime Services table pointer.
    void* runtimeServices;
    /// @brief UEFI Boot Services table pointer.
    EfiBootServices* bootServices;
    /// @brief Count of entries in configurationTable.
    uint64_t numberOfTableEntries;
    /// @brief Array of firmware configuration table descriptors.
    const EfiConfigurationTable* configurationTable;
};
static_assert(offsetof(EfiBootServices, allocatePages) == 40U, "UEFI AllocatePages offset mismatch");
static_assert(offsetof(EfiBootServices, getMemoryMap) == 56U, "UEFI GetMemoryMap offset mismatch");
static_assert(offsetof(EfiBootServices, allocatePool) == 64U, "UEFI AllocatePool offset mismatch");
static_assert(offsetof(EfiBootServices, handleProtocol) == 152U, "UEFI HandleProtocol offset mismatch");
static_assert(offsetof(EfiBootServices, exitBootServices) == 232U, "UEFI ExitBootServices offset mismatch");
static_assert(offsetof(EfiBootServices, locateHandleBuffer) == 312U, "UEFI LocateHandleBuffer offset mismatch");
static_assert(offsetof(EfiBootServices, locateProtocol) == 320U, "UEFI LocateProtocol offset mismatch");
static_assert(offsetof(EfiSystemTable, conOut) == 64U, "UEFI ConOut offset mismatch");
static_assert(offsetof(EfiSystemTable, bootServices) == 96U, "UEFI BootServices offset mismatch");
static_assert(offsetof(EfiSystemTable, numberOfTableEntries) == 104U, "UEFI NumberOfTableEntries offset mismatch");
static_assert(offsetof(EfiSystemTable, configurationTable) == 112U, "UEFI ConfigurationTable offset mismatch");
static_assert(offsetof(EfiGraphicsOutputProtocolMode, frameBufferBase) == 24U, "UEFI GOP fbBase offset mismatch");
static_assert(offsetof(EfiGraphicsOutputProtocol, mode) == 24U, "UEFI GOP mode offset mismatch");
} // namespace uefi
/// @brief UEFI bootloader implementation helpers and Executable and Linkable Format (ELF) handoff logic.
/// @satisfies VICTORIOS-BOOT-002-06
/// @satisfies VICTORIOS-BOOT-002-06
extern "C" void* memcpy(void* dst, const void* src, size_t count);
extern "C" void* memset(void* dst, int value, size_t count);
namespace uefi::detail {
/// @brief Path on the Extensible Firmware Interface (EFI) System Partition (ESP) for the microkernel ELF image.
inline constexpr const char16_t* kKernelPath = u"\\EFI\\VICTORIOS\\kernel.elf";
/// @brief Path on the Extensible Firmware Interface (EFI) System Partition (ESP) for the init server ELF image.
inline constexpr const char16_t* kInitModulePath = u"\\EFI\\VICTORIOS\\init.elf";
/// @brief Path on the ESP volume for the Ring-3 client test ELF image.
inline constexpr const char16_t* kClientModulePath = u"\\EFI\\VICTORIOS\\client.elf";
/// @brief Path on the ESP volume for the Ring-3 device driver server ELF image.
inline constexpr const char16_t* kDrvModulePath = u"\\EFI\\VICTORIOS\\drv.elf";
/// @brief Path on the ESP volume for the Ring-3 `AHCI` block storage server ELF image.
inline constexpr const char16_t* kBlkModulePath = u"\\EFI\\VICTORIOS\\blk.elf";
/// @brief Path on the ESP volume for the Ring-3 Virtual File System (VFS) server ELF image.
inline constexpr const char16_t* kVfsModulePath = u"\\EFI\\VICTORIOS\\vfs.elf";
/// @brief Path on the ESP volume for the Ring-3 network stack server ELF image.
inline constexpr const char16_t* kNetModulePath = u"\\EFI\\VICTORIOS\\net.elf";
/// @brief Path on the ESP volume for the Ring-3 POSIX personality server ELF image.
inline constexpr const char16_t* kPosixModulePath = u"\\EFI\\VICTORIOS\\posix.elf";
/// @brief Path on the ESP volume for the Ring-3 Milestone 5 (M5) end-to-end verification client.
inline constexpr const char16_t* kM5ClientModulePath = u"\\EFI\\VICTORIOS\\m5client.elf";
/// @brief Path on the ESP volume for the Uniform Standard Tape Archive (USTAR) ramdisk.
inline constexpr const char16_t* kRamdiskModulePath = u"\\EFI\\VICTORIOS\\ramdisk.tar";
/// @brief Optional path on the ESP volume for the Ring-3 Iron Duke server ELF image.
/// @satisfies VICTORIOS-IRONDUKE-004-01
inline constexpr const char16_t* kIronDukeModulePath = u"\\EFI\\VICTORIOS\\ironduke.elf";
/// @brief Optional opt-in configuration path selecting Iron Duke verified rootfs boot.
/// @satisfies VICTORIOS-IRONDUKE-004-01
inline constexpr const char16_t* kIronDukeCfgPath = u"\\EFI\\VICTORIOS\\ironduke.cfg";
/// @brief Extra byte slack for the UEFI memory map buffer.
inline constexpr uint64_t kMemoryMapSlackBytes = 4096ULL;
/// @brief Maximum attempts for the GetMemoryMap and ExitBootServices handoff loop.
inline constexpr uint32_t kMaxExitRetries = 8U;
/// @brief Preallocated physical frame count for early 4-level page tables.
inline constexpr uint64_t kPageTablePoolFrames = 256ULL;
/// @brief Identity and Higher-Half Direct Map (HHDM) minimum span mapped by the loader (4 GB).
inline constexpr uint64_t kInitialMapBytes = 0x100000000ULL;
/// @brief Maximum physical span mapped by early 2 MB `HHDM` and identity tables (64 GB).
inline constexpr uint64_t kMaxHhdmMapBytes = 64ULL * 1024ULL * 1024ULL * 1024ULL;
/// @brief Maximum 32-bit physical address keeping `CR3` reachable by `ApTrampoline.S`.
inline constexpr uint64_t kMaxLowPhysicalAddress = 0xFFFFFFFFULL;
/// @brief Maximum count of loadable ELF segments tracked across ExitBootServices.
inline constexpr size_t kMaxLoadSegments = 16U;
/// @brief Count of preloaded Ring-3 boot modules on the ESP volume.
inline constexpr size_t kBootModuleSpecCount = 10U;
static_assert(kBootModuleSpecCount + 2U <= victorios::boot::kMaxBootModules, "BootInfo v6 module table overflow");
/// @brief Model-Specific Register (MSR) index for IA32_EFER.
inline constexpr uint32_t kMsrEfer = 0xC0000080U;
/// @brief No-Execute Enable (NXE) bit inside IA32_EFER (bit 11).
inline constexpr uint64_t kEferNxeBit = 1ULL << 11U;
/// @brief Function pointer type of kernel _start with the System V AMD64 Application Binary Interface (ABI).
using KernelEntryFn = void(__attribute__((sysv_abi)) *)(const victorios::boot::BootInfo*);
/// @brief Convert a 64-bit byte address to a typed pointer value.
/// @tparam T Target pointer type.
/// @param address Raw 64-bit address value.
/// @return Pointer of type `T` for `address`.
/// @satisfies VICTORIOS-BOOT-002-07
template <typename T> inline T addressToPointer(uint64_t address) noexcept
{
    return __builtin_bit_cast(T, address);
}
/// @brief Convert a pointer value to a 64-bit unsigned address.
/// @param pointer Pointer to convert.
/// @return Raw 64-bit address of `pointer`.
/// @satisfies VICTORIOS-BOOT-002-07
inline uint64_t pointerToAddress(const void* pointer) noexcept
{
    return __builtin_bit_cast(uint64_t, pointer);
}
/// @brief Descriptor saving PT_LOAD virtual bounds and flags before freeing the ELF buffer.
/// @satisfies VICTORIOS-BOOT-002-07
struct LoadSegmentDesc {
    /// @brief Segment virtual start address from Elf64ProgramHeader::vaddr.
    uint64_t vaddr { 0ULL };
    /// @brief Segment memory span in bytes from Elf64ProgramHeader::memsz.
    uint64_t memsz { 0ULL };
    /// @brief Segment permission flags from Elf64ProgramHeader::flags.
    uint32_t flags { 0U };
};
/// @brief Contiguous physical byte range described by base address and length.
/// @satisfies VICTORIOS-BOOT-002-07
struct PhysicalRange {
    /// @brief Starting physical byte address of the range.
    uint64_t base { 0ULL };
    /// @brief Length of the range in bytes.
    uint64_t length { 0ULL };
};
/// @brief Static mapping from an ESP module path to its boot module name.
/// @satisfies VICTORIOS-BOOT-002-07
struct ModuleSpec {
    /// @brief UTF-16 file path on the boot ESP volume.
    const char16_t* path;
    /// @brief Short ASCII module name stored in BootModule.
    const char* name;
};
/// @brief Preconfigured Ring-3 boot modules loaded from the ESP volume.
inline constexpr ModuleSpec kBootModuleSpecs[kBootModuleSpecCount] = {
    { kInitModulePath, "init.elf" },
    { kClientModulePath, "client.elf" },
    { kDrvModulePath, "drv.elf" },
    { kBlkModulePath, "blk.elf" },
    { kVfsModulePath, "vfs.elf" },
    { kNetModulePath, "net.elf" },
    { kPosixModulePath, "posix.elf" },
    { u"\\EFI\\VICTORIOS\\svc.elf", "svc.elf" },
    { kM5ClientModulePath, "m5client.elf" },
    { kRamdiskModulePath, "ramdisk.tar" },
};
/// @brief Parameters required to build early 4-level kernel page tables.
/// @satisfies VICTORIOS-BOOT-002-07
struct PageTableBuildConfig {
    /// @brief Physical base address of the preallocated page-table frame pool.
    uint64_t poolBase { 0ULL };
    /// @brief Physical base address of the loaded kernel image.
    uint64_t kernelPhysBase { 0ULL };
    /// @brief Virtual base address of the loaded kernel image.
    uint64_t virtualStart { 0ULL };
    /// @brief Array of loadable kernel segment descriptors.
    const LoadSegmentDesc* segments { nullptr };
    /// @brief Count of valid entries in `segments`.
    size_t segmentCount { 0U };
    /// @brief Physical byte span mapped into identity and HHDM regions.
    uint64_t hhdmMapBytes { 0ULL };
};
/// @brief View over the raw UEFI memory map buffer and descriptor stride.
/// @satisfies VICTORIOS-BOOT-002-07
struct UefiMemoryMapView {
    /// @brief Pointer to the raw byte buffer from GetMemoryMap.
    const uint8_t* buffer { nullptr };
    /// @brief Valid byte size of `buffer`.
    uint64_t size { 0ULL };
    /// @brief Byte stride between consecutive EfiMemoryDescriptor records.
    uint64_t descriptorSize { 0ULL };
};
/// @brief Mutable accumulator collecting normalised memory regions and usable byte totals.
/// @satisfies VICTORIOS-BOOT-002-07
struct RegionAccumulator {
    /// @brief Destination array of normalised memory regions.
    victorios::boot::MemoryRegion* regions { nullptr };
    /// @brief Count of populated entries in `regions`.
    uint32_t count { 0U };
    /// @brief Cumulative sum of `MemoryKind::Usable` bytes.
    uint64_t usableBytes { 0ULL };
    /// @brief Append one memory region when capacity permits and update usable totals.
    /// @param range Physical base address and byte length of the region.
    /// @param kind Normalised memory classification.
    void append(PhysicalRange range, victorios::boot::MemoryKind kind) noexcept
    {
        if ((range.length == 0ULL) || (count >= victorios::boot::kMaxMemoryRegions))
            return;
        regions[count++] = victorios::boot::MemoryRegion {
            .baseAddress = range.base,
            .lengthBytes = range.length,
            .kind        = kind,
            .reserved    = 0U,
        };
        if (kind == victorios::boot::MemoryKind::Usable)
            usableBytes += range.length;
    }
};
/// @brief Physical layout and metadata needed to populate BootInfo.
/// @satisfies VICTORIOS-BOOT-002-07
struct BootHandoffParams {
    /// @brief Destination BootInfo structure.
    victorios::boot::BootInfo* bootInfo { nullptr };
    /// @brief Physical array of kMaxMemoryRegions entries.
    victorios::boot::MemoryRegion* regions { nullptr };
    /// @brief Raw UEFI memory map view.
    UefiMemoryMapView memoryMap {};
    /// @brief Physical range of the loaded kernel image.
    PhysicalRange kernelPhys {};
    /// @brief Virtual base address of the loaded kernel image.
    uint64_t kernelVirtStart { 0ULL };
    /// @brief Physical range of the early page-table frame pool.
    PhysicalRange ptPool {};
    /// @brief Physical base address of the root Page Map Level 4 (PML4) table.
    uint64_t pml4Phys { 0ULL };
    /// @brief Physical address of the Advanced Configuration and Power Interface (ACPI) 2.0 Root System Description
    /// Pointer (RSDP) table.
    uint64_t acpiRsdpPhys { 0ULL };
    /// @brief Physical array of preloaded BootModule entries.
    const victorios::boot::BootModule* modules { nullptr };
    /// @brief Count of valid entries in `modules`.
    uint32_t moduleCount { 0U };
    /// @brief Pointer to the 32-byte boot entropy buffer.
    const uint8_t* bootEntropy { nullptr };
    /// @brief Optional validated `GOP` linear framebuffer geometry.
    victorios::boot::FramebufferInfo framebuffer {};
    /// @brief Pre-boot `RAM` screening summary and persisted bad-frame list.
    victorios::boot::BootBadRamSummary badRam {};
};
/// @brief Loaded kernel image bounds, entry point, and segment descriptors.
/// @satisfies VICTORIOS-BOOT-002-07
struct LoadedKernelImage {
    /// @brief Physical base address of the loaded kernel pages.
    EfiPhysicalAddress physBase { 0ULL };
    /// @brief Virtual base address of the loaded kernel image.
    uint64_t virtualStart { 0ULL };
    /// @brief Page-aligned byte size of the loaded kernel image.
    uint64_t sizeBytes { 0ULL };
    /// @brief Virtual entry point address of the kernel.
    uint64_t entryAddress { 0ULL };
    /// @brief Loadable ELF segment descriptors.
    LoadSegmentDesc segments[kMaxLoadSegments] {};
    /// @brief Count of valid entries in `segments`.
    size_t segmentCount { 0U };
};
/// @brief Preallocated UEFI memory buffers retained across ExitBootServices.
/// @satisfies VICTORIOS-BOOT-002-08
struct BootHandoffBuffers {
    /// @brief Physical base address of the early page-table frame pool.
    EfiPhysicalAddress ptPoolBase { 0ULL };
    /// @brief Allocated BootInfo structure pointer.
    victorios::boot::BootInfo* bootInfo { nullptr };
    /// @brief Allocated MemoryRegion array pointer.
    victorios::boot::MemoryRegion* regions { nullptr };
    /// @brief Allocated GetMemoryMap scratch buffer pointer.
    void* mapBuffer { nullptr };
    /// @brief Byte capacity of `mapBuffer`.
    uint64_t mapCapacity { 0ULL };
};
/// @brief Final handoff state passed into the no-return kernel transfer step.
/// @satisfies VICTORIOS-BOOT-002-08
struct KernelTransferContext {
    /// @brief Loaded kernel image descriptor.
    LoadedKernelImage kernel {};
    /// @brief Preallocated handoff buffers.
    BootHandoffBuffers buffers {};
    /// @brief Final UEFI memory map captured before ExitBootServices.
    UefiMemoryMapView memoryMap {};
    /// @brief Physical address of the ACPI 2.0 RSDP table.
    uint64_t acpiRsdpPhys { 0ULL };
    /// @brief Preloaded boot modules array.
    const victorios::boot::BootModule* modules { nullptr };
    /// @brief Count of valid boot modules.
    uint32_t moduleCount { 0U };
    /// @brief Boot entropy bytes mixed with the UEFI map key.
    uint8_t bootEntropy[victorios::boot::kBootEntropyBytes] {};
    /// @brief Optional validated `GOP` linear framebuffer geometry.
    victorios::boot::FramebufferInfo framebuffer {};
    /// @brief Pre-boot `RAM` screening summary and persisted bad-frame list.
    victorios::boot::BootBadRamSummary badRam {};
};
/// @brief Bump-allocating page-table frame backend backed by a preallocated UEFI frame pool.
/// @satisfies VICTORIOS-BOOT-002-08
struct BootPageBackend {
    /// @brief Base physical address of the preallocated page-table frame pool.
    uint64_t poolBase { 0ULL };
    /// @brief Total number of 4 kB frames in the pool.
    uint64_t totalFrames { 0ULL };
    /// @brief Index of the next free frame in the pool.
    uint64_t nextFrame { 0ULL };
    /// @brief Allocate and zero one 4 kB physical frame from the preallocated pool.
    /// @return Physical byte address of the zeroed frame, or zero when exhausted.
    uint64_t allocateZeroedFrame() noexcept
    {
        if (nextFrame >= totalFrames)
            return 0ULL;
        const uint64_t phys = poolBase + nextFrame * victorios::mm::kPageSize4K;
        ++nextFrame;
        memset(addressToPointer<void*>(phys), 0, victorios::mm::kPageSize4K);
        return phys;
    }
    /// @brief Ignore frame release during monotonic early UEFI page table construction.
    /// @param phys Unused physical frame address.
    /// @return True when phys is non-zero.
    bool freeFrame(uint64_t phys) const noexcept
    {
        return phys != 0ULL;
    }
    /// @brief Identity-translate a physical frame address while UEFI identity mapping is active.
    /// @param phys Physical frame address.
    /// @return Direct pointer to phys.
    void* physToVirt(uint64_t phys) const noexcept
    {
        return addressToPointer<void*>(phys);
    }
};
static_assert(victorios::mm::PageFrameBackend<BootPageBackend>);
/// @brief Classify a UEFI memory type into VictoriOS `MemoryKind`.
/// @param efiType Raw firmware memory descriptor type.
/// @return Classified VictoriOS memory region kind.
victorios::boot::MemoryKind classifyMemory(uint32_t efiType) noexcept;
/// @brief Read one UEFI memory descriptor safely from a byte buffer.
/// @param mapBuffer Firmware memory map buffer.
/// @param offset Byte offset within `mapBuffer`.
/// @return Copied memory descriptor record.
EfiMemoryDescriptor readMemoryDescriptor(const uint8_t* mapBuffer, uint64_t offset) noexcept;
/// @brief Compute aligned highest physical span requiring `HHDM` and identity mapping.
/// @param mapView Captured firmware memory map view.
/// @return Byte span rounded up to 2 MB boundaries.
uint64_t computeHighestMappedPhysical(const UefiMemoryMapView& mapView) noexcept;
/// @brief Build early 4-level identity, `HHDM`, and kernel page tables below 4 GB.
/// @param config Page-table pool and kernel segment mapping configuration.
/// @return Physical address of the root `PML4` table, or zero on failure.
uint64_t buildKernelPageTables(const PageTableBuildConfig& config) noexcept;
/// @brief Gather hardware and firmware boot entropy for kernel `CSPRNG` seeding.
/// @param bs Active UEFI boot services pointer.
/// @param outEntropy Output entropy buffer.
void collectBootEntropy(EfiBootServices* bs, uint8_t outEntropy[victorios::boot::kBootEntropyBytes]) noexcept;
/// @brief Populate the `BootInfo` handoff structure before the kernel jump.
/// @param params Captured memory map, modules, `RSDP`, and entropy parameters.
void populateBootInfo(const BootHandoffParams& params) noexcept;
/// @brief Load persisted `badram.conf`, pin unusable pages, and screen free RAM before loading `kernel.elf`.
/// @param imageHandle Handle of this BOOTX64.EFI application image.
/// @param systemTable Pointer to the firmware UEFI System Table.
/// @param outSummary Output pre-boot screening summary populated for `BootInfo`.
void runUefiBadRamPreScan(
    EfiHandle imageHandle, EfiSystemTable* systemTable, victorios::boot::BootBadRamSummary& outSummary) noexcept;

/// @brief Probe `\EFI\VICTORIOS\ironduke.cfg` and emit `4096 B` `ironduke.boot` when selected.
/// @param imageHandle Handle of this BOOTX64.EFI application image.
/// @param systemTable Pointer to the firmware UEFI System Table.
/// @param bootModules Preallocated `BootModule` array bounded by `kMaxBootModules`.
/// @param moduleCount Active count of entries in `bootModules`, incremented on success.
/// @return `kEfiSuccess` when absent or verified, or `kEfiErrorMask` on fail-closed halt.
/// @satisfies VICTORIOS-IRONDUKE-004-01
EfiStatus tryLoadIronDukeBoot(EfiHandle imageHandle, EfiSystemTable* systemTable,
    victorios::boot::BootModule* bootModules, uint32_t& moduleCount) noexcept;
} // namespace uefi::detail
