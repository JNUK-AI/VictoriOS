// REQ-001, REQ-002, REQ-004, REQ-005, REQ-006, REQ-007, REQ-010, REQ-011 / JSON-001.
#include "json/Value.hpp"

#include <cmath>
#include <unordered_map>
#include <utility>

namespace json {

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
    if (num != nullptr)
        return std::isfinite(*num) && !(std::trunc(*num) < *num) && !(*num < std::trunc(*num));
    return false;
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

/// @brief Compares two JSON objects for order-independent equality with last-duplicate-wins semantics.
/// @param[in] lhs Left-hand object members.
/// @param[in] rhs Right-hand object members.
/// @return `true` when both objects expose identical effective keys and values.
/// @throws None (noexcept).
/// @satisfies JSON-001-04
[[nodiscard]] bool objectsEqual(const Value::Object& lhs, const Value::Object& rhs) noexcept
{
    std::unordered_map<std::string_view, const Value*> leftMap;
    std::unordered_map<std::string_view, const Value*> rightMap;
    for (const auto& [k, v] : lhs)
        leftMap[k] = &v;
    for (const auto& [k, v] : rhs)
        rightMap[k] = &v;
    if (leftMap.size() != rightMap.size())
        return false;
    for (const auto& [k, v] : leftMap) {
        const std::unordered_map<std::string_view, const Value*>::const_iterator it = rightMap.find(k);
        if ((it == rightMap.end()) || !(*v == *it->second))
            return false;
    }
    return true;
}

/// @brief Compares two numeric JSON values by value (`RFC 8259` Draft-07 semantics).
/// @param[in] lhs Left numeric value.
/// @param[in] rhs Right numeric value.
/// @return `true` when numerically equal.
/// @throws None (noexcept).
/// @satisfies JSON-001-04
[[nodiscard]] bool numbersEqual(const Value& lhs, const Value& rhs) noexcept
{
    if ((lhs.kind() == ValueKind::Integer) && (rhs.kind() == ValueKind::Integer))
        return lhs.asInt64() == rhs.asInt64();
    const double a = lhs.asNumber();
    const double b = rhs.asNumber();
    return !std::isnan(a) && !std::isnan(b) && !(a < b) && !(b < a);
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
