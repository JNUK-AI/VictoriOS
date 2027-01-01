#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

/// @brief Sovereign command-first, brace-delimited modern shell (`vsh`).
namespace vsh {

/// @brief Maximum nesting depth permitted during value and `JSON` conversions.
/// @satisfies VICTORIOS-VSH-001
inline constexpr std::size_t kMaxValueDepth { 64U };

/// @brief Discriminant of typed shell values flowing through variables and pipelines.
/// @satisfies VICTORIOS-VSH-001
enum class ValueKind : std::uint8_t {
    Null, ///< Absence of a value.
    Bool, ///< Boolean truth value.
    Int, ///< Exact 64-bit signed integer.
    String, ///< Arbitrary UTF-8 string.
    List, ///< Ordered sequence of values.
    Record, ///< Insertion-ordered key-value mapping.
    Table ///< Columnar sequence of homogeneous rows.
};

/// @brief Structured table holding column headers and ordered row vectors.
/// @satisfies VICTORIOS-VSH-001
struct TableData final {
    /// @brief Ordered column names.
    std::vector<std::string> columns;
    /// @brief Ordered table rows aligned with `columns`.
    std::vector<std::vector<std::string>> rows;
};

/// @brief Tagged runtime value supporting scalars, lists, ordered records, and tables.
/// @satisfies VICTORIOS-VSH-001
class Value final {
public:
    /// @brief Sequence alias for `ValueKind::List`.
    using List = std::vector<Value>;
    /// @brief Ordered key-value member list for `ValueKind::Record`.
    using Record = std::vector<std::pair<std::string, Value>>;
    /// @brief Shared boxed storage preventing recursive value sizing.
    using Storage = std::variant<std::nullptr_t, bool, std::int64_t, std::string, std::shared_ptr<List>,
        std::shared_ptr<Record>, std::shared_ptr<TableData>>;

    /// @brief Construct a `Null` value.
    Value() noexcept = default;
    /// @brief Construct a `Bool` value.
    /// @param[in] val Boolean value.
    explicit Value(bool val) noexcept;
    /// @brief Construct an `Int` value.
    /// @param[in] val Signed 64-bit integer.
    explicit Value(std::int64_t val) noexcept;
    /// @brief Construct a `String` value.
    /// @param[in] val UTF-8 string value.
    explicit Value(std::string val) noexcept;
    /// @brief Construct a `List` value.
    /// @param[in] val Ordered list elements.
    explicit Value(List val);
    /// @brief Construct a `Record` value.
    /// @param[in] val Insertion-ordered key-value pairs.
    explicit Value(Record val);
    /// @brief Construct a `Table` value.
    /// @param[in] val Tabular column and row data.
    explicit Value(TableData val);

    /// @brief Return the active `ValueKind` discriminant.
    /// @return Value kind enumerator.
    [[nodiscard]] ValueKind kind() const noexcept;
    /// @brief Return true when this value is `Null`.
    /// @return Null check result.
    [[nodiscard]] bool isNull() const noexcept;
    /// @brief Convert this value to a single-line textual representation.
    /// @return Plain string representation.
    [[nodiscard]] std::string toText() const;
    /// @brief Evaluate truthiness for conditional branches.
    /// @return True when considered truthy.
    [[nodiscard]] bool isTruthy() const noexcept;

    /// @brief Return pointer to boolean storage, or `nullptr`.
    /// @return Pointer or `nullptr`.
    [[nodiscard]] const bool* asBool() const noexcept;
    /// @brief Return pointer to integer storage, or `nullptr`.
    /// @return Pointer or `nullptr`.
    [[nodiscard]] const std::int64_t* asInt() const noexcept;
    /// @brief Return pointer to string storage, or `nullptr`.
    /// @return Pointer or `nullptr`.
    [[nodiscard]] const std::string* asString() const noexcept;
    /// @brief Return pointer to list storage, or `nullptr`.
    /// @return Pointer or `nullptr`.
    [[nodiscard]] const List* asList() const noexcept;
    /// @brief Return pointer to record storage, or `nullptr`.
    /// @return Pointer or `nullptr`.
    [[nodiscard]] const Record* asRecord() const noexcept;
    /// @brief Return pointer to table storage, or `nullptr`.
    /// @return Pointer or `nullptr`.
    [[nodiscard]] const TableData* asTable() const noexcept;
    /// @brief Look up a record field by key name.
    /// @param[in] key Field name to search.
    /// @return Field pointer or `nullptr`.
    [[nodiscard]] const Value* findField(std::string_view key) const noexcept;

private:
    /// @brief Active variant payload.
    Storage m_storage { nullptr };
};

/// @brief Convert a typed `Value` into compact single-line `JSON` iteratively.
/// @param[in] value Input value to serialise.
/// @return Compact `JSON` string or diagnostic error.
/// @satisfies VICTORIOS-VSH-002
[[nodiscard]] std::expected<std::string, std::string> valueToJson(const Value& value);

/// @brief Parse compact or formatted `JSON` text into a typed `Value` iteratively.
/// @param[in] jsonText Raw `JSON` source string.
/// @return Typed `Value` or diagnostic error.
/// @satisfies VICTORIOS-VSH-002
[[nodiscard]] std::expected<Value, std::string> valueFromJson(std::string_view jsonText);

/// @brief Serialise a `Value` into newline-delimited text for POSIX tools.
/// @param[in] value Input value.
/// @return Newline-delimited string representation.
/// @satisfies VICTORIOS-VSH-002
[[nodiscard]] std::string valueToLines(const Value& value);

/// @brief Parse raw text lines into a `ValueKind::List` of strings.
/// @param[in] text Input text stream.
/// @return List value with trailing empty line stripped.
/// @satisfies VICTORIOS-VSH-002
[[nodiscard]] Value valueFromLines(std::string_view text);

/// @brief Format a `Value` for interactive terminal display with optional 16-colour `SGR`.
/// @param[in] value Value to display.
/// @param[in] maxWidth Maximum terminal column width.
/// @param[in] useColour True to emit 16-colour `VT100` `SGR` codes.
/// @return Formatted display string.
/// @satisfies VICTORIOS-VSH-002
[[nodiscard]] std::string formatValueForTty(const Value& value, std::size_t maxWidth, bool useColour);

} // namespace vsh
