#pragma once

#include "victorios/hal/PortIo.hpp"

#include <stdint.h>

namespace victorios::hal {

/// @brief `PCI` configuration address IO port (`CONFIG_ADDRESS`).
inline constexpr uint16_t kPciConfigAddressPort = 0x0CF8U;

/// @brief `PCI` configuration data IO port (`CONFIG_DATA`).
inline constexpr uint16_t kPciConfigDataPort = 0x0CFCU;

/// @brief Invalid `PCI` vendor identifier indicating an empty slot.
inline constexpr uint16_t kPciInvalidVendor = 0xFFFFU;

/// @brief `PCI` configuration register offset for Vendor and Device identifiers.
inline constexpr uint8_t kPciRegVendorDevice = 0x00U;

/// @brief `PCI` configuration register offset for Command and Status fields.
inline constexpr uint8_t kPciRegCommandStatus = 0x04U;

/// @brief `PCI` configuration register offset for Revision Identifier and Class Code fields.
inline constexpr uint8_t kPciRegClassRev = 0x08U;

/// @brief `PCI` configuration register offset for Header Type and Latency fields.
inline constexpr uint8_t kPciRegHeaderType = 0x0CU;

/// @brief `PCI` configuration register offset for Base Address Register `0` (`BAR0`).
inline constexpr uint8_t kPciRegBar0 = 0x10U;

/// @brief `PCI` configuration register offset for Base Address Register `1` (`BAR1`).
inline constexpr uint8_t kPciRegBar1 = 0x14U;

/// @brief `PCI` configuration register offset for Base Address Register `5` (`BAR5`).
inline constexpr uint8_t kPciRegBar5 = 0x24U;

/// @brief `PCI` Type-1 bridge register offset holding primary, secondary, and subordinate bus numbers.
inline constexpr uint8_t kPciRegBusNumbers = 0x18U;

/// @brief `PCI` configuration register offset for the Capabilities Pointer byte.
inline constexpr uint8_t kPciRegCapPtr = 0x34U;

/// @brief `PCI` configuration register offset for Interrupt Line and Pin fields.
inline constexpr uint8_t kPciRegInterrupt = 0x3CU;

/// @brief Mask extracting the `PCI` header layout type without the multi-function flag.
inline constexpr uint8_t kPciHeaderTypeMask = 0x7FU;

/// @brief `PCI` header layout type identifying a Type-1 `PCI`-to-`PCI` bridge.
inline constexpr uint8_t kPciHeaderTypeBridge = 0x01U;

/// @brief `PCI` status register bit indicating a linked capabilities list at offset `0x34`.
inline constexpr uint16_t kPciStatusCapList = static_cast<unsigned short>(1U << 4U);

/// @brief `PCI` class code identifying a mass storage controller.
inline constexpr uint8_t kPciClassStorage = 0x01U;

/// @brief `PCI` subclass code identifying a Serial Advanced Technology Attachment (`SATA`) controller.
inline constexpr uint8_t kPciSubclassSata = 0x06U;

/// @brief `PCI` programming interface identifying Advanced Host Controller Interface (`AHCI`).
inline constexpr uint8_t kPciProgIfAhci = 0x01U;

/// @brief `PCI` command register bit enabling `MMIO` space decoding.
inline constexpr uint16_t kPciCmdMemorySpace = static_cast<unsigned short>(1U << 1U);

/// @brief `PCI` command register bit enabling bus-master `DMA` transfers.
inline constexpr uint16_t kPciCmdBusMaster = static_cast<unsigned short>(1U << 2U);

/// @brief `PCI` command register bit disabling legacy `INTx` line assertion.
inline constexpr uint16_t kPciCmdInterruptDisable = static_cast<unsigned short>(1U << 10U);

/// @brief Discovered `PCI` device coordinates, identifiers, `BAR0`, and `IRQ` line.
/// @satisfies VICTORIOS-SRV-NET-001-03
struct PciDeviceLocation {
    /// @brief Zero-based `PCI` bus number.
    uint8_t bus { 0U };
    /// @brief Zero-based `PCI` slot number `[0..31]`.
    uint8_t device { 0U };
    /// @brief Zero-based `PCI` function number `[0..7]`.
    uint8_t function { 0U };
    /// @brief Assigned `PCI` interrupt request line from configuration space.
    uint8_t irqLine { 0U };
    /// @brief Hardware `PCI` interrupt pin (`0 = none`, `1 = INTA#` through `4 = INT D#`).
    uint8_t irqPin { 0U };
    /// @brief `PCI` vendor identifier.
    uint16_t vendorId { kPciInvalidVendor };
    /// @brief `PCI` device identifier.
    uint16_t deviceId { 0xFFFFU };
    /// @brief Physical base address decoded from `BAR0` (and `BAR1` for 64-bit bars).
    uint64_t bar0 { 0ULL };
    /// @brief Physical base address decoded from `BAR5`.
    uint64_t bar5 { 0ULL };
};

/// @brief Concept-parameterized `PCI` configuration space reader and scanner.
/// @tparam Io 32-bit port IO transport satisfying `PortIo32Device`.
/// @satisfies VICTORIOS-SRV-NET-001-03
template <PortIo32Device Io> class PciConfigSpace {
public:
    /// @brief Encode a `CONFIG_ADDRESS` value for `PCI` mechanism 1 access.
    /// @param bus Zero-based bus number.
    /// @param device Zero-based device slot `[0..31]`.
    /// @param function Zero-based function number `[0..7]`.
    /// @param offset Aligned byte offset in configuration space.
    /// @return Encoded 32-bit configuration address word.
    static constexpr uint32_t encodeAddress(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset) noexcept
    {
        return (1U << 31U) | (static_cast<uint32_t>(bus) << 16U) | (static_cast<uint32_t>(device & 0x1FU) << 11U)
            | (static_cast<uint32_t>(function & 0x07U) << 8U) | static_cast<uint32_t>(offset & 0xFCU);
    }

    /// @brief Read one 32-bit doubleword from `PCI` configuration space.
    /// @param bus Zero-based bus number.
    /// @param device Zero-based device slot `[0..31]`.
    /// @param function Zero-based function number `[0..7]`.
    /// @param offset Byte offset aligned to 4 bytes.
    /// @return 32-bit configuration word.
    static uint32_t readConfig32(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset) noexcept
    {
        Io::writeDword(kPciConfigAddressPort, encodeAddress(bus, device, function, offset));
        return Io::readDword(kPciConfigDataPort);
    }

    /// @brief Write one 32-bit doubleword into `PCI` configuration space.
    /// @param bus Zero-based bus number.
    /// @param device Zero-based device slot `[0..31]`.
    /// @param function Zero-based function number `[0..7]`.
    /// @param offset Byte offset aligned to 4 bytes.
    /// @param value 32-bit configuration value to write.
    static void writeConfig32(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset, uint32_t value) noexcept
    {
        Io::writeDword(kPciConfigAddressPort, encodeAddress(bus, device, function, offset));
        Io::writeDword(kPciConfigDataPort, value);
    }

    /// @brief Read the 16-bit vendor identifier for a `PCI` function.
    /// @param bus Zero-based bus number.
    /// @param device Zero-based device slot `[0..31]`.
    /// @param function Zero-based function number `[0..7]`.
    /// @return 16-bit vendor identifier, or `0xFFFF` when absent.
    static uint16_t readVendorId(uint8_t bus, uint8_t device, uint8_t function) noexcept
    {
        return static_cast<uint16_t>(readConfig32(bus, device, function, kPciRegVendorDevice) & 0xFFFFU);
    }

    /// @brief Read the 16-bit device identifier for a `PCI` function.
    /// @param bus Zero-based bus number.
    /// @param device Zero-based device slot `[0..31]`.
    /// @param function Zero-based function number `[0..7]`.
    /// @return 16-bit device identifier.
    static uint16_t readDeviceId(uint8_t bus, uint8_t device, uint8_t function) noexcept
    {
        return static_cast<uint16_t>(readConfig32(bus, device, function, kPciRegVendorDevice) >> 16U);
    }

    /// @brief Decode one physical `MMIO` Base Address Register (`BAR`) slot `[0..5]`.
    /// @param bus Zero-based bus number.
    /// @param device Zero-based device slot `[0..31]`.
    /// @param function Zero-based function number `[0..7]`.
    /// @param barIndex Zero-based `BAR` index `[0..5]`.
    /// @return Physical `MMIO` base address, or zero for IO-space or invalid index.
    static uint64_t readBar(uint8_t bus, uint8_t device, uint8_t function, uint8_t barIndex) noexcept
    {
        if (barIndex > 5U)
            return 0ULL;
        const uint8_t reg     = static_cast<uint8_t>(kPciRegBar0 + barIndex * 4U);
        const uint32_t barLow = readConfig32(bus, device, function, reg);
        if ((barLow & 0x01U) != 0U)
            return 0ULL;
        const uint64_t lowAddr = static_cast<uint64_t>(barLow & 0xFFFFFFF0U);
        if (((barLow & 0x06U) == 0x04U) && (barIndex < 5U)) {
            const uint32_t barHigh = readConfig32(bus, device, function, static_cast<uint8_t>(reg + 4U));
            return lowAddr | (static_cast<uint64_t>(barHigh) << 32U);
        }
        return lowAddr;
    }

    /// @brief Decode the physical `MMIO` base address from `BAR0` (supporting 64-bit bars).
    /// @param bus Zero-based bus number.
    /// @param device Zero-based device slot `[0..31]`.
    /// @param function Zero-based function number `[0..7]`.
    /// @return Physical `MMIO` base address, or zero for IO-space or unprogrammed bars.
    static uint64_t readBar0(uint8_t bus, uint8_t device, uint8_t function) noexcept
    {
        return readBar(bus, device, function, 0U);
    }

    /// @brief Enable `MMIO` decoding and `DMA` bus mastering without clearing read/write-one-to-clear status bits.
    /// @param bus Zero-based bus number.
    /// @param device Zero-based device slot `[0..31]`.
    /// @param function Zero-based function number `[0..7]`.
    static void enableBusMasterAndMemory(uint8_t bus, uint8_t device, uint8_t function) noexcept
    {
        const uint32_t reg     = readConfig32(bus, device, function, kPciRegCommandStatus);
        const uint32_t cmdOnly = reg & 0x0000FFFFU;
        const uint32_t updated = cmdOnly
            | static_cast<uint32_t>(
                static_cast<unsigned int>(kPciCmdMemorySpace) | static_cast<unsigned int>(kPciCmdBusMaster));
        writeConfig32(bus, device, function, kPciRegCommandStatus, updated);
    }

    /// @brief Discover all reachable `PCI` buses using cycle-safe breadth-first bridge traversal.
    /// @param outBuses Destination array receiving unique reachable bus numbers.
    /// @param maxBuses Capacity of `outBuses`.
    /// @return Count of reachable bus numbers written to `outBuses`.
    static size_t discoverReachableBuses(uint8_t* outBuses, size_t maxBuses) noexcept
    {
        if ((outBuses == nullptr) || (maxBuses == 0U))
            return 0U;
        bool visited[256] {};
        uint8_t queue[256] {};
        size_t head    = 0U;
        size_t tail    = 0U;
        size_t written = 0U;
        visited[0]     = true;
        queue[tail++]  = 0U;
        while (head < tail) {
            const uint8_t bus = queue[head++];
            if (written < maxBuses)
                outBuses[written++] = bus;
            enqueueBridgeChildren(bus, visited, queue, tail);
        }
        return written;
    }

    /// @brief Scan bus zero for a `PCI` function matching `vendorId` and `deviceId`.
    /// @param vendorId Expected 16-bit `PCI` vendor identifier.
    /// @param deviceId Expected 16-bit `PCI` device identifier.
    /// @param outLocation Output descriptor populated when a match exists.
    /// @return True when a matching device exists on bus zero.
    static bool findDevice(uint16_t vendorId, uint16_t deviceId, PciDeviceLocation& outLocation) noexcept
    {
        return findDeviceOnBus(0U, vendorId, deviceId, outLocation);
    }

    /// @brief Scan all reachable `PCI` buses for the first function matching `vendorId` and `deviceId`.
    /// @param vendorId Expected 16-bit `PCI` vendor identifier.
    /// @param deviceId Expected 16-bit `PCI` device identifier.
    /// @param outLocation Output descriptor populated when a match exists.
    /// @return True when a matching device exists on any reachable bus.
    static bool findDeviceAllBuses(uint16_t vendorId, uint16_t deviceId, PciDeviceLocation& outLocation) noexcept
    {
        return findDevicesAllBuses(vendorId, deviceId, &outLocation, 1U) > 0U;
    }

    /// @brief Collect up to `maxCount` `PCI` functions matching `vendorId` and `deviceId` across all buses.
    /// @param vendorId Expected 16-bit `PCI` vendor identifier.
    /// @param deviceId Expected 16-bit `PCI` device identifier.
    /// @param outLocations Destination array receiving matching descriptors.
    /// @param maxCount Capacity of `outLocations`.
    /// @return Number of matching devices written to `outLocations`.
    static size_t findDevicesAllBuses(
        uint16_t vendorId, uint16_t deviceId, PciDeviceLocation* outLocations, size_t maxCount) noexcept
    {
        if ((outLocations == nullptr) || (maxCount == 0U))
            return 0U;
        uint8_t buses[256] {};
        const size_t busCount = discoverReachableBuses(buses, 256U);
        size_t found          = 0U;
        for (size_t b = 0U; (b < busCount) && (found < maxCount); ++b)
            found += collectDevicesOnBus(buses[b], vendorId, deviceId, outLocations + found, maxCount - found);
        return found;
    }

    /// @brief Scan bus zero for a `PCI` function matching class, subclass, and interface.
    /// @param classCode Expected base class code byte.
    /// @param subclass Expected subclass code byte.
    /// @param progIf Expected programming interface byte.
    /// @param outLocation Output descriptor populated when a match exists.
    /// @return True when a matching device exists on bus zero.
    static bool findDeviceByClass(
        uint8_t classCode, uint8_t subclass, uint8_t progIf, PciDeviceLocation& outLocation) noexcept
    {
        return findDeviceByClassOnBus(0U, classCode, subclass, progIf, outLocation);
    }

    /// @brief Scan all reachable `PCI` buses for a function matching class, subclass, and interface.
    /// @param classCode Expected base class code byte.
    /// @param subclass Expected subclass code byte.
    /// @param progIf Expected programming interface byte.
    /// @param outLocation Output descriptor populated when a match exists.
    /// @return True when a matching device exists on any reachable bus.
    static bool findDeviceByClassAllBuses(
        uint8_t classCode, uint8_t subclass, uint8_t progIf, PciDeviceLocation& outLocation) noexcept
    {
        uint8_t buses[256] {};
        const size_t busCount = discoverReachableBuses(buses, 256U);
        for (size_t b = 0U; b < busCount; ++b) {
            if (findDeviceByClassOnBus(buses[b], classCode, subclass, progIf, outLocation))
                return true;
        }
        return false;
    }

private:
    /// @brief Build a populated `PciDeviceLocation` descriptor for a matched function.
    /// @param bus Zero-based bus number.
    /// @param dev Zero-based slot index.
    /// @param fn Zero-based function index.
    /// @param vendor Decoded 16-bit vendor identifier.
    /// @param device Decoded 16-bit device identifier.
    /// @return Populated `PciDeviceLocation` structure.
    static PciDeviceLocation populateLocation(
        uint8_t bus, uint8_t dev, uint8_t fn, uint16_t vendor, uint16_t device) noexcept
    {
        const uint32_t irqReg = readConfig32(bus, dev, fn, kPciRegInterrupt);
        return PciDeviceLocation {
            .bus      = bus,
            .device   = dev,
            .function = fn,
            .irqLine  = static_cast<uint8_t>(irqReg & 0xFFU),
            .irqPin   = static_cast<uint8_t>((irqReg >> 8U) & 0xFFU),
            .vendorId = vendor,
            .deviceId = device,
            .bar0     = readBar0(bus, dev, fn),
            .bar5     = readBar(bus, dev, fn, 5U),
        };
    }

    /// @brief Inspect one bus for Type-1 bridges and enqueue unvisited secondary buses.
    /// @param bus Source bus number to scan.
    /// @param visited Visited bitset across all 256 bus numbers.
    /// @param queue Breadth-first bus queue buffer.
    /// @param tail Current queue write cursor updated on insertion.
    static void enqueueBridgeChildren(uint8_t bus, bool visited[256], uint8_t queue[256], size_t& tail) noexcept
    {
        for (uint8_t dev = 0U; dev < 32U; ++dev) {
            const uint32_t id0 = readConfig32(bus, dev, 0U, kPciRegVendorDevice);
            if (static_cast<uint16_t>(id0 & 0xFFFFU) == kPciInvalidVendor)
                continue;
            const uint8_t hdr0  = static_cast<uint8_t>((readConfig32(bus, dev, 0U, kPciRegHeaderType) >> 16U) & 0xFFU);
            const uint8_t maxFn = static_cast<uint8_t>(((hdr0 & 0x80U) != 0U) ? 8U : 1U);
            for (uint8_t fn = 0U; fn < maxFn; ++fn) {
                const uint32_t id = (fn == 0U) ? id0 : readConfig32(bus, dev, fn, kPciRegVendorDevice);
                if (static_cast<uint16_t>(id & 0xFFFFU) == kPciInvalidVendor)
                    continue;
                const uint8_t hdr = (fn == 0U)
                    ? hdr0
                    : static_cast<uint8_t>((readConfig32(bus, dev, fn, kPciRegHeaderType) >> 16U) & 0xFFU);
                if ((static_cast<unsigned int>(hdr) & static_cast<unsigned int>(kPciHeaderTypeMask))
                    != static_cast<unsigned int>(kPciHeaderTypeBridge))
                    continue;
                const uint8_t secBus
                    = static_cast<uint8_t>((readConfig32(bus, dev, fn, kPciRegBusNumbers) >> 8U) & 0xFFU);
                if (!visited[secBus] && (tail < 256U)) {
                    visited[secBus] = true;
                    queue[tail++]   = secBus;
                }
            }
        }
    }

    /// @brief Scan a single bus for the first matching vendor/device function.
    /// @param bus Zero-based bus number.
    /// @param vendorId Expected 16-bit vendor identifier.
    /// @param deviceId Expected 16-bit device identifier.
    /// @param outLocation Output descriptor populated on match.
    /// @return True when a match exists on `bus`.
    static bool findDeviceOnBus(
        uint8_t bus, uint16_t vendorId, uint16_t deviceId, PciDeviceLocation& outLocation) noexcept
    {
        return collectDevicesOnBus(bus, vendorId, deviceId, &outLocation, 1U) > 0U;
    }

    /// @brief Collect matching vendor/device functions on a single bus.
    /// @param bus Zero-based bus number.
    /// @param vendorId Expected 16-bit vendor identifier.
    /// @param deviceId Expected 16-bit device identifier.
    /// @param outLocations Output array receiving matching descriptors.
    /// @param maxCount Maximum descriptors to write.
    /// @return Number of matching functions written.
    static size_t collectDevicesOnBus(
        uint8_t bus, uint16_t vendorId, uint16_t deviceId, PciDeviceLocation* outLocations, size_t maxCount) noexcept
    {
        size_t found = 0U;
        for (uint8_t dev = 0U; (dev < 32U) && (found < maxCount); ++dev) {
            const uint32_t id0 = readConfig32(bus, dev, 0U, kPciRegVendorDevice);
            if (static_cast<uint16_t>(id0 & 0xFFFFU) == kPciInvalidVendor)
                continue;
            const uint32_t hdr  = readConfig32(bus, dev, 0U, kPciRegHeaderType);
            const uint8_t maxFn = static_cast<uint8_t>((((hdr >> 16U) & 0x80U) != 0U) ? 8U : 1U);
            for (uint8_t fn = 0U; (fn < maxFn) && (found < maxCount); ++fn) {
                const uint32_t id = (fn == 0U) ? id0 : readConfig32(bus, dev, fn, kPciRegVendorDevice);
                const uint16_t v  = static_cast<uint16_t>(id & 0xFFFFU);
                const uint16_t d  = static_cast<uint16_t>(id >> 16U);
                if ((v == vendorId) && (d == deviceId))
                    outLocations[found++] = populateLocation(bus, dev, fn, v, d);
            }
        }
        return found;
    }

    /// @brief Scan a single bus for a function matching class, subclass, and interface.
    /// @param bus Zero-based bus number.
    /// @param classCode Expected base class code byte.
    /// @param subclass Expected subclass code byte.
    /// @param progIf Expected programming interface byte.
    /// @param outLocation Output descriptor populated on match.
    /// @return True when a match exists on `bus`.
    static bool findDeviceByClassOnBus(
        uint8_t bus, uint8_t classCode, uint8_t subclass, uint8_t progIf, PciDeviceLocation& outLocation) noexcept
    {
        for (uint8_t dev = 0U; dev < 32U; ++dev) {
            const uint32_t id0 = readConfig32(bus, dev, 0U, kPciRegVendorDevice);
            if (static_cast<uint16_t>(id0 & 0xFFFFU) == kPciInvalidVendor)
                continue;
            const uint32_t hdr  = readConfig32(bus, dev, 0U, kPciRegHeaderType);
            const uint8_t maxFn = static_cast<uint8_t>((((hdr >> 16U) & 0x80U) != 0U) ? 8U : 1U);
            for (uint8_t fn = 0U; fn < maxFn; ++fn) {
                const uint32_t id = (fn == 0U) ? id0 : readConfig32(bus, dev, fn, kPciRegVendorDevice);
                const uint16_t v  = static_cast<uint16_t>(id & 0xFFFFU);
                if (v == kPciInvalidVendor)
                    continue;
                const uint32_t cls = readConfig32(bus, dev, fn, kPciRegClassRev);
                if ((static_cast<uint8_t>((cls >> 24U) & 0xFFU) == classCode)
                    && (static_cast<uint8_t>((cls >> 16U) & 0xFFU) == subclass)
                    && (static_cast<uint8_t>((cls >> 8U) & 0xFFU) == progIf)) {
                    outLocation = populateLocation(bus, dev, fn, v, static_cast<uint16_t>(id >> 16U));
                    return true;
                }
            }
        }
        return false;
    }
};

} // namespace victorios::hal
