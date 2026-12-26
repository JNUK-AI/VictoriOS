#pragma once

#include "gguf/MappedFile.hpp"
#include "gguf/Reader.hpp"

#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gguf {

/// @brief Non-owning reference to a tensor residing in any shard of a `ShardedModel` (`REQ-019`, `GGUF-005`).
/// @satisfies GGUF-005-01
struct TensorRef {
    const TensorInfo* info { nullptr }; ///< Parsed tensor descriptor (owned by the shard's `FileView`).
    std::span<const std::byte> data {}; ///< Bounds-checked payload bytes inside the owning shard mapping.
    std::size_t shardIndex { 0 }; ///< Zero-based index of the shard owning this tensor.
};

/// @brief Unified read-only loader over single-file or multi-shard GGUF v3 models (`REQ-019`, `GGUF-005`).
/// @details Uses `split.count`, `split.no`, and `split.tensors.count` metadata per the `GGUF v3`
///          sharding convention (`<prefix>-00001-of-MMMMM.gguf`). All shard mappings and parsed
///          `FileView` instances are heap-pinned via `std::unique_ptr` so pointers stored in the
///          unified tensor lookup index never dangle across moves.
/// @satisfies GGUF-005-01
class ShardedModel {
public:
    /// @brief Opens a single GGUF v3 file or the first shard (`-00001-of-MMMMM.gguf`) of a split model.
    /// @details When `split.count > 1`, validates `split.no == 0`, locates every sibling shard file
    ///          with 5-digit zero-padded indices, verifies sequential `split.no == i` and matching
    ///          `split.count`, and verifies the aggregate tensor count against `split.tensors.count`.
    /// @param[in] firstShardPath Filesystem path to the single GGUF file or shard 0.
    /// @return Owned `ShardedModel` on success, or `ErrorCode` on I/O, parse, or shard validation failure.
    /// @throws std::bad_alloc when shard tables or lookup maps fail to allocate.
    [[nodiscard]] static std::expected<ShardedModel, ErrorCode> open(std::string_view firstShardPath);

    /// @brief Wraps a single caller-owned in-memory GGUF v3 buffer (used by synthetic unit tests).
    /// @details Caller must keep `buffer` alive for the lifetime of the returned `ShardedModel`.
    /// @param[in] buffer Read-only GGUF v3 byte span.
    /// @return Owned `ShardedModel` on success, or `ErrorCode` on parse/bounds failure.
    /// @throws std::bad_alloc when lookup maps fail to allocate.
    [[nodiscard]] static std::expected<ShardedModel, ErrorCode> fromSingleBuffer(std::span<const std::byte> buffer);

    /// @brief Returns the parsed metadata view from shard 0 (primary metadata holder).
    /// @return Const reference to shard 0's `FileView`.
    /// @throws None (noexcept).
    [[nodiscard]] const FileView& primaryMetadata() const noexcept
    {
        return *m_views.front();
    }

    /// @brief Looks up a tensor by exact name across all loaded shards (`GGUF-005`).
    /// @param[in] name Exact GGUF tensor name.
    /// @return `TensorRef` pointing into the owning shard when found, or `std::nullopt` when absent.
    /// @throws None (noexcept).
    [[nodiscard]] std::optional<TensorRef> findTensor(std::string_view name) const noexcept;

    /// @brief Advises the OS kernel to disable sequential readahead for shard `shardIndex` (`REQ-019`, `GGUF-005`).
    /// @details Delegates to `MappedFile::adviseRandom()` when `shardIndex` refers to a file-backed shard.
    ///          Safe no-op for out-of-range indices or buffer-backed `fromSingleBuffer()` models.
    /// @param[in] shardIndex Zero-based index of the shard to advise.
    /// @throws None (noexcept).
    void adviseShardRandom(std::size_t shardIndex) const noexcept;

    /// @brief Releases full interior page-cache pages backing `ref` in its owning shard (`REQ-019`, `GGUF-005`).
    /// @details Delegates to `MappedFile::releaseRange()` when `ref.shardIndex` refers to a file-backed shard.
    ///          Safe no-op for out-of-range indices or buffer-backed `fromSingleBuffer()` models.
    /// @param[in] ref Tensor reference to reclaim after device upload.
    /// @throws None (noexcept).
    void releaseTensorPages(const TensorRef& ref) const noexcept;

    /// @brief Reports whether shard `shardIndex` resides on OpenZFS (`REQ-019`, `GGUF-005`).
    /// @param[in] shardIndex Zero-based index of the shard to inspect.
    /// @return `true` when file-backed and on OpenZFS, else `false`.
    /// @throws None (noexcept).
    [[nodiscard]] bool isShardZfs(std::size_t shardIndex) const noexcept;

    /// @brief Reads tensor bytes from shard `shardIndex` via POSIX `pread()` (`REQ-019`, `GGUF-005`).
    /// @param[in] shardIndex Zero-based shard index owning `range`.
    /// @param[in] range Read-only sub-span inside the shard mapping.
    /// @param[out] dst Destination buffer matching `range.size()`.
    /// @return `true` on full read, `false` for invalid shard, bounds, or I/O error.
    /// @throws None (noexcept).
    [[nodiscard]] bool readTensorBytes(
        std::size_t shardIndex, std::span<const std::byte> range, std::span<std::byte> dst) const noexcept;

    /// @brief Returns the number of loaded shard files (`>= 1`).
    /// @return Shard count.
    /// @throws None (noexcept).
    [[nodiscard]] std::size_t shardCount() const noexcept
    {
        return m_views.size();
    }

    /// @brief Returns the total number of indexed tensors across all shards.
    /// @return Total tensor count.
    /// @throws None (noexcept).
    [[nodiscard]] std::size_t totalTensorCount() const noexcept
    {
        return m_tensorIndex.size();
    }

private:
    /// @brief Registers every tensor from shard `shardIndex` into `m_tensorIndex`.
    /// @param[in] shardIndex Zero-based index into `m_views`.
    /// @throws std::bad_alloc when hash map growth fails.
    void indexShard(std::size_t shardIndex);

    std::vector<std::unique_ptr<MappedFile>> m_files; ///< Heap-pinned read-only POSIX shard mappings.
    std::vector<std::unique_ptr<FileView>> m_views; ///< Heap-pinned parsed GGUF views matching `m_files`.
    std::unordered_map<std::string_view, TensorRef> m_tensorIndex; ///< Cross-shard tensor lookup table.
};

} // namespace gguf
