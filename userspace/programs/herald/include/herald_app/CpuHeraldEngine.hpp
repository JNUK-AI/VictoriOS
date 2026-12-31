#pragma once

#include "compute/CpuBackend.hpp"
#include "json/Constraint.hpp"
#include "json/Parser.hpp"
#include "json/Schema.hpp"
#include "json/Value.hpp"

#include <cstdint>
#include <string>
#include <string_view>

/// @brief `CPU`-only local Herald inference engine with RAM-tiered `Qwen 3.5` selection and Draft-07 grammar locking.
namespace herald_app {

/// @brief Supported local `Qwen 3.5` model tiers selected strictly by available host RAM in `MB`.
/// @satisfies VICTORIOS-HERALD-001-02
enum class ModelTier : std::uint8_t {
    /// @brief Deterministic `0 MB` LLM fallback (`bosun status` and `bosun explain` only) below `3072 MB`.
    None = 0U,
    /// @brief Compact `Qwen3.5-2B-Q4_K_M.gguf` (`<= 1.5 GB`) for `3072..4095 MB` hosts.
    Qwen35_2B = 1U,
    /// @brief Full `Qwen3.5-4B-Q4_K_M.gguf` (`<= 2.6 GB`) for `>= 4096 MB` hosts.
    Qwen35_4B = 2U
};

/// @brief Select the safe local `CPU` advisor model tier from detected host RAM in `MB`.
/// @param hostRamMb Detected physical system RAM in megabytes.
/// @return `ModelTier::None` (`< 3072`), `Qwen35_2B` (`3072..4095`), or `Qwen35_4B` (`>= 4096`).
/// @satisfies VICTORIOS-HERALD-001-02
constexpr ModelTier selectModelForRamMb(std::uint64_t hostRamMb) noexcept
{
    if (hostRamMb >= 4096ULL) {
        return ModelTier::Qwen35_4B;
    }
    if (hostRamMb >= 3072ULL) {
        return ModelTier::Qwen35_2B;
    }
    return ModelTier::None;
}

/// @brief Configuration for the local `CPU`-only Herald engine (zero `GPU` or external driver usage).
/// @satisfies VICTORIOS-HERALD-001-02
struct CpuHeraldConfig {
    /// @brief Detected host physical RAM in megabytes.
    std::uint64_t hostRamMb { 0ULL };
    /// @brief Worker thread count (`0` selects hardware concurrency).
    std::size_t numThreads { 0U };
    /// @brief True to allow `CPUID`-gated `AVX2`/`FMA3`/`F16C`; false forces portable `x86_64`.
    bool enableAvx2 { true };
};

/// @brief `CPU`-only Herald engine enforcing runtime `CPUID` dispatch and Draft-07 JSON Schema constraints.
/// @satisfies VICTORIOS-HERALD-001-02
class CpuHeraldEngine {
public:
    /// @brief Construct a `CPU`-only inference engine selecting safe kernel profile and RAM-tiered model.
    /// @param cfg Runtime configuration controlling RAM tier and SIMD dispatch policy.
    explicit CpuHeraldEngine(const CpuHeraldConfig& cfg)
        : tier_(selectModelForRamMb(cfg.hostRamMb))
        , opts_(buildCpuOptions(cfg))
    {
    }

    /// @brief Return the selected RAM-tiered `Qwen 3.5` model class.
    /// @return Active `ModelTier`.
    ModelTier modelTier() const noexcept
    {
        return tier_;
    }

    /// @brief Return the active `CPU` kernel profile string (`"auto"` or `"generic"`).
    /// @return Profile name selected for `compute::CpuBackend`.
    std::string_view profileName() const noexcept
    {
        return (opts_.profile == compute::KernelProfile::Generic) ? "generic" : "auto";
    }

    /// @brief Validate candidate JSON output against a thirteen-keyword Draft-07 schema constraint.
    /// @param schemaJson Draft-07 JSON Schema string restricting generated tokens.
    /// @param candidateJson Proposed JSON output string to verify.
    /// @return True when schema compiles cleanly and `candidateJson` validates with zero errors.
    bool generateConstrained(std::string_view schemaJson, std::string_view candidateJson) const
    {
        const std::expected<json::Value, json::ParseError> schemaVal = json::parse(schemaJson);
        if (!schemaVal.has_value()) {
            return false;
        }
        const std::expected<json::JsonConstraint, json::ConstraintError> constraint
            = json::JsonConstraint::fromSchema(*schemaVal);
        if (!constraint.has_value()) {
            return false;
        }
        const std::expected<json::Value, json::ParseError> outVal = json::parse(candidateJson);
        if (!outVal.has_value()) {
            return false;
        }
        return json::validate(*outVal, *schemaVal).has_value();
    }

private:
    /// @brief Map `CpuHeraldConfig` onto `compute::CpuOptions` with portable fallback.
    /// @param cfg Engine runtime configuration.
    /// @return Populated `compute::CpuOptions`.
    static compute::CpuOptions buildCpuOptions(const CpuHeraldConfig& cfg) noexcept
    {
        compute::CpuOptions out {};
        out.numThreads = cfg.numThreads;
        out.profile    = cfg.enableAvx2 ? compute::KernelProfile::Auto : compute::KernelProfile::Generic;
        return out;
    }

    /// @brief Selected RAM-tiered `Qwen 3.5` model variant.
    ModelTier tier_ { ModelTier::None };
    /// @brief `CPU` backend options controlling threading and `CPUID`-gated SIMD tier.
    compute::CpuOptions opts_ {};
};

} // namespace herald_app
