#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

/// @brief Reusable, project-agnostic GGUF v3 binary reader and Q4_K/Q6_K dequantizer.
/// @details Isolated under `lib/gguf/` per `REQ-010` with zero dependencies on Herald headers
///          and zero third-party C/C++ libraries (`REQ-007`, `ISO/IEC 14882:2024`). Formal model
///          and requirements reside in `lib/gguf/model/` (`REQ-011`, `GGUF-001`..`GGUF-004`),
///          scoped strictly to Herald's `REQ-009` (`Qwen3.5-4B-Q4_K_M.gguf`).
namespace gguf {

/// @brief Four-byte magic prefix identifying a GGUF file (`GGUF v3 specification`).
inline constexpr std::array<char, 4> magicBytes { 'G', 'G', 'U', 'F' };

/// @brief Supported GGUF binary format version (`REQ-009`, `GGUF-001`).
inline constexpr std::uint32_t supportedVersion { 3 };

/// @brief Default byte alignment for tensor data payloads (`GGUF v3 specification`).
inline constexpr std::size_t defaultAlignment { 32 };

/// @brief Maximum tensor rank supported by the GGUF v3 format (`GGUF v3 specification`).
inline constexpr std::size_t maxDimensions { 4 };

/// @brief Number of scalar weights per K-quant super-block (`QK_K`, `REQ-009`, `GGUF-003`).
inline constexpr std::size_t superBlockElements { 256 };

/// @brief Number of scalar weights per `Q4_0` legacy quantization block (`REQ-009`, `GGUF-003`).
inline constexpr std::size_t q40BlockElements { 32 };

/// @brief Encoded byte size of one `Q4_0` block (`GGUF v3 specification`, `GGUF-003`).
inline constexpr std::size_t q40BlockBytes { 18 };

/// @brief Number of scalar weights per `Q2_0` asymmetric quantization block (`REQ-019`, `GGUF-003`).
inline constexpr std::size_t q20BlockElements { 64 };

/// @brief Encoded byte size of one `Q2_0` block (`GGUF v3 specification`, `REQ-019`, `GGUF-003`).
inline constexpr std::size_t q20BlockBytes { 18 };

/// @brief Number of scalar weights per `Q8_0` legacy quantization block (`REQ-009`, `GGUF-003`).
inline constexpr std::size_t q80BlockElements { 32 };

/// @brief Encoded byte size of one `Q8_0` block (`GGUF v3 specification`, `GGUF-003`).
inline constexpr std::size_t q80BlockBytes { 34 };

/// @brief Encoded byte size of one `Q4_K` super-block (`GGUF v3 specification`, `GGUF-003`).
inline constexpr std::size_t q4KBlockBytes { 144 };

/// @brief Encoded byte size of one `Q5_K` super-block (`GGUF v3 specification`, `GGUF-003`).
inline constexpr std::size_t q5KBlockBytes { 176 };

/// @brief Encoded byte size of one `Q6_K` super-block (`GGUF v3 specification`, `GGUF-003`).
inline constexpr std::size_t q6KBlockBytes { 210 };

/// @brief Number of scalar weights per `IQ4_NL` non-linear quantization block (`REQ-019`, `GGUF-003`).
inline constexpr std::size_t iq4NlBlockElements { 32 };

/// @brief Encoded byte size of one `IQ4_NL` block (`GGUF v3 specification`, `REQ-019`, `GGUF-003`).
inline constexpr std::size_t iq4NlBlockBytes { 18 };

/// @brief Number of scalar weights per `IQ4_XS` non-linear super-block (`REQ-019`, `GGUF-003`).
inline constexpr std::size_t iq4XsBlockElements { 256 };

/// @brief Encoded byte size of one `IQ4_XS` super-block (`GGUF v3 specification`, `REQ-019`, `GGUF-003`).
inline constexpr std::size_t iq4XsBlockBytes { 136 };

/// @brief Encoded byte size of one `IQ2_XXS` super-block (`GGUF v3 specification`, `REQ-019`, `GGUF-003`).
inline constexpr std::size_t iq2XxsBlockBytes { 66 };

/// @brief Encoded byte size of one `IQ2_XS` super-block (`GGUF v3 specification`, `REQ-019`, `GGUF-003`).
inline constexpr std::size_t iq2XsBlockBytes { 74 };

/// @brief Encoded byte size of one `IQ2_S` super-block (`GGUF v3 specification`, `REQ-019`, `GGUF-003`).
inline constexpr std::size_t iq2SBlockBytes { 82 };

/// @brief Encoded byte size of one `IQ3_XXS` super-block (`GGUF v3 specification`, `REQ-019`, `GGUF-003`).
inline constexpr std::size_t iq3XxsBlockBytes { 98 };

/// @brief Encoded byte size of one `IQ3_S` super-block (`GGUF v3 specification`, `REQ-019`, `GGUF-003`).
inline constexpr std::size_t iq3SBlockBytes { 110 };

/// @brief Encoded byte size of one `IQ1_M` super-block (`GGUF v3 specification`, `REQ-019`, `GGUF-003`).
inline constexpr std::size_t iq1MBlockBytes { 56 };

/// @brief GGUF v3 metadata value type tags (`GGUF v3 specification`, `GGUF-001`).
/// @satisfies GGUF-001-01
enum class MetadataType : std::uint32_t {
    UInt8   = 0, ///< Unsigned 8-bit integer.
    Int8    = 1, ///< Signed 8-bit integer.
    UInt16  = 2, ///< Unsigned 16-bit integer.
    Int16   = 3, ///< Signed 16-bit integer.
    UInt32  = 4, ///< Unsigned 32-bit integer.
    Int32   = 5, ///< Signed 32-bit integer.
    Float32 = 6, ///< IEEE-754 binary32 floating-point number.
    Bool    = 7, ///< 1-byte boolean flag.
    String  = 8, ///< Length-prefixed UTF-8 string.
    Array   = 9, ///< Homogeneous typed array.
    UInt64  = 10, ///< Unsigned 64-bit integer.
    Int64   = 11, ///< Signed 64-bit integer.
    Float64 = 12 ///< IEEE-754 binary64 floating-point number.
};

/// @brief GGML tensor element and quantization types (`GGUF v3 specification`, `REQ-009`).
/// @satisfies GGUF-001-01
enum class TensorType : std::uint32_t {
    F32     = 0, ///< 32-bit IEEE-754 float (1 elem / 4 bytes).
    F16     = 1, ///< 16-bit IEEE-754 float (1 elem / 2 bytes).
    Q4_0    = 2, ///< 4-bit legacy block quant (32 elems / 18 bytes).
    Q4_1    = 3, ///< 4-bit legacy block quant with min (32 elems / 20 bytes).
    Q5_0    = 6, ///< 5-bit legacy block quant (32 elems / 22 bytes).
    Q5_1    = 7, ///< 5-bit legacy block quant with min (32 elems / 24 bytes).
    Q8_0    = 8, ///< 8-bit legacy block quant (32 elems / 34 bytes).
    Q8_1    = 9, ///< 8-bit legacy block quant with sum (32 elems / 36 bytes).
    Q2_K    = 10, ///< 2-bit K-quant super-block (256 elems / 84 bytes).
    Q3_K    = 11, ///< 3-bit K-quant super-block (256 elems / 110 bytes).
    Q4_K    = 12, ///< 4-bit K-quant super-block (256 elems / 144 bytes).
    Q5_K    = 13, ///< 5-bit K-quant super-block (256 elems / 176 bytes).
    Q6_K    = 14, ///< 6-bit K-quant super-block (256 elems / 210 bytes).
    Q8_K    = 15, ///< 8-bit K-quant super-block (256 elems / 292 bytes).
    IQ2_XXS = 16, ///< 2-bit lattice super-block (256 elems / 66 bytes, `REQ-019`).
    IQ2_XS  = 17, ///< 2-bit lattice super-block with scales (256 elems / 74 bytes, `REQ-019`).
    IQ3_XXS = 18, ///< 3-bit lattice super-block (256 elems / 98 bytes, `REQ-019`).
    IQ4_NL  = 20, ///< 4-bit non-linear block quant (32 elems / 18 bytes, `REQ-019`).
    IQ3_S   = 21, ///< 3-bit lattice super-block with signs/scales (256 elems / 110 bytes, `REQ-019`).
    IQ2_S   = 22, ///< 2-bit lattice super-block with high bits/scales (256 elems / 82 bytes, `REQ-019`).
    IQ4_XS  = 23, ///< 4-bit non-linear K-quant super-block (256 elems / 136 bytes, `REQ-019`).
    IQ1_M   = 29, ///< 1.75-bit ternary lattice super-block (256 elems / 56 bytes, `REQ-019`).
    BF16    = 30, ///< 16-bit bfloat16 (1 elem / 2 bytes).
    Q2_0    = 42 ///< 2-bit asymmetric block quant (64 elems / 18 bytes, `REQ-019`).
};

/// @brief Recoverable GGUF loading, parsing, and bounds-check error codes (`REQ-009`, `GGUF-001`, `GGUF-002`).
/// @satisfies GGUF-001-01
enum class ErrorCode : std::uint8_t {
    InvalidMagic, ///< File does not begin with ASCII `"GGUF"`.
    UnsupportedVersion, ///< Header version is not `3`.
    UnexpectedEof, ///< Buffer ended before completing header, metadata, tensor table, or payload.
    InvalidMetadataType, ///< Unknown metadata type tag or nested array type.
    InvalidAlignment, ///< `general.alignment` is zero or not a power of two.
    InvalidTensorDimensions, ///< Tensor dimension count is `0` or exceeds `maxDimensions` (`4`).
    UnsupportedTensorType, ///< Tensor type tag is unrecognized by `lib/gguf`.
    TensorOutOfBounds, ///< Tensor data slice extends past the mapped file buffer.
    ArithmeticOverflow, ///< Dimension multiplication, offset alignment, or byte size overflowed `uint64_t`.
    IoError, ///< POSIX `open`, `fstat`, or `mmap` call failed.
    EmptyFile, ///< File length is zero bytes and cannot be mapped.
    InvalidShardSequence ///< Multi-shard GGUF `split.no` / `split.count` / filename sequence is invalid (`GGUF-005`).
};

/// @brief Typed metadata value parsed from a GGUF v3 KV table (`GGUF-001`, `REQ-009`).
/// @details Supports all scalar types, strings, and homogeneous arrays (stored as `std::vector`).
/// @satisfies GGUF-001-01
struct MetadataValue {
    /// @brief Storage variant for scalar values and homogeneous arrays.
    using Storage = std::variant<std::uint8_t, std::int8_t, std::uint16_t, std::int16_t, std::uint32_t, std::int32_t,
        float, bool, std::string, std::uint64_t, std::int64_t, double, std::vector<std::uint8_t>,
        std::vector<std::int8_t>, std::vector<std::uint16_t>, std::vector<std::int16_t>, std::vector<std::uint32_t>,
        std::vector<std::int32_t>, std::vector<float>, std::vector<bool>, std::vector<std::string>,
        std::vector<std::uint64_t>, std::vector<std::int64_t>, std::vector<double>>;

    MetadataType type { MetadataType::UInt8 }; ///< Declared GGUF metadata tag.
    Storage storage { std::uint8_t { 0 } }; ///< Parsed value payload.
};

/// @brief Parsed tensor descriptor with overflow-checked payload byte size (`GGUF-002`, `REQ-009`).
/// @satisfies GGUF-001-01
struct TensorInfo {
    std::string name; ///< Tensor name string.
    std::array<std::uint64_t, maxDimensions> dimensions {}; ///< Logical extents (`dims[0..dimensionCount-1]`).
    std::uint32_t dimensionCount { 0 }; ///< Number of active dimensions in `[1, 4]`.
    TensorType type { TensorType::F32 }; ///< Element or quantization format tag.
    std::uint64_t offset { 0 }; ///< Byte offset relative to `FileView::tensorDataOffset()`.
    std::uint64_t byteSize { 0 }; ///< Checked byte length of tensor data.

    /// @brief Computes the total scalar element count across active dimensions.
    /// @details Assumes `dimensionCount <= maxDimensions` and multiplication was checked at parse time.
    /// @return Total number of logical elements.
    /// @throws None (noexcept).
    [[nodiscard]] std::uint64_t elementCount() const noexcept
    {
        std::uint64_t total = 1;
        for (std::uint32_t i = 0; i < dimensionCount; ++i)
            total *= dimensions[i];
        return total;
    }
};

/// @brief Returns the number of elements per encoded block for `type` (`GGUF v3`, `REQ-009`).
/// @param[in] type Tensor type tag.
/// @return Block element count, or `std::nullopt` when `type` is unrecognized.
/// @throws None (noexcept).
[[nodiscard]] std::optional<std::uint64_t> tensorBlockElements(TensorType type) noexcept;

/// @brief Returns the byte size of one encoded block for `type` (`GGUF v3`, `REQ-009`).
/// @param[in] type Tensor type tag.
/// @return Block byte size, or `std::nullopt` when `type` is unrecognized.
/// @throws None (noexcept).
[[nodiscard]] std::optional<std::uint64_t> tensorBlockBytes(TensorType type) noexcept;

/// @brief Computes the overflow-checked byte size of a tensor payload (`GGUF-002`, `REQ-009`).
/// @details Verifies that element count divides evenly by the type's block element count.
/// @param[in] type Tensor quantization/element type.
/// @param[in] dimensions Active tensor dimensions (`[1, 4]` entries).
/// @return Byte size on success, or `ErrorCode` on overflow/invalid shape/unknown type.
/// @throws None (noexcept).
[[nodiscard]] std::expected<std::uint64_t, ErrorCode> computeTensorByteSize(
    TensorType type, std::span<const std::uint64_t> dimensions) noexcept;

/// @brief Converts an `ErrorCode` enumerator to a human-readable diagnostic string.
/// @details Maps every `ErrorCode` enumerator to a static diagnostic string (`ISO/IEC 14882:2024`).
/// @param[in] code Error code to describe.
/// @return Static string view describing the failure.
/// @throws None (noexcept).
[[nodiscard]] std::string_view describeError(ErrorCode code) noexcept;

} // namespace gguf
