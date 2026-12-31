#include "lineedit/Completion.hpp"

#include "lineedit/History.hpp"
#include "json/Parser.hpp"
#include "json/Schema.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <fstream>
#include <iterator>

namespace lineedit {

namespace {

/// @brief Draft-07 schema governing declarative command completion manifests.
constexpr std::string_view kCompletionSchemaJson { R"({
  "type": "object",
  "additionalProperties": false,
  "required": ["command"],
  "properties": {
    "command": { "type": "string", "minLength": 1 },
    "subcommands": {
      "type": "array",
      "items": {
        "type": "object",
        "additionalProperties": false,
        "required": ["name"],
        "properties": {
          "name": { "type": "string", "minLength": 1 },
          "description": { "type": "string" }
        }
      }
    },
    "flags": {
      "type": "array",
      "items": {
        "type": "object",
        "additionalProperties": false,
        "required": ["name"],
        "properties": {
          "name": { "type": "string", "minLength": 1 },
          "description": { "type": "string" }
        }
      }
    },
    "argType": { "type": "string", "enum": ["file", "dir", "enum", "env"] },
    "enumValues": { "type": "array", "items": { "type": "string" } }
  }
})" };

/// @brief Extract a list of `CompletionItem` records from a validated JSON array member.
/// @param[in] obj Root schema JSON object.
/// @param[in] key Member key (`subcommands` or `flags`).
/// @return Extracted item vector.
/// @satisfies VICTORIOS-LINEEDIT-010
[[nodiscard]] std::vector<CompletionItem> readItems(const json::Value& obj, std::string_view key)
{
    std::vector<CompletionItem> out;
    const json::Value* arrVal { obj.find(key) };
    if ((arrVal == nullptr) || !arrVal->isArray()) {
        return out;
    }
    for (const json::Value& elem : arrVal->asArray()) {
        const json::Value* nameVal { elem.find("name") };
        const json::Value* descVal { elem.find("description") };
        if ((nameVal != nullptr) && nameVal->isString()) {
            const std::string desc { ((descVal != nullptr) && descVal->isString()) ? descVal->asString() : "" };
            out.push_back(CompletionItem { nameVal->asString(), desc, false });
        }
    }
    return out;
}

/// @brief Append scored candidates matching `prefix` into `scored`.
/// @param[in] items Candidate items to test.
/// @param[in] prefix Current token prefix.
/// @param[in,out] scored Output scored pair vector.
/// @satisfies VICTORIOS-LINEEDIT-010
void scoreCandidates(const std::vector<CompletionItem>& items, std::string_view prefix,
    std::vector<std::pair<std::int64_t, CompletionItem>>& scored)
{
    for (const CompletionItem& item : items) {
        const std::optional<std::int64_t> score { fuzzyScore(prefix, item.text) };
        if (score.has_value()) {
            scored.emplace_back(*score, item);
        }
    }
}

/// @brief Build a completion item for a matching filesystem directory entry.
/// @param[in] name Entry base name.
/// @param[in] base Required prefix filter.
/// @param[in] full Full path to stat.
/// @param[in] dirsOnly True to restrict results to directories.
/// @return Populated `CompletionItem`, or `std::nullopt` when skipped.
/// @satisfies VICTORIOS-LINEEDIT-010
[[nodiscard]] std::optional<CompletionItem> tryMakePathItem(
    const std::string& name, std::string_view base, const std::string& full, bool dirsOnly)
{
    if ((name == ".") || (name == "..") || !name.starts_with(base)) {
        return std::nullopt;
    }
    struct stat st {};
    const bool isDir { (stat(full.c_str(), &st) == 0) && S_ISDIR(st.st_mode) };
    if (dirsOnly && !isDir) {
        return std::nullopt;
    }
    return CompletionItem { full + (isDir ? "/" : ""), isDir ? "directory" : "file", isDir };
}

/// @brief Collect filesystem path completions matching `prefix`.
/// @param[in] prefix Partial filesystem path token.
/// @param[in] dirsOnly True to restrict results to directories.
/// @return Matching filesystem `CompletionItem` records.
/// @satisfies VICTORIOS-LINEEDIT-010
[[nodiscard]] std::vector<CompletionItem> completeFilesystem(std::string_view prefix, bool dirsOnly)
{
    std::vector<CompletionItem> out;
    const std::size_t slash { prefix.rfind('/') };
    const std::string dirPath { (slash == std::string_view::npos) ? "." : std::string(prefix.substr(0U, slash + 1U)) };
    const std::string_view base { (slash == std::string_view::npos) ? prefix : prefix.substr(slash + 1U) };
    DIR* dir { opendir(dirPath.c_str()) };
    if (dir == nullptr) {
        return out;
    }
    for (std::size_t count { 0U }; (count < 16384U) && (out.size() < 256U); ++count) {
        const struct dirent* entry { readdir(dir) };
        if (entry == nullptr) {
            break;
        }
        const std::string name { entry->d_name };
        const std::string full { ((slash == std::string_view::npos) ? "" : dirPath) + name };
        const std::optional<CompletionItem> item { tryMakePathItem(name, base, full, dirsOnly) };
        if (item.has_value()) {
            out.push_back(*item);
        }
    }
    const int closed { closedir(dir) };
    if (closed != 0) {
        return out;
    }
    return out;
}

/// @brief Extract the active token prefix and first command word before `cursor`.
/// @param[in] line Full input line.
/// @param[in] cursor Cursor offset.
/// @param[out] isFirstWord True when completing the command name.
/// @param[out] firstWord Resolved command word when `isFirstWord == false`.
/// @return Token prefix view ending at `cursor`.
/// @satisfies VICTORIOS-LINEEDIT-010
[[nodiscard]] std::string_view splitActiveToken(
    std::string_view line, std::size_t cursor, bool& isFirstWord, std::string_view& firstWord) noexcept
{
    const std::size_t clamped { (cursor <= line.size()) ? cursor : line.size() };
    const std::string_view before { line.substr(0U, clamped) };
    const std::size_t sep { before.find_last_of("|;&{") };
    const std::string_view segment { (sep == std::string_view::npos) ? before : before.substr(sep + 1U) };
    const std::size_t tokenSpace { segment.find_last_of(" \t") };
    if (tokenSpace == std::string_view::npos) {
        isFirstWord = true;
        firstWord   = "";
        return segment;
    }
    const std::size_t cmdStart { segment.find_first_not_of(" \t") };
    if ((cmdStart == std::string_view::npos) || (cmdStart >= tokenSpace)) {
        isFirstWord = true;
        firstWord   = "";
        return segment.substr(tokenSpace + 1U);
    }
    const std::size_t cmdEnd { segment.find_first_of(" \t", cmdStart) };
    isFirstWord = false;
    firstWord   = segment.substr(cmdStart, cmdEnd - cmdStart);
    return segment.substr(tokenSpace + 1U);
}

} // namespace

/// @satisfies VICTORIOS-LINEEDIT-011
void CompletionMenuState::open(std::vector<CompletionItem> newItems, std::size_t startOffset)
{
    if (newItems.empty()) {
        dismiss();
        return;
    }
    active        = true;
    items         = std::move(newItems);
    selectedIndex = 0U;
    prefixStart   = startOffset;
}

/// @satisfies VICTORIOS-LINEEDIT-011
void CompletionMenuState::next() noexcept
{
    if (!active || items.empty()) {
        return;
    }
    selectedIndex = (selectedIndex + 1U) % items.size();
}

/// @satisfies VICTORIOS-LINEEDIT-011
void CompletionMenuState::prev() noexcept
{
    if (!active || items.empty()) {
        return;
    }
    selectedIndex = (selectedIndex == 0U) ? (items.size() - 1U) : (selectedIndex - 1U);
}

/// @satisfies VICTORIOS-LINEEDIT-011
std::optional<std::string_view> CompletionMenuState::selectedText() const noexcept
{
    if (!active || items.empty() || (selectedIndex >= items.size())) {
        return std::nullopt;
    }
    return std::string_view { items[selectedIndex].text };
}

/// @satisfies VICTORIOS-LINEEDIT-011
void CompletionMenuState::dismiss() noexcept
{
    active = false;
    items.clear();
    selectedIndex = 0U;
    prefixStart   = 0U;
}

/// @satisfies VICTORIOS-LINEEDIT-010
std::expected<void, std::string> CompletionRegistry::registerSchemaJson(std::string_view jsonText)
{
    const std::expected<json::Value, json::ParseError> metaSchema { json::parse(kCompletionSchemaJson) };
    const std::expected<json::Value, json::ParseError> parsed { json::parse(jsonText) };
    if (!metaSchema.has_value() || !parsed.has_value()) {
        return std::unexpected("failed to parse completion schema JSON");
    }
    const std::expected<void, json::ValidationError> valid { json::validate(*parsed, *metaSchema) };
    if (!valid.has_value()) {
        return std::unexpected("completion schema validation failed: " + valid.error().detail);
    }
    CompletionSchema schema;
    const json::Value* cmdVal { parsed->find("command") };
    schema.command     = cmdVal->asString();
    schema.subcommands = readItems(*parsed, "subcommands");
    schema.flags       = readItems(*parsed, "flags");
    const json::Value* argVal { parsed->find("argType") };
    if ((argVal != nullptr) && argVal->isString()) {
        schema.argType = argVal->asString();
    }
    const json::Value* enumVal { parsed->find("enumValues") };
    if ((enumVal != nullptr) && enumVal->isArray()) {
        for (const json::Value& elem : enumVal->asArray()) {
            if (elem.isString()) {
                schema.enumValues.push_back(elem.asString());
            }
        }
    }
    m_schemas.push_back(std::move(schema));
    return {};
}

/// @satisfies VICTORIOS-LINEEDIT-010
std::expected<std::size_t, std::string> CompletionRegistry::loadDirectory(std::string_view dirPath)
{
    const std::string dirStr { dirPath };
    DIR* dir { opendir(dirStr.c_str()) };
    if (dir == nullptr) {
        return std::unexpected("failed to open completion directory: " + dirStr);
    }
    std::size_t loaded { 0U };
    for (std::size_t i { 0U }; i < 256U; ++i) {
        const struct dirent* entry { readdir(dir) };
        if (entry == nullptr) {
            break;
        }
        const std::string name { entry->d_name };
        if (!name.ends_with(".json")) {
            continue;
        }
        std::ifstream file(dirStr + "/" + name);
        if (!file.is_open()) {
            continue;
        }
        const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        if (registerSchemaJson(text).has_value()) {
            ++loaded;
        }
    }
    const int closed { closedir(dir) };
    if (closed != 0) {
        return std::unexpected("failed to close completion directory: " + dirStr);
    }
    return loaded;
}

/// @satisfies VICTORIOS-LINEEDIT-010
std::vector<CompletionItem> CompletionRegistry::complete(
    std::string_view line, std::size_t cursor, const std::vector<std::string>& knownCommands) const
{
    bool isFirstWord { true };
    std::string_view firstWord;
    const std::string_view prefix { splitActiveToken(line, cursor, isFirstWord, firstWord) };
    std::vector<std::pair<std::int64_t, CompletionItem>> scored;
    if (isFirstWord) {
        std::vector<CompletionItem> cmdItems;
        cmdItems.reserve(knownCommands.size());
        for (const std::string& cmd : knownCommands) {
            cmdItems.push_back(CompletionItem { cmd, "command", false });
        }
        scoreCandidates(cmdItems, prefix, scored);
    } else {
        const std::vector<CompletionSchema>::const_iterator it { std::find_if(m_schemas.begin(), m_schemas.end(),
            [firstWord](const CompletionSchema& s) { return s.command == firstWord; }) };
        if (it != m_schemas.end()) {
            if (prefix.starts_with('-')) {
                scoreCandidates(it->flags, prefix, scored);
            } else {
                scoreCandidates(it->subcommands, prefix, scored);
                for (const std::string& val : it->enumValues) {
                    const std::optional<std::int64_t> sc { fuzzyScore(prefix, val) };
                    if (sc.has_value()) {
                        scored.emplace_back(*sc, CompletionItem { val, "value", false });
                    }
                }
            }
        }
        if (scored.empty()) {
            const bool dirsOnly { (it != m_schemas.end()) && (it->argType == "dir") };
            scoreCandidates(completeFilesystem(prefix, dirsOnly), "", scored);
        }
    }
    std::sort(scored.begin(), scored.end(), [](const auto& lhs, const auto& rhs) {
        if (lhs.first != rhs.first) {
            return lhs.first > rhs.first;
        }
        return lhs.second.text < rhs.second.text;
    });
    std::vector<CompletionItem> result;
    result.reserve(scored.size());
    for (std::pair<std::int64_t, CompletionItem>& pair : scored) {
        result.push_back(std::move(pair.second));
    }
    return result;
}

/// @satisfies VICTORIOS-LINEEDIT-010
std::size_t CompletionRegistry::size() const noexcept
{
    return m_schemas.size();
}

} // namespace lineedit
