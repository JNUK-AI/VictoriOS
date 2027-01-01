#pragma once

#include "gguf/Types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>

/// @brief Reusable, pluggable compute-backend HAL and portable CPU reference backend.
/// @details Isolated under `lib/compute/` per `REQ-010` with zero dependencies on Herald headers
///          and zero third-party C/C++ libraries (`REQ-007`, `ISO/IEC 14882:2024`; links only sibling
///          `lib/gguf` for `Q4_K`/`Q6_K` block definitions). Formal model and requirements reside in
///          `lib/compute/model/` (`REQ-011`, `COMP-001`..`COMP-004`), scoped strictly to Herald's
///          `REQ-008` and `REQ-009`.
namespace compute {

/// @brief Execution target category implemented by a `Backend` (`REQ-008`, `COMP-001`).
/// @details Mirrors `ComputeTypes::BackendKind` in `lib/compute/model/ComputeModel.sysml`.
/// @satisfies COMP-001-03
enum class BackendKind : std::uint8_t {
    CpuReference, ///< Portable C++23 CPU reference backend (ground-truth oracle).
    OpenCL, ///< Dynamic `dlopen` OpenCL 1.2/3.0 backend (`gfx1200`, Polaris, Kepler, Maxwell).
    Metal, ///< Native Apple Metal backend (Apple M1).
    NativeGfx1200 ///< Optional native AMD `gfx1200` Wave32 / 16x16x16 WMMA backend.
};

/// @brief Kernel selection policy for compute backends (`REQ-008`, `COMP-005`, `OCL-005`).
/// @satisfies COMP-001-03
enum class KernelProfile : std::uint8_t {
    Auto, ///< Select the best matching hardware/model-specific kernel profile with fallback to `Generic`.
    Generic ///< Force portable generic kernels without hardware-specific overrides.
};

/// @brief Descriptive metadata identifying a concrete `Backend` instance (`REQ-008`).
/// @satisfies COMP-001-03
struct BackendInfo {
    BackendKind kind { BackendKind::CpuReference }; ///< Backend target classification.
    std::string name; ///< Short backend name (e.g., `"cpu-generic"`, `"cpu-x86_64-generic"`).
    std::string deviceName; ///< Device description string.
    /// @brief Active kernel hierarchy profile (such as `"generic"`, `"x86_64/generic"`, `"amd/gfx1200"`).
    std::string kernelProfile { "generic" };
};

/// @brief Opaque handle identifying an async queue/transfer synchronisation fence (`REQ-008`, `COMP-001`, `OCL-003`).
/// @satisfies COMP-001-03
struct FenceId {
    std::uint64_t value { 0 }; ///< Monotonic non-zero handle; `0` represents no fence.

    /// @brief Compares two fence handles for equality.
    /// @param[in] lhs First handle.
    /// @param[in] rhs Second handle.
    /// @return `true` when both handles refer to the same ID.
    /// @throws None (noexcept).
    friend bool operator==(const FenceId& lhs, const FenceId& rhs) noexcept = default;
};

/// @brief Sentinel representing an empty or inactive `FenceId`.
inline constexpr FenceId invalidFenceId { 0 };

/// @brief Backing memory placement tier for buffer allocations (`REQ-008`, `REQ-019`, `COMP-001`).
/// @satisfies COMP-001-03
enum class MemoryTier : std::uint8_t {
    DeviceLocal, ///< Standard device-local memory (`CL_MEM_READ_WRITE` on OpenCL).
    PinnedHostZeroCopy ///< Page-locked host memory mapped into GPU aperture (`CL_MEM_ALLOC_HOST_PTR`).
};

/// @brief Hardware memory-availability and upstream PCIe topology snapshot (`REQ-008`, `COMP-001`).
/// @details Populated by GPU backends via platform queries (such as `CL_DEVICE_TOPOLOGY_AMD` and Linux
///          `sysfs` `/sys/class/drm/cardN/device/mem_info_vram_used` plus root-port link walk) so
///          multi-GPU planners respect display-compositor reservations and chipset switch caps.
/// @satisfies COMP-001-03
struct DeviceTopologyInfo {
    std::size_t totalMemBytes { 0 }; ///< Total reported device global memory in bytes.
    std::size_t freeMemBytes { 0 }; ///< Truly free device global memory in bytes (`0` when unknown).
    double estPcieBandwidthGBps { 0.0 }; ///< Minimum effective upstream PCIe link bandwidth (GB/s), or `0.0`.
    std::string pciBdf; ///< Canonical PCI slot identifier (`DDDD:BB:DD.F`), or empty when unavailable.
};

/// @brief Opaque handle identifying a backend-allocated buffer (`COMP-001`).
/// @satisfies COMP-001-03
struct BufferId {
    std::uint64_t value { 0 }; ///< Monotonic non-zero handle; `0` is invalid.

    /// @brief Compares two buffer handles for equality.
    /// @param[in] lhs First handle.
    /// @param[in] rhs Second handle.
    /// @return `true` when both handles refer to the same ID.
    /// @throws None (noexcept).
    friend bool operator==(const BufferId& lhs, const BufferId& rhs) noexcept = default;
};

/// @brief Element storage format for active on-device KV caches (`REQ-008`, `REQ-009`, `COMP-003`).
/// @details Values match the `uint kv_type` discriminants consumed by OpenCL C 1.2 kernels in
///          `lib/opencl/kernels/generic/Common.cl`. `Q8_0` and `Q4_0` require `headDim % 32 == 0`
///          so every head row starts on a 32-element block boundary.
/// @satisfies COMP-001-03
enum class KvCacheType : std::uint8_t {
    F32  = 0, ///< Unquantized IEEE 754 binary32 (`4` bytes per element).
    F16  = 1, ///< IEEE 754 binary16 half precision (`2` bytes per element).
    Q8_0 = 2, ///< `GGUF` `Q8_0` symmetric 8-bit blocks (`34` bytes per `32` elements).
    Q4_0 = 3 ///< `GGUF` `Q4_0` signed 4-bit blocks (`18` bytes per `32` elements).
};

/// @brief Computes the encoded byte size of a single KV cache token row (`REQ-009`, `COMP-003`).
/// @details Exhaustive `switch` without `default:` (`-Werror=switch`, `ISO/IEC 14882:2024`).
///          Returns `0` when `kvDim` is `0`, overflows `std::size_t`, or is not divisible by `32`
///          for block-quantized formats (`Q8_0`, `Q4_0`).
/// @param[in] type Active KV cache storage format.
/// @param[in] kvDim Number of scalar elements per token row (`numKVHeads * headDim`).
/// @return Row byte length on success, or `0` when `kvDim` is invalid for `type`.
/// @throws None (noexcept).
/// @satisfies COMP-001-03
[[nodiscard]] inline std::size_t kvCacheRowBytes(KvCacheType type, std::size_t kvDim) noexcept
{
    if (kvDim == 0) {
        return 0;
    }
    constexpr std::size_t maxSize = ~std::size_t { 0 };
    switch (type) {
    case KvCacheType::F32:
        return (kvDim > maxSize / sizeof(float)) ? 0 : kvDim * sizeof(float);
    case KvCacheType::F16:
        return (kvDim > maxSize / sizeof(std::uint16_t)) ? 0 : kvDim * sizeof(std::uint16_t);
    case KvCacheType::Q8_0:
        if (kvDim % 32 != 0) {
            return 0;
        }
        return ((kvDim / 32) > maxSize / 34) ? 0 : (kvDim / 32) * 34;
    case KvCacheType::Q4_0:
        if (kvDim % 32 != 0) {
            return 0;
        }
        return ((kvDim / 32) > maxSize / 18) ? 0 : (kvDim / 32) * 18;
    default:
        return 0;
    }
}

/// @brief Sentinel representing an unallocated or invalid `BufferId`.
inline constexpr BufferId invalidBufferId { 0 };

/// @brief Recoverable buffer and kernel-dispatch error codes (`COMP-001`, `COMP-002`, `COMP-003`).
/// @satisfies COMP-001-03
enum class ErrorCode : std::uint8_t {
    InvalidSize, ///< Allocation or transfer byte size is zero or overflows.
    InvalidBuffer, ///< Buffer handle is unknown or already freed (`NoDispatchAfterFreeInv`).
    OutOfBounds, ///< Transfer or kernel access exceeds the allocated buffer byte size.
    InvalidShape, ///< Tensor dimensions are zero, incompatible, or violate block alignment.
    InvalidParameter, ///< Scalar parameter is invalid (e.g., `eps <= 0`, non-finite scale).
    NotSupported, ///< Optional operator is not implemented by this backend.
    BackendFailure ///< Underlying driver or runtime reported an execution error.
};

/// @brief Converts an `ErrorCode` enumerator to a human-readable diagnostic string.
/// @details Exhaustive `switch` without `default:` (`-Werror=switch`, `ISO/IEC 14882:2024`).
/// @param[in] code Error code to describe.
/// @return Static string view describing the failure.
/// @throws None (noexcept).
/// @satisfies COMP-001-16
[[nodiscard]] inline std::string_view describeError(ErrorCode code) noexcept
{
    switch (code) {
    case ErrorCode::InvalidSize:
        return "Buffer size must be positive and non-overflowing";
    case ErrorCode::InvalidBuffer:
        return "Buffer handle is invalid or already freed";
    case ErrorCode::OutOfBounds:
        return "Buffer access exceeds allocated bounds";
    case ErrorCode::InvalidShape:
        return "Tensor shape is invalid or misaligned for operator";
    case ErrorCode::InvalidParameter:
        return "Operator scalar parameter is invalid";
    case ErrorCode::NotSupported:
        return "Operator is not supported by this compute backend";
    case ErrorCode::BackendFailure:
        return "Compute backend execution failure";
    default:
        return "Unknown compute error";
    }
}

/// @brief Contiguous sequence span inside a packed causal attention micro-batch (`COMP-001-16`).
/// @satisfies COMP-001-16
struct PackedSpan {
    std::size_t start { 0 }; ///< Starting token offset in packed buffers.
    std::size_t length { 0 }; ///< Number of tokens in this isolated sequence.
};

/// @brief Parameters for zero-copy span-aware causal GQA attention with in-place query/key norm+RoPE (`COMP-001-16`).
/// @satisfies COMP-001-16
struct PackedCausalAttnParams {
    BufferId out { invalidBufferId }; ///< Output attention buffer `[totalTokens, numQHeads, headDim]`.
    BufferId q { invalidBufferId }; ///< In-place query buffer `[totalTokens, numQHeads, headDim]`.
    BufferId k { invalidBufferId }; ///< In-place key buffer `[totalTokens, numKVHeads, headDim]`.
    BufferId v { invalidBufferId }; ///< Value buffer `[totalTokens, numKVHeads, headDim]`.
    BufferId qNormWeight { invalidBufferId }; ///< Per-head Q RMSNorm weight `[headDim]`.
    BufferId kNormWeight { invalidBufferId }; ///< Per-head K RMSNorm weight `[headDim]`.
    std::size_t numQHeads { 0 }; ///< Query head count.
    std::size_t numKVHeads { 0 }; ///< Key/value head count.
    std::size_t headDim { 0 }; ///< Elements per head.
    float ropeFreqBase { 1000000.0F }; ///< RoPE frequency base.
    float rmsEps { 1e-6F }; ///< RMSNorm stability epsilon.
    std::span<const PackedSpan> spans {}; ///< Disjoint or sequential spans partitioning `[0, totalTokens)`.
};

} // namespace compute
