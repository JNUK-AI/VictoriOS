#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

/// Warspite bytecode verification and execution.
namespace wsbc {

static_assert(std::numeric_limits<double>::is_iec559, "IEEE-754 binary64 floating-point is required");

struct VmValue;

/// Ordered storage with tag, num, f64, text, bytes, and children elements.
/// @satisfies VICTORIOS-WSBC-120
using VmStorage
    = std::tuple<int, std::int64_t, double, std::u16string, std::vector<std::uint8_t>, std::vector<VmValue>>;

/// Runtime value node supporting scalars, text, bytes, and composites.
/// @satisfies VICTORIOS-WSBC-120
struct VmValue final {
public:
    /// @brief Construct one default integer value sharing immutable empty storage.
    /// @satisfies VICTORIOS-WSBC-120
    VmValue()
        : storage_ { defaultStorage() }
    {
    }

    /// @brief Construct one value by moving ordered storage into shared immutable ownership.
    /// @satisfies VICTORIOS-WSBC-120
    /// @param storage Storage.
    explicit VmValue(VmStorage storage)
        : storage_ { std::make_shared<const VmStorage>(std::move(storage)) }
    {
    }

    /// @brief Access read-only ordered storage.
    /// @satisfies VICTORIOS-WSBC-120
    /// @return A reference valid for the lifetime of this value.
    const VmStorage& storage() const
    {
        return *storage_;
    }

private:
    /// @brief Return shared immutable storage for default-constructed integer zero.
    /// @return Shared pointer to constant default `VmStorage`.
    /// @satisfies VICTORIOS-WSBC-120
    static const std::shared_ptr<const VmStorage>& defaultStorage()
    {
        static const std::shared_ptr<const VmStorage> kDefault { std::make_shared<const VmStorage>(
            0, 0, 0.0, std::u16string {}, std::vector<std::uint8_t> {}, std::vector<VmValue> {}) };
        return kDefault;
    }

    /// Shared immutable tag, number, floating-point, text, byte, and child storage.
    /// @satisfies VICTORIOS-WSBC-120
    std::shared_ptr<const VmStorage> storage_;
};

/// @brief Build one immutable text value storing exact `UTF-16` code units.
/// @satisfies VICTORIOS-WSBC-120
/// @param units Units.
/// @return A copy of the supplied code units.
inline VmValue makeVmText(const std::u16string& units)
{
    return VmValue { VmStorage { 4, 0, 0.0, units, {}, {} } };
}

/// @brief Build one immutable byte sequence value from unsigned 8-bit bytes.
/// @satisfies VICTORIOS-WSBC-120
/// @param raw Raw input.
/// @return A copy of the supplied bytes.
inline VmValue makeVmBytes(const std::vector<std::uint8_t>& raw)
{
    return VmValue { VmStorage { 5, 0, 0.0, {}, raw, {} } };
}

} // namespace wsbc
