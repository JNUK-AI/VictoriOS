// REQ-001, REQ-002, REQ-004, REQ-005, REQ-006, REQ-007, REQ-010, REQ-011 / JSON-001.
#include "json/Value.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

namespace json {

namespace {

/// @brief Returns `true` when `val` is finite and holds an exact integral value.
/// @param[in] val Candidate IEEE-754 double.
/// @return `true` when `val` equals its truncated integral value without rounding.
/// @throws None (noexcept).
/// @satisfies JSON-001-04
[[nodiscard]] bool isExactIntegralDouble(double val) noexcept
{
    if (!std::isfinite(val))
        return false;
    const double tr = std::trunc(val);
    return !(tr < val) && !(val < tr);
}

} // namespace

ValueKind Value::kind() const noexcept
{
    switch (m_storage.index()) {
    case 0:
        return ValueKind::Null;
    case 1:
        return ValueKind::Boolean;
    case 2:
        return ValueKind::Integer;
    case 3:
        return ValueKind::Number;
    case 4:
        return ValueKind::String;
    case 5:
        return ValueKind::Array;
    case 6:
        return ValueKind::Object;
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    default:
        std::unreachable();
    }
}

bool Value::isNull() const noexcept
{
    return std::holds_alternative<std::nullptr_t>(m_storage);
}

bool Value::isBool() const noexcept
{
    return std::holds_alternative<bool>(m_storage);
}

bool Value::isInteger() const noexcept
{
    if (std::holds_alternative<std::int64_t>(m_storage))
        return true;
    const auto* num = std::get_if<double>(&m_storage);
    return (num != nullptr) && isExactIntegralDouble(*num);
}

std::optional<std::size_t> Value::tryAsSizeT() const noexcept
{
    const auto* intVal = std::get_if<std::int64_t>(&m_storage);
    if (intVal != nullptr) {
        if (*intVal < 0)
            return std::nullopt;
        const auto uVal = static_cast<std::uint64_t>(*intVal);
        if (uVal > std::numeric_limits<std::size_t>::max())
            return std::nullopt;
        return static_cast<std::size_t>(uVal);
    }
    const auto* num = std::get_if<double>(&m_storage);
    if (num != nullptr) {
        if (!isExactIntegralDouble(*num) || (*num < 0.0))
            return std::nullopt;
        // 2^64 is exact in IEEE-754 double; reject any value >= 2^64 to avoid UB in conversion.
        if (*num >= 18446744073709551616.0)
            return std::nullopt;
        const auto uVal = static_cast<std::uint64_t>(*num);
        if (uVal > std::numeric_limits<std::size_t>::max())
            return std::nullopt;
        return static_cast<std::size_t>(uVal);
    }
    return std::nullopt;
}

bool Value::isNumber() const noexcept
{
    // Draft-07 §6.1.1: boolean is strictly distinct from numeric types.
    return std::holds_alternative<std::int64_t>(m_storage) || std::holds_alternative<double>(m_storage);
}

bool Value::isString() const noexcept
{
    return std::holds_alternative<std::string>(m_storage);
}

bool Value::isArray() const noexcept
{
    return std::holds_alternative<Array>(m_storage);
}

bool Value::isObject() const noexcept
{
    return std::holds_alternative<Object>(m_storage);
}

bool Value::asBool() const
{
    return std::get<bool>(m_storage);
}

std::int64_t Value::asInt64() const
{
    return std::get<std::int64_t>(m_storage);
}

double Value::asNumber() const
{
    const auto* intVal = std::get_if<std::int64_t>(&m_storage);
    if (intVal != nullptr)
        return static_cast<double>(*intVal);
    return std::get<double>(m_storage);
}

const std::string& Value::asString() const
{
    return std::get<std::string>(m_storage);
}

const Value::Array& Value::asArray() const
{
    return std::get<Array>(m_storage);
}

const Value::Object& Value::asObject() const
{
    return std::get<Object>(m_storage);
}

const Value* Value::find(std::string_view key) const noexcept
{
    const auto* obj = std::get_if<Object>(&m_storage);
    if (!(obj != nullptr))
        return nullptr;

    // Reverse scan gives last-wins semantics for duplicate keys (RFC 8259 §4).
    for (Object::const_reverse_iterator it = obj->rbegin(); it != obj->rend(); ++it) {
        if (it->first == key)
            return &it->second;
    }
    return nullptr;
}

/// @brief Finds the last entry matching `key` in a JSON object without allocating.
/// @param[in] obj Object member sequence.
/// @param[in] key Member key to search.
/// @param[in] beforeExclusive Search indices strictly below this bound.
/// @return Index of the last matching entry, or `obj.size()` when absent.
/// @throws None (noexcept).
/// @satisfies JSON-001-04
[[nodiscard]] std::size_t findLastMember(
    const Value::Object& obj, std::string_view key, std::size_t beforeExclusive) noexcept
{
    for (std::size_t i = beforeExclusive; i > 0U; --i) {
        if (obj[i - 1U].first == key)
            return i - 1U;
    }
    return obj.size();
}

/// @brief Compares two JSON objects for order-independent equality with last-duplicate-wins semantics without heap
/// allocation.
/// @param[in] lhs Left-hand object members.
/// @param[in] rhs Right-hand object members.
/// @return `true` when both objects expose identical effective keys and values.
/// @throws None (noexcept).
/// @satisfies JSON-001-04
[[nodiscard]] bool objectsEqual(const Value::Object& lhs, const Value::Object& rhs) noexcept
{
    std::size_t leftUnique = 0U;
    for (std::size_t i = 0U; i < lhs.size(); ++i) {
        if (findLastMember(lhs, lhs[i].first, lhs.size()) != i)
            continue;
        ++leftUnique;
        const std::size_t rIdx = findLastMember(rhs, lhs[i].first, rhs.size());
        if ((rIdx == rhs.size()) || !(lhs[i].second == rhs[rIdx].second))
            return false;
    }
    std::size_t rightUnique = 0U;
    for (std::size_t i = 0U; i < rhs.size(); ++i) {
        if (findLastMember(rhs, rhs[i].first, rhs.size()) == i)
            ++rightUnique;
    }
    return leftUnique == rightUnique;
}

/// @brief Compares a signed 64-bit integer and an IEEE-754 double exactly across `2^53`.
/// @param[in] intVal Signed integer operand.
/// @param[in] dblVal Floating-point operand.
/// @return `true` when both operands represent the same exact mathematical integer.
/// @throws None (noexcept).
/// @satisfies JSON-001-04
[[nodiscard]] bool intDoubleEqual(std::int64_t intVal, double dblVal) noexcept
{
    // Exact comparison between int64_t and IEEE-754 double: [-2^63, 2^63) endpoints are exact powers of 2.
    if (!isExactIntegralDouble(dblVal) || (dblVal < -9223372036854775808.0) || (dblVal >= 9223372036854775808.0))
        return false;
    return static_cast<std::int64_t>(dblVal) == intVal;
}

/// @brief Compares two numeric JSON values with exact transitive semantics across `2^53` (`RFC 8259` Draft-07).
/// @param[in] lhs Left numeric value.
/// @param[in] rhs Right numeric value.
/// @return `true` when numerically equal.
/// @throws None (noexcept).
/// @satisfies JSON-001-04
[[nodiscard]] bool numbersEqual(const Value& lhs, const Value& rhs) noexcept
{
    if ((lhs.kind() == ValueKind::Integer) && (rhs.kind() == ValueKind::Integer))
        return lhs.asInt64() == rhs.asInt64();
    if ((lhs.kind() == ValueKind::Number) && (rhs.kind() == ValueKind::Number)) {
        const double a = lhs.asNumber();
        const double b = rhs.asNumber();
        return !std::isnan(a) && !std::isnan(b) && !(a < b) && !(b < a);
    }
    const std::int64_t intVal = (lhs.kind() == ValueKind::Integer) ? lhs.asInt64() : rhs.asInt64();
    const double dblVal       = (lhs.kind() == ValueKind::Number) ? lhs.asNumber() : rhs.asNumber();
    return intDoubleEqual(intVal, dblVal);
}

/// @brief Compare two JSON values for structural equality.
/// @param lhs Left operand value.
/// @param rhs Right operand value.
/// @return True when both values represent equal JSON data.
/// @satisfies JSON-001-04
bool operator==(const Value& lhs, const Value& rhs) noexcept
{
    if (lhs.isNumber() && rhs.isNumber())
        return numbersEqual(lhs, rhs);
    if (lhs.kind() != rhs.kind())
        return false;
    switch (lhs.kind()) {
    case ValueKind::Null:
        return true;
    case ValueKind::Boolean:
        return lhs.asBool() == rhs.asBool();
    case ValueKind::Integer:
        return lhs.asInt64() == rhs.asInt64();
    case ValueKind::Number:
        return numbersEqual(lhs, rhs);
    case ValueKind::String:
        return lhs.asString() == rhs.asString();
    case ValueKind::Array:
        return lhs.asArray() == rhs.asArray();
    case ValueKind::Object:
        return objectsEqual(lhs.asObject(), rhs.asObject());
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    default:
        std::unreachable();
    }
}

} // namespace json
