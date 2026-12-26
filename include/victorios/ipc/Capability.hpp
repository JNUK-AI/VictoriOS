#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Capability access-control objects, capability tables, and synchronous messaging primitives.
namespace victorios::ipc {

/// @brief Empty capability rights bitmask granting zero permissions.
inline constexpr uint32_t kRightNone = 0U;

/// @brief Capability permission bit authorising receive or inspect operations.
inline constexpr uint32_t kRightRead = 1U << 0U;

/// @brief Capability permission bit authorising send or invoke operations.
inline constexpr uint32_t kRightWrite = 1U << 1U;

/// @brief Capability permission bit authorising delegation across CNode tables.
inline constexpr uint32_t kRightGrant = 1U << 2U;

/// @brief Combined capability rights bitmask enabling read, write, and grant permissions.
inline constexpr uint32_t kRightAll = kRightRead | kRightWrite | kRightGrant;

/// @brief Classification of kernel objects referenced by a Capability handle.
/// @satisfies VICTORIOS-SEC-CAP-001
enum class CapabilityKind : uint8_t {
    /// @brief Unpopulated capability slot holding no kernel object.
    Null = 0U,
    /// @brief Kernel scheduling thread object.
    Thread = 1U,
    /// @brief Virtual address space root object.
    AddressSpace = 2U,
    /// @brief Synchronous Inter-Process Communication (IPC) rendezvous endpoint object.
    Endpoint = 3U,
    /// @brief Physical memory frame capability object.
    MemoryFrame = 4U,
    /// @brief Hardware Interrupt Request (IRQ) delivery capability object.
    Irq = 5U,
    /// @brief Bounded x86 Input/Output (IO) port range capability object.
    IoPort = 6U
};

/// @brief Encode a base x86 IO port and contiguous port count into a capability objectId.
/// @param basePort Starting 16-bit IO port number.
/// @param count Contiguous port count (`1..65535`).
/// @return Packed 64-bit object identifier (`(basePort << 16) | count`).
/// @satisfies VICTORIOS-SEC-CAP-001
constexpr uint64_t encodeIoPortRange(uint16_t basePort, uint16_t count) noexcept
{
    return (static_cast<uint64_t>(basePort) << 16U) | static_cast<uint64_t>(count);
}

/// @brief Check whether port falls inside an encoded IO port capability range.
/// @param encoded Packed 64-bit object identifier from encodeIoPortRange().
/// @param port Candidate 16-bit IO port number.
/// @return True when port is within `[basePort, basePort + count)`.
/// @satisfies VICTORIOS-SEC-CAP-001
constexpr bool ioPortRangeContains(uint64_t encoded, uint16_t port) noexcept
{
    const uint32_t basePort = static_cast<uint32_t>((encoded >> 16U) & 0xFFFFULL);
    const uint32_t count    = static_cast<uint32_t>(encoded & 0xFFFFULL);
    const uint32_t target   = static_cast<uint32_t>(port);
    return (count > 0U) && (target >= basePort) && (target < (basePort + count));
}

/// @brief Encode a Global System Interrupt (`GSI`) number into a non-zero capability objectId.
/// @param gsi Zero-based Input/Output Advanced Programmable Interrupt Controller (`IOAPIC`) interrupt line (`0..23`).
/// @return Non-zero 64-bit capability object identifier (`gsi + 1`).
/// @satisfies VICTORIOS-SEC-CAP-001
constexpr uint64_t encodeIrqGsi(uint32_t gsi) noexcept
{
    return static_cast<uint64_t>(gsi) + 1ULL;
}

/// @brief Decode a Global System Interrupt (`GSI`) number from an IRQ capability objectId.
/// @param objectId Capability `objectId` produced by `encodeIrqGsi()`.
/// @return Decoded zero-based GSI number, or `0xFFFFFFFF` when `objectId` is zero.
/// @satisfies VICTORIOS-SEC-CAP-001
constexpr uint32_t decodeIrqGsi(uint64_t objectId) noexcept
{
    return objectId > 0ULL ? static_cast<uint32_t>(objectId - 1ULL) : 0xFFFFFFFFU;
}

/// @brief Bitmask of access permissions attached to a kernel Capability.
/// @satisfies VICTORIOS-SEC-CAP-001
struct CapabilityRights {
    /// @brief Raw permission bits composed of kRightRead, kRightWrite, and kRightGrant.
    uint32_t mask { kRightNone };

    /// @brief Check whether read permission bit is present.
    /// @return True when kRightRead is set.
    constexpr bool canRead() const noexcept
    {
        return (mask & kRightRead) != 0U;
    }

    /// @brief Check whether write permission bit is present.
    /// @return True when kRightWrite is set.
    constexpr bool canWrite() const noexcept
    {
        return (mask & kRightWrite) != 0U;
    }

    /// @brief Check whether grant permission bit is present.
    /// @return True when kRightGrant is set.
    constexpr bool canGrant() const noexcept
    {
        return (mask & kRightGrant) != 0U;
    }

    /// @brief Check whether all bits in required are present inside this rights mask.
    /// @param required Bitmask of required permissions.
    /// @return True when every bit in required is set in mask.
    constexpr bool contains(uint32_t required) const noexcept
    {
        return (mask & required) == required;
    }

    /// @brief Return a monotonically attenuated copy restricted to allowedMask.
    /// @param allowedMask Upper bound of permitted bits in the derived capability.
    /// @return Derived CapabilityRights with bits masked to mask & allowedMask.
    constexpr CapabilityRights attenuate(uint32_t allowedMask) const noexcept
    {
        return CapabilityRights { mask & (allowedMask & kRightAll) };
    }
};

/// @brief Unforgeable kernel capability descriptor binding an object identifier, rights, and badge.
/// @satisfies VICTORIOS-SEC-CAP-001
struct Capability {
    /// @brief Kernel object kind targeted by this capability.
    CapabilityKind kind { CapabilityKind::Null };
    /// @brief Access rights held through this capability slot.
    CapabilityRights rights { kRightNone };
    /// @brief Opaque kernel object identifier (non-zero for valid capabilities).
    uint64_t objectId { 0ULL };
    /// @brief Immutable sender badge stamped onto IPC messages sent with this capability.
    uint64_t badge { 0ULL };

    /// @brief Check whether this capability refers to a valid non-null kernel object.
    /// @return True when kind is non-Null and objectId is non-zero.
    constexpr bool isValid() const noexcept
    {
        return (kind != CapabilityKind::Null) && (objectId != 0ULL);
    }

    /// @brief Validate that this capability is valid and holds all requested permission bits.
    /// @param required Bitmask of permissions to verify.
    /// @return True when valid and rights.contains(required) holds.
    constexpr bool hasRights(uint32_t required) const noexcept
    {
        return isValid() && rights.contains(required);
    }

    /// @brief Clear all fields back to an unpopulated `Null` capability descriptor.
    constexpr void reset() noexcept
    {
        kind        = CapabilityKind::Null;
        rights.mask = kRightNone;
        objectId    = 0ULL;
        badge       = 0ULL;
    }

    /// @brief Copy all scalar capability fields from `src` without struct-wide assignment.
    /// @param src Source capability descriptor to copy.
    constexpr void copyFrom(const Capability& src) noexcept
    {
        kind        = src.kind;
        rights.mask = src.rights.mask;
        objectId    = src.objectId;
        badge       = src.badge;
    }

    /// @brief Derive a copy with monotonically attenuated rights and an optional initial badge.
    /// @param rightsMask Bitmask restricting the derived capability permissions.
    /// @param newBadge Sender badge applied only when this capability currently carries badge zero.
    /// @return Derived Capability, or a Null Capability when this handle is invalid.
    constexpr Capability mint(uint32_t rightsMask, uint64_t newBadge) const noexcept
    {
        if (!isValid())
            return Capability {};

        const bool supportsBadge   = (kind == CapabilityKind::Endpoint) || (kind == CapabilityKind::MemoryFrame);
        const uint64_t mintedBadge = supportsBadge ? ((badge != 0ULL) ? badge : newBadge) : 0ULL;
        return Capability {
            .kind     = kind,
            .rights   = rights.attenuate(rightsMask),
            .objectId = objectId,
            .badge    = mintedBadge,
        };
    }
};

} // namespace victorios::ipc
