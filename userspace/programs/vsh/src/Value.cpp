#include "vsh/Value.hpp"

#include "lineedit/SafeIo.hpp"
#include "json/Parser.hpp"
#include "json/Serializer.hpp"

#include <algorithm>
#include <variant>

namespace vsh {

namespace {

/// @brief Explicit stack frame for iterative `Value` to `json::Value` conversion.
/// @satisfies VICTORIOS-VSH-003
struct ToJsonFrame final {
    /// @brief Source shell value being converted.
    const Value* source { nullptr };
    /// @brief Destination `json::Value` pointer populated once children finish.
    json::Value* target { nullptr };
    /// @brief Container nesting depth relative to root.
    std::size_t depth { 0U };
    /// @brief True after pushing child frames onto the stack.
    bool expanded { false };
    /// @brief Owned child `json::Value` slots for list or record assembly.
    std::vector<json::Value> children;
};

/// @brief Explicit stack frame for iterative `json::Value` to `Value` conversion.
/// @satisfies VICTORIOS-VSH-003
struct FromJsonFrame final {
    /// @brief Source JSON value pointer.
    const json::Value* source { nullptr };
    /// @brief Destination shell value pointer.
    Value* target { nullptr };
    /// @brief Container nesting depth relative to root.
    std::size_t depth { 0U };
    /// @brief True after pushing child frames onto the stack.
    bool expanded { false };
    /// @brief Owned child `Value` slots for list or record assembly.
    std::vector<Value> children;
};

/// @brief Convert a `TableData` object directly into a `json::Value` array of objects.
/// @param[in] table Source table data.
/// @return JSON array of row objects.
/// @satisfies VICTORIOS-VSH-003
[[nodiscard]] json::Value tableToJsonValue(const TableData& table)
{
    json::Value::Array rows;
    rows.reserve(table.rows.size());
    for (const std::vector<std::string>& row : table.rows) {
        json::Value::Object obj;
        obj.reserve(table.columns.size());
        for (std::size_t col { 0U }; col < table.columns.size(); ++col) {
            const std::string cell { (col < row.size()) ? row[col] : "" };
            obj.emplace_back(table.columns[col], json::Value(cell));
        }
        rows.emplace_back(std::move(obj));
    }
    return json::Value(std::move(rows));
}

/// @brief Populate a scalar `json::Value` from a `Value` leaf node.
/// @param[in] src Source shell value.
/// @return Converted JSON scalar or `Table` array.
/// @satisfies VICTORIOS-VSH-003
[[nodiscard]] json::Value scalarToJson(const Value& src)
{
    switch (src.kind()) {
    case ValueKind::Null:
        return json::Value(nullptr);
    case ValueKind::Bool:
        return json::Value(*src.asBool());
    case ValueKind::Int:
        return json::Value(*src.asInt());
    case ValueKind::String:
        return json::Value(*src.asString());
    case ValueKind::Table:
        return (src.asTable() != nullptr) ? tableToJsonValue(*src.asTable()) : json::Value(json::Value::Array {});
    case ValueKind::List:
    case ValueKind::Record:
        return json::Value(nullptr);
    default:
        return json::Value(nullptr);
    }
}

/// @brief Push children of a list or record onto the iterative `ToJsonFrame` stack.
/// @param[in] idx Stack index of the top frame being expanded.
/// @param[in,out] stack Active conversion stack.
/// @satisfies VICTORIOS-VSH-027
void expandToJsonFrame(std::size_t idx, std::vector<ToJsonFrame>& stack)
{
    stack[idx].expanded = true;
    const std::size_t childDepth { stack[idx].depth + 1U };
    if (stack[idx].source->kind() == ValueKind::List) {
        const Value::List* list { stack[idx].source->asList() };
        const std::size_t count { (list != nullptr) ? list->size() : 0U };
        stack[idx].children.resize(count);
        for (std::size_t i { 0U }; i < count; ++i) {
            const Value* childSrc { &(*list)[i] };
            json::Value* childDst { &stack[idx].children[i] };
            stack.push_back(ToJsonFrame { childSrc, childDst, childDepth, false, {} });
        }
        return;
    }
    const Value::Record* rec { stack[idx].source->asRecord() };
    const std::size_t count { (rec != nullptr) ? rec->size() : 0U };
    stack[idx].children.resize(count);
    for (std::size_t i { 0U }; i < count; ++i) {
        const Value* childSrc { &(*rec)[i].second };
        json::Value* childDst { &stack[idx].children[i] };
        stack.push_back(ToJsonFrame { childSrc, childDst, childDepth, false, {} });
    }
}

/// @brief Finalise an expanded list or record `ToJsonFrame`.
/// @param[in,out] frame Completed container frame.
/// @satisfies VICTORIOS-VSH-027
void finishToJsonFrame(ToJsonFrame& frame)
{
    if (frame.source->kind() == ValueKind::List) {
        *frame.target = json::Value(std::move(frame.children));
        return;
    }
    json::Value::Object obj;
    const Value::Record* rec { frame.source->asRecord() };
    const std::size_t count { (rec != nullptr) ? rec->size() : 0U };
    obj.reserve(count);
    for (std::size_t i { 0U }; i < count; ++i) {
        obj.emplace_back((*rec)[i].first, std::move(frame.children[i]));
    }
    *frame.target = json::Value(std::move(obj));
}

/// @brief Convert a `Value` tree iteratively into a `json::Value` within `kMaxValueDepth`.
/// @param[in] root Root shell value.
/// @return Converted `json::Value` or error string.
/// @satisfies VICTORIOS-VSH-027
[[nodiscard]] std::expected<json::Value, std::string> buildJsonIterative(const Value& root)
{
    static constexpr std::size_t kMaxFrames { 65536U };
    json::Value out;
    std::vector<ToJsonFrame> stack;
    stack.reserve(64U);
    stack.push_back(ToJsonFrame { &root, &out, 0U, false, {} });
    while (!stack.empty()) {
        if (stack.size() > kMaxFrames) {
            return std::unexpected("value exceeds maximum JSON node budget");
        }
        const std::size_t idx { stack.size() - 1U };
        if (stack[idx].depth > kMaxValueDepth) {
            return std::unexpected("value nesting exceeds maximum JSON depth");
        }
        const Value* src { stack[idx].source };
        if ((src->kind() != ValueKind::List) && (src->kind() != ValueKind::Record)) {
            *stack[idx].target = scalarToJson(*src);
            stack.pop_back();
            continue;
        }
        if (!stack[idx].expanded) {
            expandToJsonFrame(idx, stack);
            continue;
        }
        finishToJsonFrame(stack[idx]);
        stack.pop_back();
    }
    return out;
}

/// @brief Convert a scalar `json::Value` into a `Value`.
/// @param[in] src Source JSON scalar value.
/// @return Converted `Value`.
/// @satisfies VICTORIOS-VSH-003
[[nodiscard]] Value scalarFromJson(const json::Value& src)
{
    switch (src.kind()) {
    case json::ValueKind::Null:
        return Value {};
    case json::ValueKind::Boolean:
        return Value(src.asBool());
    case json::ValueKind::Integer:
        return Value(src.asInt64());
    case json::ValueKind::Number:
        return Value(std::to_string(src.asNumber()));
    case json::ValueKind::String:
        return Value(src.asString());
    case json::ValueKind::Array:
    case json::ValueKind::Object:
        return Value {};
    default:
        return Value {};
    }
}

/// @brief Append one formatted table header or body row directly into `out`.
/// @param[in,out] out Destination string buffer.
/// @param[in] row Cell strings.
/// @param[in] widths Column widths.
/// @param[in] maxWidth Terminal column budget.
/// @satisfies VICTORIOS-VSH-004
void appendTableRow(
    std::string& out, const std::vector<std::string>& row, const std::vector<std::size_t>& widths, std::size_t maxWidth)
{
    const std::size_t lineStart { out.size() };
    for (std::size_t col { 0U }; col < widths.size(); ++col) {
        if (col > 0U) {
            out.append("  ");
        }
        const std::string_view cell { (col < row.size()) ? std::string_view(row[col]) : std::string_view {} };
        out.append(cell);
        if (cell.size() < widths[col]) {
            out.append(widths[col] - cell.size(), ' ');
        }
    }
    if ((maxWidth > 0U) && ((out.size() - lineStart) > maxWidth)) {
        out.resize(lineStart + maxWidth);
    }
}

} // namespace

/// @satisfies VICTORIOS-VSH-003
Value::Value(bool val) noexcept
    : m_storage(val)
{
}

/// @satisfies VICTORIOS-VSH-003
Value::Value(std::int64_t val) noexcept
    : m_storage(val)
{
}

/// @satisfies VICTORIOS-VSH-003
Value::Value(std::string val) noexcept
    : m_storage(std::move(val))
{
}

/// @satisfies VICTORIOS-VSH-003
Value::Value(List val)
    : m_storage(std::make_shared<List>(std::move(val)))
{
}

/// @satisfies VICTORIOS-VSH-003
Value::Value(Record val)
    : m_storage(std::make_shared<Record>(std::move(val)))
{
}

/// @satisfies VICTORIOS-VSH-003
Value::Value(TableData val)
    : m_storage(std::make_shared<TableData>(std::move(val)))
{
}

/// @satisfies VICTORIOS-VSH-003
ValueKind Value::kind() const noexcept
{
    switch (m_storage.index()) {
    case 0U:
        return ValueKind::Null;
    case 1U:
        return ValueKind::Bool;
    case 2U:
        return ValueKind::Int;
    case 3U:
        return ValueKind::String;
    case 4U:
        return ValueKind::List;
    case 5U:
        return ValueKind::Record;
    case 6U:
        return ValueKind::Table;
    default:
        return ValueKind::Null;
    }
}

/// @satisfies VICTORIOS-VSH-003
bool Value::isNull() const noexcept
{
    return kind() == ValueKind::Null;
}

/// @satisfies VICTORIOS-VSH-003
bool Value::isTruthy() const noexcept
{
    switch (kind()) {
    case ValueKind::Null:
        return false;
    case ValueKind::Bool:
        return *asBool();
    case ValueKind::Int:
        return *asInt() != 0;
    case ValueKind::String:
        return !asString()->empty();
    case ValueKind::List:
        return (asList() != nullptr) && !asList()->empty();
    case ValueKind::Record:
        return (asRecord() != nullptr) && !asRecord()->empty();
    case ValueKind::Table:
        return (asTable() != nullptr) && !asTable()->rows.empty();
    default:
        return false;
    }
}

/// @satisfies VICTORIOS-VSH-003
std::string Value::toText() const
{
    switch (kind()) {
    case ValueKind::Null:
        return "";
    case ValueKind::Bool:
        return *asBool() ? "true" : "false";
    case ValueKind::Int:
        return std::to_string(*asInt());
    case ValueKind::String:
        return *asString();
    case ValueKind::List:
    case ValueKind::Record:
    case ValueKind::Table: {
        const std::expected<std::string, std::string> encoded { valueToJson(*this) };
        return encoded.has_value() ? *encoded : "";
    }
    default:
        return "";
    }
}

/// @satisfies VICTORIOS-VSH-003
const bool* Value::asBool() const noexcept
{
    return std::get_if<bool>(&m_storage);
}

/// @satisfies VICTORIOS-VSH-003
const std::int64_t* Value::asInt() const noexcept
{
    return std::get_if<std::int64_t>(&m_storage);
}

/// @satisfies VICTORIOS-VSH-003
const std::string* Value::asString() const noexcept
{
    return std::get_if<std::string>(&m_storage);
}

/// @satisfies VICTORIOS-VSH-003
const Value::List* Value::asList() const noexcept
{
    const std::shared_ptr<List>* ptr { std::get_if<std::shared_ptr<List>>(&m_storage) };
    return (ptr != nullptr) ? ptr->get() : nullptr;
}

/// @satisfies VICTORIOS-VSH-003
const Value::Record* Value::asRecord() const noexcept
{
    const std::shared_ptr<Record>* ptr { std::get_if<std::shared_ptr<Record>>(&m_storage) };
    return (ptr != nullptr) ? ptr->get() : nullptr;
}

/// @satisfies VICTORIOS-VSH-003
const TableData* Value::asTable() const noexcept
{
    const std::shared_ptr<TableData>* ptr { std::get_if<std::shared_ptr<TableData>>(&m_storage) };
    return (ptr != nullptr) ? ptr->get() : nullptr;
}

/// @satisfies VICTORIOS-VSH-003
const Value* Value::findField(std::string_view key) const noexcept
{
    const Record* rec { asRecord() };
    if (rec == nullptr) {
        return nullptr;
    }
    for (const std::pair<std::string, Value>& pair : *rec) {
        if (pair.first == key) {
            return &pair.second;
        }
    }
    return nullptr;
}

/// @satisfies VICTORIOS-VSH-003
std::expected<std::string, std::string> valueToJson(const Value& value)
{
    const std::expected<json::Value, std::string> built { buildJsonIterative(value) };
    if (!built.has_value()) {
        return std::unexpected(built.error());
    }
    const std::expected<std::string, json::SerializeErrorCode> encoded { json::serialize(*built, kMaxValueDepth) };
    if (!encoded.has_value()) {
        return std::unexpected(std::string(json::describeSerializeError(encoded.error())));
    }
    return *encoded;
}

/// @brief Push children of a JSON array or object onto the `FromJsonFrame` stack.
/// @param[in] idx Stack index of the container frame being expanded.
/// @param[in,out] stack Active conversion stack.
/// @satisfies VICTORIOS-VSH-027
static void expandFromJsonFrame(std::size_t idx, std::vector<FromJsonFrame>& stack)
{
    stack[idx].expanded = true;
    const std::size_t childDepth { stack[idx].depth + 1U };
    if (stack[idx].source->isArray()) {
        const json::Value::Array& arr { stack[idx].source->asArray() };
        stack[idx].children.resize(arr.size());
        for (std::size_t i { 0U }; i < arr.size(); ++i) {
            const json::Value* childSrc { &arr[i] };
            Value* childDst { &stack[idx].children[i] };
            stack.push_back(FromJsonFrame { childSrc, childDst, childDepth, false, {} });
        }
        return;
    }
    const json::Value::Object& obj { stack[idx].source->asObject() };
    stack[idx].children.resize(obj.size());
    for (std::size_t i { 0U }; i < obj.size(); ++i) {
        const json::Value* childSrc { &obj[i].second };
        Value* childDst { &stack[idx].children[i] };
        stack.push_back(FromJsonFrame { childSrc, childDst, childDepth, false, {} });
    }
}

/// @brief Finalise an expanded JSON array or object `FromJsonFrame`.
/// @param[in,out] frame Completed container frame.
/// @satisfies VICTORIOS-VSH-027
static void finishFromJsonFrame(FromJsonFrame& frame)
{
    if (frame.source->isArray()) {
        *frame.target = Value(std::move(frame.children));
        return;
    }
    Value::Record rec;
    const json::Value::Object& obj { frame.source->asObject() };
    rec.reserve(obj.size());
    for (std::size_t i { 0U }; i < obj.size(); ++i) {
        rec.emplace_back(obj[i].first, std::move(frame.children[i]));
    }
    *frame.target = Value(std::move(rec));
}

/// @satisfies VICTORIOS-VSH-003
std::expected<Value, std::string> valueFromJson(std::string_view jsonText)
{
    static constexpr std::size_t kMaxFrames { 65536U };
    const std::expected<json::Value, json::ParseError> parsed { json::parse(jsonText, kMaxValueDepth) };
    if (!parsed.has_value()) {
        return std::unexpected(std::string(json::describeParseError(parsed.error().code)));
    }
    Value out;
    std::vector<FromJsonFrame> stack;
    stack.reserve(64U);
    stack.push_back(FromJsonFrame { &(*parsed), &out, 0U, false, {} });
    while (!stack.empty()) {
        if (stack.size() > kMaxFrames) {
            return std::unexpected("JSON exceeds maximum node budget");
        }
        const std::size_t idx { stack.size() - 1U };
        if (stack[idx].depth > kMaxValueDepth) {
            return std::unexpected("JSON nesting exceeds maximum value depth");
        }
        const json::Value* src { stack[idx].source };
        if ((!src->isArray()) && (!src->isObject())) {
            *stack[idx].target = scalarFromJson(*src);
            stack.pop_back();
            continue;
        }
        if (!stack[idx].expanded) {
            expandFromJsonFrame(idx, stack);
            continue;
        }
        finishFromJsonFrame(stack[idx]);
        stack.pop_back();
    }
    return out;
}

/// @satisfies VICTORIOS-VSH-003
std::string valueToLines(const Value& value)
{
    if (value.kind() == ValueKind::List) {
        std::string out;
        const Value::List* list { value.asList() };
        if (list != nullptr) {
            for (const Value& elem : *list) {
                out.append(elem.toText());
                out.push_back('\n');
            }
        }
        return out;
    }
    if ((value.kind() == ValueKind::Record) || (value.kind() == ValueKind::Table)) {
        const std::expected<std::string, std::string> encoded { valueToJson(value) };
        return encoded.has_value() ? (*encoded + "\n") : "";
    }
    const std::string text { value.toText() };
    return text.empty() ? "" : (text + "\n");
}

/// @satisfies VICTORIOS-VSH-003
Value valueFromLines(std::string_view text)
{
    Value::List lines;
    std::size_t start { 0U };
    while (start < text.size()) {
        const std::size_t nl { text.find('\n', start) };
        std::string_view line { (nl == std::string_view::npos) ? text.substr(start) : text.substr(start, nl - start) };
        if (!line.empty() && (line.back() == '\r')) {
            line.remove_suffix(1U);
        }
        lines.emplace_back(std::string(line));
        if (nl == std::string_view::npos) {
            break;
        }
        start = nl + 1U;
    }
    return Value(std::move(lines));
}

/// @brief Compute display column widths across a table header and body rows.
/// @param[in] table Table data to measure.
/// @return Column width vector.
/// @satisfies VICTORIOS-VSH-004
[[nodiscard]] std::vector<std::size_t> measureTableWidths(const TableData& table)
{
    std::vector<std::size_t> widths(table.columns.size(), 0U);
    for (std::size_t col { 0U }; col < table.columns.size(); ++col) {
        widths[col] = table.columns[col].size();
    }
    for (const std::vector<std::string>& row : table.rows) {
        for (std::size_t col { 0U }; col < widths.size(); ++col) {
            if (col < row.size()) {
                widths[col] = std::max(widths[col], row[col].size());
            }
        }
    }
    return widths;
}

/// @brief Estimate a safe bounded output buffer reservation for formatted tables.
/// @param[in] widths Column widths.
/// @param[in] dataRows Number of body rows.
/// @param[in] maxWidth Terminal column clipping budget (`0` for unbounded).
/// @return Safe reservation byte count capped at `16 MB`.
/// @satisfies VICTORIOS-VSH-004
[[nodiscard]] std::size_t estimateTableReserve(
    const std::vector<std::size_t>& widths, std::size_t dataRows, std::size_t maxWidth) noexcept
{
    static constexpr std::size_t kMaxReserve { 16U * 1024U * 1024U };
    std::size_t estLine { 0U };
    for (const std::size_t w : widths) {
        estLine += w + 2U;
    }
    if ((maxWidth > 0U) && (estLine > maxWidth)) {
        estLine = maxWidth;
    }
    const std::size_t rowBytes { estLine + 1U };
    const std::size_t rowCount { dataRows + 1U };
    return (rowCount > (kMaxReserve / rowBytes)) ? kMaxReserve : ((rowBytes * rowCount) + 16U);
}

/// @brief Sanitise raw text for interactive terminal output while preserving newline separators.
/// @param[in] text Raw output text.
/// @return Control-safe text with `\n` retained.
/// @satisfies VICTORIOS-VSH-004
[[nodiscard]] std::string sanitisePreservingNewlines(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    std::size_t start { 0U };
    while (start < text.size()) {
        const std::size_t nl { text.find('\n', start) };
        const std::string_view segment { (nl == std::string_view::npos) ? text.substr(start)
                                                                        : text.substr(start, nl - start) };
        out.append(lineedit::sanitiseTerminalText(segment));
        if (nl == std::string_view::npos) {
            break;
        }
        out.push_back('\n');
        start = nl + 1U;
    }
    return out;
}

/// @brief Build a control-sanitised copy of `src` for safe terminal table formatting.
/// @param[in] src Raw table data.
/// @return Sanitised `TableData` copy.
/// @satisfies VICTORIOS-VSH-004
[[nodiscard]] TableData sanitiseTableForTty(const TableData& src)
{
    TableData safe;
    safe.columns.reserve(src.columns.size());
    for (const std::string& col : src.columns) {
        safe.columns.push_back(lineedit::sanitiseTerminalText(col));
    }
    safe.rows.reserve(src.rows.size());
    for (const std::vector<std::string>& row : src.rows) {
        std::vector<std::string> safeRow;
        safeRow.reserve(row.size());
        for (const std::string& cell : row) {
            safeRow.push_back(lineedit::sanitiseTerminalText(cell));
        }
        safe.rows.push_back(std::move(safeRow));
    }
    return safe;
}

/// @satisfies VICTORIOS-VSH-004
std::string formatValueForTty(const Value& value, std::size_t maxWidth, bool useColour)
{
    if (value.kind() == ValueKind::Null) {
        return "";
    }
    if (value.kind() != ValueKind::Table) {
        const std::string raw { (value.kind() == ValueKind::List) ? valueToLines(value) : (value.toText() + "\n") };
        return useColour ? sanitisePreservingNewlines(raw) : raw;
    }
    const TableData* rawTable { value.asTable() };
    if ((rawTable == nullptr) || rawTable->columns.empty()) {
        return "";
    }
    const TableData safeTable { useColour ? sanitiseTableForTty(*rawTable) : TableData {} };
    const TableData& table { useColour ? safeTable : *rawTable };
    const std::vector<std::size_t> widths { measureTableWidths(table) };
    std::string out;
    out.reserve(estimateTableReserve(widths, table.rows.size(), maxWidth));
    if (useColour) {
        out.append("\x1b[36m");
    }
    appendTableRow(out, table.columns, widths, maxWidth);
    if (useColour) {
        out.append("\x1b[0m");
    }
    out.push_back('\n');
    for (const std::vector<std::string>& row : table.rows) {
        appendTableRow(out, row, widths, maxWidth);
        out.push_back('\n');
    }
    return out;
}

} // namespace vsh
