#pragma once

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

/// Warspite bytecode verification and execution.
namespace wsbc {

/// Fixed 9-byte encoded bytecode instruction with two 32-bit operands.
/// @satisfies VICTORIOS-WSBC-114
struct BcInstr final {
    /// Opcode number in range 0 to 34.
    /// @satisfies VICTORIOS-WSBC-114
    std::uint8_t op = 0U;
    /// Primary unsigned 32-bit operand or zero when unused.
    /// @satisfies VICTORIOS-WSBC-114
    std::uint32_t a = 0U;
    /// Secondary unsigned 32-bit operand or zero when unused.
    /// @satisfies VICTORIOS-WSBC-114
    std::uint32_t b = 0U;
};

/// Canonical bytecode module sections ready for encoding or verification.
/// @satisfies VICTORIOS-WSBC-114
struct BcModule final {
    /// Canonical type table entries with equatable and clone flag bits.
    /// @satisfies VICTORIOS-WSBC-114
    std::vector<std::pair<std::string, std::uint8_t>> types;
    /// Declared user types and capability interfaces in declaration order.
    /// @satisfies VICTORIOS-WSBC-114
    std::pair<std::vector<std::tuple<std::uint8_t, std::string, std::vector<std::pair<std::string, std::uint32_t>>>>,
        std::vector<
            std::pair<std::string, std::vector<std::tuple<std::string, std::vector<std::uint32_t>, std::uint32_t>>>>>
        schema;
    /// Tagged constant pool entries storing scalars and text code units.
    /// @satisfies VICTORIOS-WSBC-114
    std::vector<std::tuple<std::uint8_t, std::int64_t, std::uint64_t, std::u16string>> consts;
    /// Lowered function table entries in source declaration order.
    /// @satisfies VICTORIOS-WSBC-114
    std::vector<
        std::tuple<std::string, std::uint32_t, std::uint32_t, std::vector<std::pair<std::uint32_t, std::uint8_t>>,
            std::vector<std::uint32_t>, std::vector<std::uint32_t>, std::vector<BcInstr>>>
        funcs;
};

} // namespace wsbc
