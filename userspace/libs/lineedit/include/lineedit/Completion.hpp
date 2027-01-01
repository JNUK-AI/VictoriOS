#pragma once

#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lineedit {

/// @brief Single completion candidate with optional help description.
/// @satisfies VICTORIOS-LINEEDIT-009
struct CompletionItem final {
    /// @brief Replacement token text inserted into the buffer.
    std::string text;
    /// @brief Short human-readable description shown in the menu.
    std::string description;
    /// @brief True when the candidate represents a filesystem directory.
    bool isDirectory { false };
};

/// @brief Declarative completion specification loaded from validated `JSON`.
/// @satisfies VICTORIOS-LINEEDIT-009
struct CompletionSchema final {
    /// @brief Command name matched as the first token.
    std::string command;
    /// @brief Subcommand candidates and descriptions.
    std::vector<CompletionItem> subcommands;
    /// @brief Flag option candidates and descriptions.
    std::vector<CompletionItem> flags;
    /// @brief Positional argument type (`file`, `dir`, `enum`, or `env`).
    std::string argType { "file" };
    /// @brief Allowed values when `argType == "enum"`.
    std::vector<std::string> enumValues;
};

/// @brief Bounded interactive completion menu state tracking active selection.
/// @satisfies VICTORIOS-LINEEDIT-009
struct CompletionMenuState final {
    /// @brief True while the menu overlay is visible.
    bool active { false };
    /// @brief Current filtered completion candidates.
    std::vector<CompletionItem> items;
    /// @brief Selected index clamped inside `[0, items.size() - 1]`.
    std::size_t selectedIndex { 0U };
    /// @brief Buffer byte offset where the replaced prefix begins.
    std::size_t prefixStart { 0U };

    /// @brief Open the menu with a candidate list and replacement offset.
    /// @param[in] newItems Candidate entries to show.
    /// @param[in] startOffset Buffer offset where the token starts.
    void open(std::vector<CompletionItem> newItems, std::size_t startOffset);

    /// @brief Advance selection forward with wrap-around.
    void next() noexcept;

    /// @brief Move selection backward with wrap-around.
    void prev() noexcept;

    /// @brief Return the currently selected item text when active.
    /// @return Selected completion text, or `std::nullopt`.
    [[nodiscard]] std::optional<std::string_view> selectedText() const noexcept;

    /// @brief Close and clear the completion menu.
    void dismiss() noexcept;
};

/// @brief Registry validating declarative `JSON` completion schemas and ranking matches.
/// @satisfies VICTORIOS-LINEEDIT-009
class CompletionRegistry final {
public:
    /// @brief Parse, schema-validate, and register one `JSON` completion manifest.
    /// @param[in] jsonText Raw `JSON` text describing a command schema.
    /// @return Empty expected on success, or a diagnostic error string.
    [[nodiscard]] std::expected<void, std::string> registerSchemaJson(std::string_view jsonText);

    /// @brief Load every `*.json` completion schema inside a directory.
    /// @param[in] dirPath Directory containing schema manifests.
    /// @return Number of schemas loaded on success, or an error string.
    [[nodiscard]] std::expected<std::size_t, std::string> loadDirectory(std::string_view dirPath);

    /// @brief Compute ranked completion candidates for the token ending at `cursor`.
    /// @param[in] line Complete line buffer text.
    /// @param[in] cursor Cursor byte offset inside `line`.
    /// @param[in] knownCommands Builtin and executable names for first-word completion.
    /// @return Ranked candidate list.
    [[nodiscard]] std::vector<CompletionItem> complete(
        std::string_view line, std::size_t cursor, const std::vector<std::string>& knownCommands) const;

    /// @brief Return the number of registered command schemas.
    /// @return Schema count.
    [[nodiscard]] std::size_t size() const noexcept;

private:
    /// @brief Registered validated command completion schemas.
    std::vector<CompletionSchema> m_schemas;
};

} // namespace lineedit
