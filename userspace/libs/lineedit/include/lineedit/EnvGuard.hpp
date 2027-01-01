#pragma once

#include <expected>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lineedit {

/// @brief Declarative `.vsh-env.json` patch containing zero executable code.
/// @satisfies VICTORIOS-LINEEDIT-014
struct EnvPatch final {
    /// @brief Key-value variables to set upon entering the directory.
    std::vector<std::pair<std::string, std::string>> setVars;
    /// @brief Variable names to remove upon entering the directory.
    std::vector<std::string> unsetVars;
    /// @brief Entries prepended to `PATH`.
    std::vector<std::string> pathPrepend;
    /// @brief Entries appended to `PATH`.
    std::vector<std::string> pathAppend;
};

/// @brief Prior environment variable snapshot captured before applying a patch.
/// @satisfies VICTORIOS-LINEEDIT-014
struct SavedEnvVar final {
    /// @brief Variable name.
    std::string name;
    /// @brief True when the variable existed before patch application.
    bool existed { false };
    /// @brief Previous value when `existed == true`.
    std::string value;
};

/// @brief Abstract environment mutation interface supporting deterministic unit tests.
/// @satisfies VICTORIOS-LINEEDIT-014
class EnvOps {
public:
    /// @brief Destroy the environment interface polymorphically.
    virtual ~EnvOps() noexcept = default;
    /// @brief Construct a default environment interface.
    EnvOps() noexcept = default;
    /// @brief Copy-construct an environment interface.
    EnvOps(const EnvOps&) noexcept = default;
    /// @brief Copy-assign an environment interface.
    /// @return Reference to `*this`.
    EnvOps& operator=(const EnvOps&) noexcept = default;
    /// @brief Move-construct an environment interface.
    EnvOps(EnvOps&&) noexcept = default;
    /// @brief Move-assign an environment interface.
    /// @return Reference to `*this`.
    EnvOps& operator=(EnvOps&&) noexcept = default;

    /// @brief Read the current value of an environment variable.
    /// @param[in] name Variable name.
    /// @return Value copy when set, or `std::nullopt`.
    [[nodiscard]] virtual std::optional<std::string> getVar(std::string_view name) const = 0;

    /// @brief Set or overwrite an environment variable.
    /// @param[in] name Variable name.
    /// @param[in] value Variable value.
    /// @return True on success.
    [[nodiscard]] virtual bool setVar(std::string_view name, std::string_view value) = 0;

    /// @brief Remove an environment variable.
    /// @param[in] name Variable name.
    /// @return True on success.
    [[nodiscard]] virtual bool unsetVar(std::string_view name) = 0;
};

/// @brief POSIX environment adapter backed by `getenv`, `setenv`, and `unsetenv`.
/// @satisfies VICTORIOS-LINEEDIT-014
class PosixEnvOps final : public EnvOps {
public:
    /// @brief Read an environment variable from the current process.
    /// @param[in] name Variable name.
    /// @return Current value or `std::nullopt`.
    [[nodiscard]] std::optional<std::string> getVar(std::string_view name) const override;

    /// @brief Set an environment variable in the current process.
    /// @param[in] name Variable name.
    /// @param[in] value New variable value.
    /// @return True on success.
    [[nodiscard]] bool setVar(std::string_view name, std::string_view value) override;

    /// @brief Unset an environment variable in the current process.
    /// @param[in] name Variable name.
    /// @return True on success.
    [[nodiscard]] bool unsetVar(std::string_view name) override;
};

/// @brief Parse and schema-validate one declarative `.vsh-env.json` manifest string.
/// @param[in] jsonText Raw `JSON` manifest text.
/// @return Parsed `EnvPatch` on success, or a diagnostic error string.
/// @satisfies VICTORIOS-LINEEDIT-014
[[nodiscard]] std::expected<EnvPatch, std::string> parseEnvPatchJson(std::string_view jsonText);

/// @brief Persistent allowlist mapping manifest paths to pinned `SHA-256` digests.
/// @satisfies VICTORIOS-LINEEDIT-015
class EnvAllowlist final {
public:
    /// @brief Allowlist the manifest file at `manifestPath` using its current `SHA-256` digest.
    /// @param[in] manifestPath Full path to `.vsh-env.json`.
    /// @return Recorded digest on success, or a diagnostic error string.
    [[nodiscard]] std::expected<std::string, std::string> allowFile(std::string_view manifestPath);

    /// @brief Record an explicit path-to-digest approval entry.
    /// @param[in] manifestPath Canonical manifest path.
    /// @param[in] sha256 Lowercase 64-character `SHA-256` digest.
    void allowDigest(std::string_view manifestPath, std::string_view sha256);

    /// @brief Remove a manifest path from the allowlist.
    /// @param[in] manifestPath Manifest path to revoke.
    /// @return True when an entry was removed.
    bool revoke(std::string_view manifestPath);

    /// @brief Check whether `manifestPath` is approved for the exact `actualSha256` digest.
    /// @param[in] manifestPath Manifest path to check.
    /// @param[in] actualSha256 Computed `SHA-256` digest of the file.
    /// @return True only when the path exists in the allowlist and digests match identically.
    [[nodiscard]] bool isAllowed(std::string_view manifestPath, std::string_view actualSha256) const noexcept;

    /// @brief Load allowlist entries from a `JSON` object file.
    /// @param[in] path Source `JSON` file path.
    /// @return Empty expected on success, or an error string.
    [[nodiscard]] std::expected<void, std::string> loadFromFile(std::string_view path);

    /// @brief Save allowlist entries as a compact `JSON` object file.
    /// @param[in] path Destination `JSON` file path.
    /// @return Empty expected on success, or an error string.
    [[nodiscard]] std::expected<void, std::string> saveToFile(std::string_view path) const;

    /// @brief Read-only view of all approved entries.
    /// @return Map of manifest path to expected `SHA-256` digest.
    [[nodiscard]] const std::map<std::string, std::string>& entries() const noexcept;

private:
    /// @brief Approved `(manifestPath -> sha256Hex)` entries.
    std::map<std::string, std::string> m_entries;
};

/// @brief Rollback-safe directory environment guard applying only allowlisted `.vsh-env.json` files.
/// @satisfies VICTORIOS-LINEEDIT-015
class EnvGuard final {
public:
    /// @brief Enter `directory`, restoring prior state and applying any approved manifest.
    /// @param[in] directory Directory path being entered.
    /// @param[in] allowlist Approved `(path -> sha256)` table.
    /// @param[in,out] envOps Target environment mutation interface.
    /// @return True when a manifest was applied, false when none applied, or an error string.
    [[nodiscard]] std::expected<bool, std::string> onEnterDirectory(
        std::string_view directory, const EnvAllowlist& allowlist, EnvOps& envOps);

    /// @brief Restore the exact pre-entry environment snapshot and clear active overlay state.
    /// @param[in,out] envOps Target environment mutation interface.
    void onLeaveDirectory(EnvOps& envOps);

    /// @brief Return the manifest path currently active, or empty when inactive.
    /// @return Active manifest path view.
    [[nodiscard]] std::string_view activeManifest() const noexcept;

private:
    /// @brief Apply a validated patch while recording prior variable values, rolling back on any failure.
    /// @param[in] patch Declarative patch to apply.
    /// @param[in] baseDir Directory containing the manifest for resolving relative `PATH` entries.
    /// @param[in,out] envOps Target environment mutation interface.
    /// @return True when every environment mutation succeeded, or false after rollback.
    [[nodiscard]] bool applyPatch(const EnvPatch& patch, std::string_view baseDir, EnvOps& envOps);

    /// @brief Currently active manifest file path, or empty.
    std::string m_activeManifest;
    /// @brief Active manifest digest used to detect on-disk modifications.
    std::string m_activeDigest;
    /// @brief Ordered snapshot of variables modified by the active patch.
    std::vector<SavedEnvVar> m_savedVars;
};

} // namespace lineedit
