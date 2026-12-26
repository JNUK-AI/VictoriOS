#pragma once

#include "gguf/Types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gguf {

/// @brief Non-owning parsed view over a GGUF v3 binary buffer (`REQ-009`, `GGUF-001`, `GGUF-002`).
/// @details All binary reads use `std::memcpy` into fixed-width little-endian integers (no UB
///          pointer casts). Every `TensorInfo` entry is verified to lie strictly within the
///          backing `buffer` so `tensorData()` is guaranteed bounds-safe.
/// @satisfies GGUF-001-02
class FileView {
public:
    /// @brief Ordered list of metadata key-value pairs parsed from the file header.
    using MetadataMap = std::vector<std::pair<std::string, MetadataValue>>;

    /// @brief Parses a complete GGUF v3 header, metadata table, and tensor info table.
    /// @details Caller must keep `buffer` alive for as long as `tensorData()` is called.
    /// @param[in] buffer Read-only byte span covering the entire GGUF v3 file.
    /// @return Parsed `FileView` on success, or `ErrorCode` on format or bounds failure.
    /// @throws std::bad_alloc when constructing metadata/tensor tables fails.
    [[nodiscard]] static std::expected<FileView, ErrorCode> parse(std::span<const std::byte> buffer);

    /// @brief Returns the parsed GGUF version (always `3`).
    /// @return Format version integer.
    /// @throws None (noexcept).
    [[nodiscard]] std::uint32_t version() const noexcept
    {
        return m_version;
    }

    /// @brief Returns the validated power-of-two tensor data alignment in bytes.
    /// @return Alignment value (defaults to `32`).
    /// @throws None (noexcept).
    [[nodiscard]] std::size_t alignment() const noexcept
    {
        return m_alignment;
    }

    /// @brief Returns the aligned byte offset where the tensor data section begins.
    /// @return Byte offset from the start of the mapped buffer.
    /// @throws None (noexcept).
    [[nodiscard]] std::uint64_t tensorDataOffset() const noexcept
    {
        return m_tensorDataOffset;
    }

    /// @brief Returns all parsed metadata key-value pairs.
    /// @return Const reference to the ordered metadata table.
    /// @throws None (noexcept).
    [[nodiscard]] const MetadataMap& metadata() const noexcept
    {
        return m_metadata;
    }

    /// @brief Returns all parsed tensor descriptors.
    /// @return Const reference to the tensor table.
    /// @throws None (noexcept).
    [[nodiscard]] const std::vector<TensorInfo>& tensors() const noexcept
    {
        return m_tensors;
    }

    /// @brief Looks up a metadata entry by exact key name.
    /// @param[in] key Metadata key (for example, `"general.architecture"`).
    /// @return Pointer to the matching `MetadataValue`, or `nullptr` when absent.
    /// @throws None (noexcept).
    [[nodiscard]] const MetadataValue* findMetadata(std::string_view key) const noexcept;

    /// @brief Convenience accessor returning a string metadata value when present and typed as `String`.
    /// @param[in] key Metadata key.
    /// @return String view when found with matching type, otherwise `std::nullopt`.
    /// @throws None (noexcept).
    [[nodiscard]] std::optional<std::string_view> getString(std::string_view key) const noexcept;

    /// @brief Convenience accessor returning a `uint32_t` metadata value when present and typed as `UInt32`.
    /// @param[in] key Metadata key.
    /// @return Value when found with matching type, otherwise `std::nullopt`.
    /// @throws None (noexcept).
    [[nodiscard]] std::optional<std::uint32_t> getUInt32(std::string_view key) const noexcept;

    /// @brief Convenience accessor returning a `uint64_t` metadata value when present and typed as `UInt64`.
    /// @param[in] key Metadata key.
    /// @return Value when found with matching type, otherwise `std::nullopt`.
    /// @throws None (noexcept).
    [[nodiscard]] std::optional<std::uint64_t> getUInt64(std::string_view key) const noexcept;

    /// @brief Convenience accessor returning a `float` metadata value when present and typed as `Float32`.
    /// @param[in] key Metadata key.
    /// @return Value when found with matching type, otherwise `std::nullopt`.
    /// @throws None (noexcept).
    [[nodiscard]] std::optional<float> getFloat32(std::string_view key) const noexcept;

    /// @brief Convenience accessor returning a `bool` metadata value when present and typed as `Bool`.
    /// @param[in] key Metadata key.
    /// @return Value when found with matching type, otherwise `std::nullopt`.
    /// @throws None (noexcept).
    [[nodiscard]] std::optional<bool> getBool(std::string_view key) const noexcept;

    /// @brief Convenience accessor returning a pointer to a `bool` array metadata value (`REQ-019`, `GGUF-001`).
    /// @param[in] key Metadata key.
    /// @return Pointer to the stored vector, or `nullptr` when absent or mismatched type.
    /// @throws None (noexcept).
    [[nodiscard]] const std::vector<bool>* getBoolArray(std::string_view key) const noexcept;

    /// @brief Convenience accessor returning a pointer to an `int32_t` array metadata value (`REQ-019`, `GGUF-001`).
    /// @param[in] key Metadata key.
    /// @return Pointer to the stored vector, or `nullptr` when absent or mismatched type.
    /// @throws None (noexcept).
    [[nodiscard]] const std::vector<std::int32_t>* getInt32Array(std::string_view key) const noexcept;

    /// @brief Convenience accessor returning a pointer to a `uint32_t` array metadata value (`REQ-019`, `GGUF-001`).
    /// @param[in] key Metadata key.
    /// @return Pointer to the stored vector, or `nullptr` when absent or mismatched type.
    /// @throws None (noexcept).
    [[nodiscard]] const std::vector<std::uint32_t>* getUInt32Array(std::string_view key) const noexcept;

    /// @brief Convenience accessor returning a pointer to a `uint64_t` array metadata value (`REQ-019`, `GGUF-001`).
    /// @param[in] key Metadata key.
    /// @return Pointer to the stored vector, or `nullptr` when absent or mismatched type.
    /// @throws None (noexcept).
    [[nodiscard]] const std::vector<std::uint64_t>* getUInt64Array(std::string_view key) const noexcept;

    /// @brief Convenience accessor returning a pointer to an `int64_t` array metadata value (`REQ-019`, `GGUF-001`).
    /// @param[in] key Metadata key.
    /// @return Pointer to the stored vector, or `nullptr` when absent or mismatched type.
    /// @throws None (noexcept).
    [[nodiscard]] const std::vector<std::int64_t>* getInt64Array(std::string_view key) const noexcept;

    /// @brief Looks up a tensor descriptor by exact name.
    /// @param[in] name Tensor name (for example, `"token_embd.weight"`).
    /// @return Pointer to the matching `TensorInfo`, or `nullptr` when absent.
    /// @throws None (noexcept).
    [[nodiscard]] const TensorInfo* findTensor(std::string_view name) const noexcept;

    /// @brief Returns the bounds-checked byte span for `info` within the backing buffer (`GGUF-002`).
    /// @details Precondition: `info` originated from this `FileView`.
    /// @param[in] info Tensor descriptor describing offset and byte size.
    /// @return Read-only byte span pointing into the backing buffer.
    /// @throws None (noexcept).
    [[nodiscard]] std::span<const std::byte> tensorData(const TensorInfo& info) const noexcept;

private:
    std::span<const std::byte> m_buffer {}; ///< Non-owning view of the entire GGUF v3 file.
    std::uint32_t m_version { supportedVersion }; ///< Validated GGUF version (`3`).
    std::size_t m_alignment { defaultAlignment }; ///< Validated power-of-two tensor alignment.
    std::uint64_t m_tensorDataOffset { 0 }; ///< Aligned start offset of the tensor payload section.
    MetadataMap m_metadata {}; ///< Parsed metadata key-value pairs.
    std::vector<TensorInfo> m_tensors {}; ///< Parsed and bounds-checked tensor descriptors.
};

} // namespace gguf
