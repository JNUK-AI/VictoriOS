#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Minimal freestanding Unified Extensible Firmware Interface (UEFI) 2.10 x86_64 Application Binary Interface (ABI) types.
namespace victorios::uefi {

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

/// @brief 128-bit UEFI Globally Unique Identifier (GUID).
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
inline constexpr EfiGuid kLoadedImageProtocolGuid {
    0x5B1B31A1U, 0x9562U, 0x11D2U, { 0x8EU, 0x3FU, 0x00U, 0xA0U, 0xC9U, 0x69U, 0x72U, 0x3BU }
};

/// @brief GUID that identifies EFI_SIMPLE_FILE_SYSTEM_PROTOCOL.
inline constexpr EfiGuid kSimpleFileSystemProtocolGuid {
    0x964E5B22U, 0x6459U, 0x11D2U, { 0x8EU, 0x39U, 0x00U, 0xA0U, 0xC9U, 0x69U, 0x72U, 0x3BU }
};

/// @brief GUID that identifies the Advanced Configuration and Power Interface (ACPI) 2.0 Root System Description Pointer (RSDP) table.
inline constexpr EfiGuid kAcpi20TableGuid {
    0x8868E871U, 0xE4F1U, 0x11D3U, { 0xBCU, 0x22U, 0x00U, 0x80U, 0xC7U, 0x3CU, 0x88U, 0x81U }
};

/// @brief GUID that identifies `EFI_RNG_PROTOCOL`.
inline constexpr EfiGuid kRngProtocolGuid {
    0x3152BCA5U, 0xEADEU, 0x433DU, { 0x86U, 0x2EU, 0xC0U, 0x1CU, 0xDCU, 0x29U, 0x1FU, 0x44U }
};

/// @brief Subset of `EFI_RNG_PROTOCOL` for boot-time hardware entropy collection.
struct EfiRngProtocol {
    /// @brief Query supported random number generation algorithms.
    EfiStatus(EFI_ABI* getInfo)(EfiRngProtocol* self, uint64_t* rngAlgorithmListSize,
        EfiGuid* rngAlgorithmList);
    /// @brief Fill `rngValue` with `rngValueLength` random bytes.
    EfiStatus(EFI_ABI* getRng)(EfiRngProtocol* self, const EfiGuid* rngAlgorithm,
        uint64_t rngValueLength, uint8_t* rngValue);
};

/// @brief Entry in the UEFI System Configuration Table array.
struct EfiConfigurationTable {
    /// @brief Vendor GUID that identifies the configuration table format.
    EfiGuid vendorGuid;
    /// @brief Physical pointer to the configuration table payload.
    void* vendorTable;
};

/// @brief Allocation strategy for BootServices::allocatePages.
enum class EfiAllocateType : uint32_t {
    /// @brief Allocate any available pages.
    AllocateAnyPages = 0U,
    /// @brief Allocate pages below the given physical address.
    AllocateMaxAddress = 1U,
    /// @brief Allocate pages at the exact physical address.
    AllocateAddress = 2U
};

/// @brief UEFI memory type classification values.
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
    /// @brief Advanced Configuration and Power Interface (ACPI) tables that the OS can reclaim after initialization.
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
struct EfiMemoryDescriptor {
    /// @brief UEFI memory type classification.
    uint32_t type;
    /// @brief Explicit padding that aligns physicalStart on an 8-byte boundary.
    uint32_t pad;
    /// @brief Starting physical byte address of the descriptor.
    EfiPhysicalAddress physicalStart;
    /// @brief Starting virtual byte address of the descriptor.
    EfiVirtualAddress virtualStart;
    /// @brief Number of 4 KiB pages in this descriptor.
    uint64_t numberOfPages;
    /// @brief Caching and protection attribute bitmask.
    uint64_t attribute;
};

/// @brief Subset of EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL for early loader diagnostics.
struct EfiSimpleTextOutputProtocol {
    /// @brief Function pointer that resets the console output device.
    EfiStatus(EFI_ABI* reset)(EfiSimpleTextOutputProtocol* self, bool extendedVerification);
    /// @brief Function pointer that prints a null-terminated 16-bit Unicode Transformation Format (UTF-16) string.
    EfiStatus(EFI_ABI* outputString)(EfiSimpleTextOutputProtocol* self, const char16_t* string);
};

struct EfiFileProtocol;

/// @brief Subset of EFI_FILE_PROTOCOL that opens, sizes, reads, and closes files.
struct EfiFileProtocol {
    /// @brief Protocol revision number.
    uint64_t revision;
    /// @brief Open a child file or directory relative to this handle.
    EfiStatus(EFI_ABI* open)(EfiFileProtocol* self, EfiFileProtocol** newHandle,
        const char16_t* fileName, uint64_t openMode, uint64_t attributes);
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
struct EfiSimpleFileSystemProtocol {
    /// @brief Protocol revision number.
    uint64_t revision;
    /// @brief Open the root directory of the File Allocation Table (FAT) EFI System Partition (ESP).
    EfiStatus(EFI_ABI* openVolume)(EfiSimpleFileSystemProtocol* self, EfiFileProtocol** root);
};

struct EfiBootServices;
struct EfiSystemTable;

/// @brief Subset of EFI_LOADED_IMAGE_PROTOCOL that exposes the boot device handle.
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
struct EfiBootServices {
    /// @brief Standard UEFI table header.
    EfiTableHeader hdr;
    /// @brief Raise task priority level.
    void* raiseTpl;
    /// @brief Restore task priority level.
    void* restoreTpl;
    /// @brief Allocate physical 4 KiB pages.
    EfiStatus(EFI_ABI* allocatePages)(EfiAllocateType type, EfiMemoryType memoryType,
        uint64_t pages, EfiPhysicalAddress* memory);
    /// @brief Free previously allocated physical pages.
    EfiStatus(EFI_ABI* freePages)(EfiPhysicalAddress memory, uint64_t pages);
    /// @brief Retrieve the firmware physical memory map and current map key.
    EfiStatus(EFI_ABI* getMemoryMap)(uint64_t* memoryMapSize, EfiMemoryDescriptor* memoryMap,
        uint64_t* mapKey, uint64_t* descriptorSize, uint32_t* descriptorVersion);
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
    /// @brief Locate handles supporting a protocol (unused).
    void* locateHandleBuffer;
    /// @brief Return the first protocol instance matching `protocol`.
    EfiStatus(EFI_ABI* locateProtocol)(const EfiGuid* protocol, void* registration,
        void** interfacePtr);
};

/// @brief Top-level UEFI System Table for efiMain.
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
static_assert(offsetof(EfiBootServices, locateProtocol) == 320U, "UEFI LocateProtocol offset mismatch");
static_assert(offsetof(EfiSystemTable, conOut) == 64U, "UEFI ConOut offset mismatch");
static_assert(offsetof(EfiSystemTable, bootServices) == 96U, "UEFI BootServices offset mismatch");
static_assert(offsetof(EfiSystemTable, numberOfTableEntries) == 104U, "UEFI NumberOfTableEntries offset mismatch");
static_assert(offsetof(EfiSystemTable, configurationTable) == 112U, "UEFI ConfigurationTable offset mismatch");

} // namespace victorios::uefi
