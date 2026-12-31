#pragma once

#include "vsh/Builtins.hpp"
#include "vsh/Evaluator.hpp"
#include "vsh/Value.hpp"

#include <expected>
#include <vector>

namespace vsh {

/// @brief Scoped RAII guard closing a POSIX file descriptor deterministically on exit.
/// @satisfies VICTORIOS-VSH-019
class FdGuard final {
public:
    /// @brief Wrap an existing file descriptor (or `-1` for empty).
    /// @param[in] fd File descriptor to own.
    explicit FdGuard(int fd = -1) noexcept;

    /// @brief Close the owned descriptor when non-negative.
    ~FdGuard() noexcept;

    /// @brief Disallow copy construction for unique descriptor ownership.
    FdGuard(const FdGuard&) = delete;
    /// @brief Disallow copy assignment for unique descriptor ownership.
    FdGuard& operator=(const FdGuard&) = delete;
    /// @brief Move-construct transferring ownership.
    /// @param[in,out] other Source guard.
    FdGuard(FdGuard&& other) noexcept;
    /// @brief Move-assign closing any prior descriptor.
    /// @param[in,out] other Source guard.
    /// @return Reference to `*this`.
    FdGuard& operator=(FdGuard&& other) noexcept;

    /// @brief Return the underlying descriptor without transferring ownership.
    /// @return File descriptor or `-1`.
    [[nodiscard]] int get() const noexcept;

    /// @brief Close the descriptor immediately and reset to `nextFd`.
    /// @param[in] nextFd Replacement file descriptor or `-1`.
    void reset(int nextFd = -1) noexcept;

    /// @brief Release ownership and return the raw descriptor.
    /// @return Raw descriptor or `-1`.
    [[nodiscard]] int release() noexcept;

private:
    /// @brief Owned POSIX file descriptor (`-1` when empty).
    int m_fd { -1 };
};

/// @brief Execute a unified `|` pipeline mixing in-process builtins and POSIX processes.
/// @param[in] stages Ordered pipeline stages.
/// @param[in] initialInput Upstream typed value fed into stage zero.
/// @param[in,out] ctx Builtin runtime services.
/// @param[in] interactiveTty True when running directly on an interactive terminal.
/// @return Final pipeline `Value`, or a fail-closed `ShellError`.
/// @satisfies VICTORIOS-VSH-019
[[nodiscard]] std::expected<Value, ShellError> executePipeline(const std::vector<ResolvedStage>& stages,
    const Value& initialInput, BuiltinContext& ctx, bool interactiveTty = false);

/// @brief Check whether a command name resolves to a builtin or executable on `PATH`.
/// @param[in] name Command identifier.
/// @return True when resolvable.
/// @satisfies VICTORIOS-VSH-019
[[nodiscard]] bool commandExists(std::string_view name);

} // namespace vsh
