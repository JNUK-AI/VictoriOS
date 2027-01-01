#include "vsh/Builtins.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <ctime>
#include <filesystem>

namespace vsh {

namespace {

/// @brief Canonical ordered list of built-in `vsh` command names.
constexpr std::array<std::string_view, 17U> kBuiltins {
    "ls",
    "where",
    "select",
    "sort",
    "take",
    "count",
    "from",
    "to",
    "echo",
    "cd",
    "pwd",
    "z",
    "env",
    "history",
    "plugins",
    "help",
    "exit",
};

/// @brief Parse an integer argument safely.
/// @param[in] text Decimal string.
/// @return Parsed signed 64-bit integer or `ShellError`.
/// @satisfies VICTORIOS-VSH-029
[[nodiscard]] std::expected<std::int64_t, ShellError> parseArgInt(std::string_view text)
{
    std::int64_t val { 0 };
    const std::from_chars_result res { std::from_chars(text.data(), text.data() + text.size(), val) };
    if ((res.ec != std::errc {}) || (res.ptr != (text.data() + text.size()))) {
        return std::unexpected(ShellError { 2, "runtime", "expected integer argument: " + std::string(text) });
    }
    return val;
}

/// @brief Find the column index matching `name` inside a `TableData` header.
/// @param[in] table Table to inspect.
/// @param[in] name Column name.
/// @return Column index or `table.columns.size()` when missing.
/// @satisfies VICTORIOS-VSH-029
[[nodiscard]] std::size_t findColumnIndex(const TableData& table, std::string_view name) noexcept
{
    for (std::size_t i { 0U }; i < table.columns.size(); ++i) {
        if (table.columns[i] == name) {
            return i;
        }
    }
    return table.columns.size();
}

/// @brief Evaluate an ordering comparison integer against operator `op`.
/// @param[in] cmp Negative, zero, or positive ordering result.
/// @param[in] op Comparison operator string.
/// @return True when operator matches ordering.
/// @satisfies VICTORIOS-VSH-031
[[nodiscard]] bool evalCmpResult(int cmp, std::string_view op) noexcept
{
    if (op == "==") {
        return cmp == 0;
    }
    if (op == "!=") {
        return cmp != 0;
    }
    if (op == "<") {
        return cmp < 0;
    }
    if (op == "<=") {
        return cmp <= 0;
    }
    if (op == ">") {
        return cmp > 0;
    }
    return (op == ">=") && (cmp >= 0);
}

/// @brief Pre-parsed predicate comparison for fast `where` filtering across many rows.
/// @param[in] cell Cell text.
/// @param[in] op Comparison operator string.
/// @param[in] rhs Raw right-hand operand text.
/// @param[in] rhsInt True when `rhs` parsed as an exact signed integer.
/// @param[in] rhsNum Parsed integer value when `rhsInt == true`.
/// @return True when predicate matches.
/// @satisfies VICTORIOS-VSH-031
[[nodiscard]] bool matchPreparedPredicate(
    std::string_view cell, std::string_view op, std::string_view rhs, bool rhsInt, std::int64_t rhsNum) noexcept
{
    if (op == "contains") {
        return cell.find(rhs) != std::string_view::npos;
    }
    int cmp { cell.compare(rhs) };
    if (rhsInt) {
        std::int64_t cellNum { 0 };
        const std::from_chars_result cellRes { std::from_chars(cell.data(), cell.data() + cell.size(), cellNum) };
        if ((cellRes.ec == std::errc {}) && (cellRes.ptr == (cell.data() + cell.size()))) {
            cmp = (cellNum < rhsNum) ? -1 : ((cellNum > rhsNum) ? 1 : 0);
        }
    }
    return evalCmpResult(cmp, op);
}

/// @brief List directory entries as a typed `Table` (`name`, `type`, `size`).
/// @param[in] stage Command stage arguments.
/// @return Table value or `ShellError`.
/// @satisfies VICTORIOS-VSH-017
[[nodiscard]] std::expected<Value, ShellError> builtinLs(const ResolvedStage& stage)
{
    const std::string target { stage.args.empty() ? "." : stage.args[0] };
    DIR* dir { opendir(target.c_str()) };
    if (dir == nullptr) {
        return std::unexpected(ShellError { 1, "runtime", "ls: cannot open directory: " + target });
    }
    TableData table;
    table.columns = { "name", "type", "size" };
    for (std::size_t i { 0U }; i < 4096U; ++i) {
        const struct dirent* entry { readdir(dir) };
        if (entry == nullptr) {
            break;
        }
        const std::string name { entry->d_name };
        if ((name == ".") || (name == "..")) {
            continue;
        }
        struct stat st {};
        const std::string full { target + "/" + name };
        std::string kind { "other" };
        std::string sizeStr { "0" };
        if (stat(full.c_str(), &st) == 0) {
            kind    = S_ISDIR(st.st_mode) ? "dir" : (S_ISREG(st.st_mode) ? "file" : "other");
            sizeStr = std::to_string(st.st_size);
        }
        table.rows.push_back({ name, kind, sizeStr });
    }
    const int closed { closedir(dir) };
    if (closed != 0) {
        return std::unexpected(ShellError { 1, "runtime", "ls: failed to close directory: " + target });
    }
    return Value(std::move(table));
}

/// @brief Filter a `Table` or `List` using `where <field> <op> <value>`.
/// @param[in] stage Command stage arguments.
/// @param[in] input Upstream value.
/// @return Filtered value or `ShellError`.
/// @satisfies VICTORIOS-VSH-017
[[nodiscard]] std::expected<Value, ShellError> builtinWhere(const ResolvedStage& stage, const Value& input)
{
    if (stage.args.size() < 3U) {
        return std::unexpected(ShellError { 2, "runtime", "usage: where <field> <op> <value>" });
    }
    if (input.kind() == ValueKind::Table) {
        const TableData* src { input.asTable() };
        const std::size_t col { findColumnIndex(*src, stage.args[0]) };
        if (col >= src->columns.size()) {
            return std::unexpected(ShellError { 2, "runtime", "where: unknown column: " + stage.args[0] });
        }
        const std::string_view op { stage.args[1] };
        const std::string_view rhs { stage.args[2] };
        std::int64_t rhsNum { 0 };
        const std::from_chars_result rhsRes { std::from_chars(rhs.data(), rhs.data() + rhs.size(), rhsNum) };
        const bool rhsInt { (rhsRes.ec == std::errc {}) && (rhsRes.ptr == (rhs.data() + rhs.size())) };
        TableData out;
        out.columns = src->columns;
        out.rows.reserve(src->rows.size());
        for (const std::vector<std::string>& row : src->rows) {
            if ((col < row.size()) && matchPreparedPredicate(row[col], op, rhs, rhsInt, rhsNum)) {
                out.rows.push_back(row);
            }
        }
        return Value(std::move(out));
    }
    if (input.kind() == ValueKind::List) {
        const std::string_view op { stage.args[1] };
        const std::string_view rhs { stage.args[2] };
        std::int64_t rhsNum { 0 };
        const std::from_chars_result rhsRes { std::from_chars(rhs.data(), rhs.data() + rhs.size(), rhsNum) };
        const bool rhsInt { (rhsRes.ec == std::errc {}) && (rhsRes.ptr == (rhs.data() + rhs.size())) };
        Value::List out;
        for (const Value& item : *input.asList()) {
            if (matchPreparedPredicate(item.toText(), op, rhs, rhsInt, rhsNum)) {
                out.push_back(item);
            }
        }
        return Value(std::move(out));
    }
    return std::unexpected(ShellError { 2, "runtime", "where expects a table or list input" });
}

/// @brief Project selected columns from a `Table` or fields from a `Record`.
/// @param[in] stage Command stage arguments.
/// @param[in] input Upstream value.
/// @return Projected value or `ShellError`.
/// @satisfies VICTORIOS-VSH-017
[[nodiscard]] std::expected<Value, ShellError> builtinSelect(const ResolvedStage& stage, const Value& input)
{
    if (stage.args.empty()) {
        return std::unexpected(ShellError { 2, "runtime", "usage: select <field>..." });
    }
    if (input.kind() == ValueKind::Table) {
        const TableData* src { input.asTable() };
        std::vector<std::size_t> indices;
        TableData out;
        for (const std::string& name : stage.args) {
            const std::size_t col { findColumnIndex(*src, name) };
            if (col >= src->columns.size()) {
                return std::unexpected(ShellError { 2, "runtime", "select: unknown column: " + name });
            }
            out.columns.push_back(name);
            indices.push_back(col);
        }
        out.rows.reserve(src->rows.size());
        for (const std::vector<std::string>& row : src->rows) {
            std::vector<std::string> proj;
            proj.reserve(indices.size());
            for (const std::size_t col : indices) {
                proj.push_back((col < row.size()) ? row[col] : "");
            }
            out.rows.push_back(std::move(proj));
        }
        return Value(std::move(out));
    }
    if (input.kind() == ValueKind::Record) {
        Value::Record out;
        for (const std::string& name : stage.args) {
            const Value* field { input.findField(name) };
            if (field != nullptr) {
                out.emplace_back(name, *field);
            }
        }
        return Value(std::move(out));
    }
    return std::unexpected(ShellError { 2, "runtime", "select expects a table or record input" });
}

/// @brief Pre-parsed sort key avoiding repeated integer parsing during sorting.
/// @satisfies VICTORIOS-VSH-031
struct SortKey final {
    /// @brief Original row index inside source table rows.
    std::size_t rowIdx { 0U };
    /// @brief True when cell parsed as an integer.
    bool isInt { false };
    /// @brief Parsed integer value when `isInt == true`.
    std::int64_t intVal { 0 };
    /// @brief Borrowed cell text view.
    std::string_view text;
};

/// @brief Compare two pre-parsed sort keys under a strict weak ordering.
/// @param[in] lhs Left-hand sort key.
/// @param[in] rhs Right-hand sort key.
/// @param[in] desc True for descending order.
/// @return True when `lhs` precedes `rhs`.
/// @satisfies VICTORIOS-VSH-031
[[nodiscard]] bool compareSortKeys(const SortKey& lhs, const SortKey& rhs, bool desc) noexcept
{
    int cmp { 0 };
    if (lhs.isInt != rhs.isInt) {
        cmp = lhs.isInt ? -1 : 1;
    } else if (lhs.isInt) {
        cmp = (lhs.intVal < rhs.intVal) ? -1 : ((lhs.intVal > rhs.intVal) ? 1 : 0);
    } else {
        cmp = lhs.text.compare(rhs.text);
    }
    if (cmp == 0) {
        return lhs.rowIdx < rhs.rowIdx;
    }
    return desc ? (cmp > 0) : (cmp < 0);
}

/// @brief Sort a table by column using pre-parsed integer/string keys.
/// @param[in] src Source table data.
/// @param[in] col Column index to sort by.
/// @param[in] desc True for descending order.
/// @return Sorted table `Value`.
/// @satisfies VICTORIOS-VSH-031
[[nodiscard]] Value sortTableByColumn(const TableData* src, std::size_t col, bool desc)
{
    std::vector<SortKey> keys;
    keys.reserve(src->rows.size());
    for (std::size_t r { 0U }; r < src->rows.size(); ++r) {
        const std::vector<std::string>& row { src->rows[r] };
        const std::string_view cell { (col < row.size()) ? std::string_view(row[col]) : "" };
        std::int64_t num { 0 };
        const std::from_chars_result parsed { std::from_chars(cell.data(), cell.data() + cell.size(), num) };
        const bool isInt { (parsed.ec == std::errc {}) && (parsed.ptr == (cell.data() + cell.size())) };
        keys.push_back(SortKey { r, isInt, num, cell });
    }
    std::sort(keys.begin(), keys.end(),
        [desc](const SortKey& lhs, const SortKey& rhs) { return compareSortKeys(lhs, rhs, desc); });
    TableData out;
    out.columns = src->columns;
    out.rows.reserve(keys.size());
    for (const SortKey& key : keys) {
        out.rows.push_back(src->rows[key.rowIdx]);
    }
    return Value(std::move(out));
}

/// @brief Sort a `Table` by column or a `List` by value.
/// @param[in] stage Command stage arguments.
/// @param[in] input Upstream value.
/// @return Sorted value or `ShellError`.
/// @satisfies VICTORIOS-VSH-017
[[nodiscard]] std::expected<Value, ShellError> builtinSort(const ResolvedStage& stage, const Value& input)
{
    const bool desc { std::find(stage.args.begin(), stage.args.end(), "--desc") != stage.args.end() };
    if (input.kind() == ValueKind::Table) {
        const TableData* src { input.asTable() };
        std::size_t col { 0U };
        for (const std::string& arg : stage.args) {
            if (arg != "--desc") {
                col = findColumnIndex(*src, arg);
                if (col >= src->columns.size()) {
                    return std::unexpected(ShellError { 2, "runtime", "sort: unknown column: " + arg });
                }
                break;
            }
        }
        return sortTableByColumn(src, col, desc);
    }
    if (input.kind() == ValueKind::List) {
        Value::List out { *input.asList() };
        std::sort(out.begin(), out.end(), [desc](const Value& lhs, const Value& rhs) {
            const std::string a { lhs.toText() };
            const std::string b { rhs.toText() };
            return desc ? (a > b) : (a < b);
        });
        return Value(std::move(out));
    }
    return input;
}

/// @brief Take the first `N` rows or list items.
/// @param[in] stage Command stage arguments.
/// @param[in] input Upstream value.
/// @return Truncated value or `ShellError`.
/// @satisfies VICTORIOS-VSH-017
[[nodiscard]] std::expected<Value, ShellError> builtinTake(const ResolvedStage& stage, const Value& input)
{
    if (stage.args.empty()) {
        return std::unexpected(ShellError { 2, "runtime", "usage: take <count>" });
    }
    const std::expected<std::int64_t, ShellError> parsed { parseArgInt(stage.args[0]) };
    if (!parsed.has_value() || (*parsed < 0)) {
        return std::unexpected(ShellError { 2, "runtime", "take requires a non-negative integer" });
    }
    const std::size_t limit { static_cast<std::size_t>(*parsed) };
    if (input.kind() == ValueKind::Table) {
        TableData out { *input.asTable() };
        if (out.rows.size() > limit) {
            out.rows.resize(limit);
        }
        return Value(std::move(out));
    }
    if (input.kind() == ValueKind::List) {
        Value::List out { *input.asList() };
        if (out.size() > limit) {
            out.resize(limit);
        }
        return Value(std::move(out));
    }
    return input;
}

/// @brief Read the current working directory without throwing filesystem exceptions.
/// @return Current directory path or `ShellError`.
/// @satisfies VICTORIOS-VSH-018
[[nodiscard]] std::expected<std::string, ShellError> safeCurrentPath()
{
    std::error_code ec;
    const std::filesystem::path cwd { std::filesystem::current_path(ec) };
    if (ec) {
        return std::unexpected(ShellError { 1, "runtime", "cannot determine current directory: " + ec.message() });
    }
    return cwd.string();
}

/// @brief Normalise a filesystem path to canonical absolute form without throwing.
/// @param[in] path Input path.
/// @return Normalised path string.
/// @satisfies VICTORIOS-VSH-018
[[nodiscard]] std::string normaliseFsPath(const std::filesystem::path& path)
{
    std::error_code ec;
    const std::filesystem::path canon { std::filesystem::weakly_canonical(path, ec) };
    return ec ? path.lexically_normal().string() : canon.string();
}

/// @brief Implement directory change updating frecency and `.vsh-env.json` guards.
/// @param[in] target Target directory path.
/// @param[in,out] ctx Builtin runtime context.
/// @return Null value on success or `ShellError`.
/// @satisfies VICTORIOS-VSH-018
[[nodiscard]] std::expected<Value, ShellError> changeDirectory(std::string_view target, BuiltinContext& ctx)
{
    const std::string targetStr { target };
    if (chdir(targetStr.c_str()) != 0) {
        return std::unexpected(ShellError { 1, "runtime", "cd: cannot enter directory: " + targetStr });
    }
    const std::expected<std::string, ShellError> cwd { safeCurrentPath() };
    if (!cwd.has_value()) {
        return std::unexpected(cwd.error());
    }
    ctx.frecency.recordVisit(*cwd, static_cast<std::int64_t>(std::time(nullptr)));
    const std::expected<bool, std::string> entered { ctx.envGuard.onEnterDirectory(*cwd, ctx.allowlist, ctx.envOps) };
    if (!entered.has_value()) {
        return std::unexpected(ShellError { 1, "runtime", entered.error() });
    }
    const std::vector<lineedit::PluginCallResult> ignored { ctx.plugins.invokeHook(lineedit::PluginHook::OnChdir, {}) };
    if (!ignored.empty()) {
        return Value {};
    }
    return Value {};
}

/// @brief Persist the active env allowlist file when configured.
/// @param[in] ctx Builtin runtime context.
/// @return Empty expected on success, or `ShellError`.
/// @satisfies VICTORIOS-VSH-018
[[nodiscard]] std::expected<void, ShellError> saveAllowlistIfConfigured(const BuiltinContext& ctx)
{
    if (ctx.allowlistFile.empty()) {
        return {};
    }
    const std::expected<void, std::string> saved { ctx.allowlist.saveToFile(ctx.allowlistFile) };
    if (!saved.has_value()) {
        return std::unexpected(ShellError { 1, "runtime", saved.error() });
    }
    return {};
}

/// @brief Allowlist a `.vsh-env.json` manifest and apply it only when inside its directory.
/// @param[in] stage Command arguments.
/// @param[in,out] ctx Builtin runtime context.
/// @return Approved digest string or `ShellError`.
/// @satisfies VICTORIOS-VSH-018
[[nodiscard]] std::expected<Value, ShellError> envAllowSubcommand(const ResolvedStage& stage, BuiltinContext& ctx)
{
    const std::expected<std::string, ShellError> cwd { safeCurrentPath() };
    if (!cwd.has_value()) {
        return std::unexpected(cwd.error());
    }
    const std::string manifest { (stage.args.size() >= 2U) ? stage.args[1] : (*cwd + "/.vsh-env.json") };
    const std::expected<std::string, std::string> digest { ctx.allowlist.allowFile(manifest) };
    if (!digest.has_value()) {
        return std::unexpected(ShellError { 1, "runtime", digest.error() });
    }
    const std::expected<void, ShellError> saved { saveAllowlistIfConfigured(ctx) };
    if (!saved.has_value()) {
        return std::unexpected(saved.error());
    }
    const std::string manifestDir { normaliseFsPath(std::filesystem::path(manifest).parent_path()) };
    if (manifestDir == normaliseFsPath(*cwd)) {
        const std::expected<bool, std::string> entered { ctx.envGuard.onEnterDirectory(
            manifestDir, ctx.allowlist, ctx.envOps) };
        if (!entered.has_value()) {
            return std::unexpected(ShellError { 1, "runtime", entered.error() });
        }
    }
    return Value(*digest);
}

/// @brief Revoke a `.vsh-env.json` manifest and roll back only when active.
/// @param[in] stage Command arguments.
/// @param[in,out] ctx Builtin runtime context.
/// @return Boolean removal result or `ShellError`.
/// @satisfies VICTORIOS-VSH-018
[[nodiscard]] std::expected<Value, ShellError> envRevokeSubcommand(const ResolvedStage& stage, BuiltinContext& ctx)
{
    std::string manifest;
    if (stage.args.size() >= 2U) {
        manifest = stage.args[1];
    } else {
        const std::expected<std::string, ShellError> cwd { safeCurrentPath() };
        if (!cwd.has_value()) {
            return std::unexpected(cwd.error());
        }
        manifest = *cwd + "/.vsh-env.json";
    }
    const std::string normManifest { normaliseFsPath(manifest) };
    const bool removed { ctx.allowlist.revoke(normManifest) };
    if (normManifest == ctx.envGuard.activeManifest()) {
        ctx.envGuard.onLeaveDirectory(ctx.envOps);
    }
    const std::expected<void, ShellError> saved { saveAllowlistIfConfigured(ctx) };
    return saved.has_value() ? std::expected<Value, ShellError>(Value(removed)) : std::unexpected(saved.error());
}

/// @brief Implement `env` inspection, mutation, and `.vsh-env.json` allowlist subcommands.
/// @param[in] stage Command stage arguments.
/// @param[in,out] ctx Builtin runtime context.
/// @return Result `Value` or `ShellError`.
/// @satisfies VICTORIOS-VSH-018
[[nodiscard]] std::expected<Value, ShellError> builtinEnv(const ResolvedStage& stage, BuiltinContext& ctx)
{
    const std::string sub { stage.args.empty() ? "status" : stage.args[0] };
    if (sub == "status") {
        Value::Record rec;
        rec.emplace_back("activeManifest", Value(std::string(ctx.envGuard.activeManifest())));
        rec.emplace_back("allowlistCount", Value(static_cast<std::int64_t>(ctx.allowlist.entries().size())));
        return Value(std::move(rec));
    }
    if (sub == "allow") {
        return envAllowSubcommand(stage, ctx);
    }
    if (sub == "revoke") {
        return envRevokeSubcommand(stage, ctx);
    }
    if ((sub == "set") && (stage.args.size() >= 3U)) {
        return Value(ctx.envOps.setVar(stage.args[1], stage.args[2]));
    }
    if ((sub == "get") && (stage.args.size() >= 2U)) {
        const std::optional<std::string> val { ctx.envOps.getVar(stage.args[1]) };
        return val.has_value() ? Value(*val) : Value {};
    }
    return std::unexpected(ShellError { 2, "runtime", "usage: env [status|allow|revoke|set K V|get K]" });
}

/// @brief Handle `from` and `to` format conversion builtins.
/// @param[in] stage Command stage arguments.
/// @param[in] input Upstream pipeline value.
/// @return Converted value or `ShellError`.
/// @satisfies VICTORIOS-VSH-017
[[nodiscard]] std::expected<Value, ShellError> builtinConvert(const ResolvedStage& stage, const Value& input)
{
    if (stage.args.empty()) {
        return std::unexpected(ShellError { 2, "runtime", "usage: " + stage.name + " <json|lines>" });
    }
    const std::string_view fmt { stage.args[0] };
    if (stage.name == "from") {
        if (fmt == "json") {
            const std::expected<Value, std::string> parsed { valueFromJson(input.toText()) };
            if (!parsed.has_value()) {
                return std::unexpected(ShellError { 1, "runtime", "from json: " + parsed.error() });
            }
            return *parsed;
        }
        if (fmt == "lines") {
            return valueFromLines(input.toText());
        }
    } else {
        if (fmt == "json") {
            const std::expected<std::string, std::string> text { valueToJson(input) };
            if (!text.has_value()) {
                return std::unexpected(ShellError { 1, "runtime", "to json: " + text.error() });
            }
            return Value(*text);
        }
        if (fmt == "lines") {
            return Value(valueToLines(input));
        }
    }
    return std::unexpected(ShellError { 2, "runtime", "unsupported format: " + std::string(fmt) });
}

/// @brief Build a `Table` listing all loaded `WSBC` plugins.
/// @param[in] ctx Builtin runtime context.
/// @return Table value of plugin names, digest prefixes, and grant counts.
/// @satisfies VICTORIOS-VSH-029
[[nodiscard]] Value builtinPlugins(const BuiltinContext& ctx)
{
    TableData table;
    table.columns = { "name", "sha256", "grants" };
    for (const lineedit::LoadedPlugin& plug : ctx.plugins.plugins()) {
        table.rows.push_back(
            { plug.spec.name, plug.spec.expectedSha256.substr(0U, 12U), std::to_string(plug.spec.grants.size()) });
    }
    return Value(std::move(table));
}

/// @brief Build a `List` value containing all stored command history lines.
/// @param[in] ctx Builtin runtime context.
/// @return List value of history entries.
/// @satisfies VICTORIOS-VSH-029
[[nodiscard]] Value builtinHistory(const BuiltinContext& ctx)
{
    Value::List list;
    for (const std::string& entry : ctx.history.entries()) {
        list.emplace_back(entry);
    }
    return Value(std::move(list));
}

/// @brief Jump to the highest-ranked frecency directory matching `stage.args`.
/// @param[in] stage Command stage arguments.
/// @param[in,out] ctx Builtin runtime context.
/// @return Result `Value` or `ShellError`.
/// @satisfies VICTORIOS-VSH-029
[[nodiscard]] std::expected<Value, ShellError> builtinJump(const ResolvedStage& stage, BuiltinContext& ctx)
{
    const std::string query { stage.args.empty() ? "" : stage.args[0] };
    const std::optional<std::string_view> hit { ctx.frecency.queryBest(
        query, static_cast<std::int64_t>(std::time(nullptr))) };
    if (!hit.has_value()) {
        return std::unexpected(ShellError { 1, "runtime", "z: no directory matched '" + query + "'" });
    }
    return changeDirectory(*hit, ctx);
}

/// @brief Validate optional integer status and request shell exit.
/// @param[in] stage Command arguments.
/// @param[in,out] ctx Builtin runtime context.
/// @return Null value or `ShellError` on invalid status.
/// @satisfies VICTORIOS-VSH-018
[[nodiscard]] std::expected<Value, ShellError> builtinExit(const ResolvedStage& stage, BuiltinContext& ctx)
{
    int code { 0 };
    if (!stage.args.empty()) {
        const std::expected<std::int64_t, ShellError> parsed { parseArgInt(stage.args[0]) };
        if (!parsed.has_value()) {
            return std::unexpected(parsed.error());
        }
        code = static_cast<int>(*parsed);
    }
    if (ctx.evaluator != nullptr) {
        ctx.evaluator->requestExit(code);
    }
    return Value {};
}

/// @brief Execute navigation, environment, history, plugin, help, and exit builtins.
/// @param[in] stage Resolved stage.
/// @param[in,out] ctx Builtin runtime context.
/// @return Result `Value`, or `ShellError`.
/// @satisfies VICTORIOS-VSH-018
[[nodiscard]] std::expected<Value, ShellError> runSessionBuiltin(const ResolvedStage& stage, BuiltinContext& ctx)
{
    const std::string_view name { stage.name };
    if (name == "pwd") {
        const std::expected<std::string, ShellError> cwd { safeCurrentPath() };
        return cwd.has_value() ? std::expected<Value, ShellError>(Value(*cwd)) : std::unexpected(cwd.error());
    }
    if (name == "cd") {
        const std::string fallback { ctx.envOps.getVar("HOME").value_or("/") };
        return changeDirectory(stage.args.empty() ? fallback : stage.args[0], ctx);
    }
    if (name == "z") {
        return builtinJump(stage, ctx);
    }
    if (name == "env") {
        return builtinEnv(stage, ctx);
    }
    if (name == "history") {
        return builtinHistory(ctx);
    }
    if (name == "plugins") {
        return builtinPlugins(ctx);
    }
    if (name == "help") {
        return Value(std::string("Builtins: ls, where, select, sort, take, count, from, to, echo, cd, pwd, z, env, "
                                 "history, plugins, help, exit"));
    }
    if (name == "exit") {
        return builtinExit(stage, ctx);
    }
    return std::unexpected(ShellError { 127, "runtime", "unknown builtin: " + stage.name });
}

/// @brief Join command arguments with spaces for the `echo` builtin.
/// @param[in] stage Command stage arguments.
/// @return Joined string `Value`.
/// @satisfies VICTORIOS-VSH-029
[[nodiscard]] Value builtinEcho(const ResolvedStage& stage)
{
    std::string joined;
    for (std::size_t i { 0U }; i < stage.args.size(); ++i) {
        if (i > 0U) {
            joined.push_back(' ');
        }
        joined.append(stage.args[i]);
    }
    return Value(std::move(joined));
}

/// @brief Count rows, list items, or scalar presence.
/// @param[in] input Upstream pipeline value.
/// @return Integer count `Value`.
/// @satisfies VICTORIOS-VSH-029
[[nodiscard]] Value builtinCount(const Value& input) noexcept
{
    if (input.kind() == ValueKind::Table) {
        return Value(static_cast<std::int64_t>(input.asTable()->rows.size()));
    }
    if (input.kind() == ValueKind::List) {
        return Value(static_cast<std::int64_t>(input.asList()->size()));
    }
    return Value(static_cast<std::int64_t>(input.isNull() ? 0 : 1));
}

/// @brief Execute data-transformation builtins.
/// @param[in] stage Resolved stage.
/// @param[in] input Upstream value.
/// @return Optional result when `stage.name` matched a data builtin.
/// @satisfies VICTORIOS-VSH-029
[[nodiscard]] std::optional<std::expected<Value, ShellError>> tryRunDataBuiltin(
    const ResolvedStage& stage, const Value& input)
{
    const std::string_view name { stage.name };
    if (name == "ls") {
        return builtinLs(stage);
    }
    if (name == "where") {
        return builtinWhere(stage, input);
    }
    if (name == "select") {
        return builtinSelect(stage, input);
    }
    if (name == "sort") {
        return builtinSort(stage, input);
    }
    if (name == "take") {
        return builtinTake(stage, input);
    }
    if (name == "count") {
        return builtinCount(input);
    }
    if ((name == "from") || (name == "to")) {
        return builtinConvert(stage, input);
    }
    return (name == "echo") ? std::optional<std::expected<Value, ShellError>>(builtinEcho(stage)) : std::nullopt;
}

} // namespace

/// @satisfies VICTORIOS-VSH-017
bool isBuiltin(std::string_view name) noexcept
{
    return std::find(kBuiltins.begin(), kBuiltins.end(), name) != kBuiltins.end();
}

/// @satisfies VICTORIOS-VSH-017
std::vector<std::string> builtinNames()
{
    std::vector<std::string> names;
    names.reserve(kBuiltins.size());
    for (const std::string_view entry : kBuiltins) {
        names.emplace_back(entry);
    }
    return names;
}

/// @satisfies VICTORIOS-VSH-017
std::expected<Value, ShellError> runBuiltin(const ResolvedStage& stage, const Value& input, BuiltinContext& ctx)
{
    const std::optional<std::expected<Value, ShellError>> dataRes { tryRunDataBuiltin(stage, input) };
    if (dataRes.has_value()) {
        return *dataRes;
    }
    return runSessionBuiltin(stage, ctx);
}

} // namespace vsh
