// REQ-007, REQ-009, REQ-010, REQ-011, REQ-019 / GGUF-002, GGUF-005.
#include "gguf/ShardedFile.hpp"

#include <cstdio>
#include <string>

namespace gguf {

namespace {

/// @brief Builds the sibling shard path for a zero-based `shardIdx` matching `<prefix>-00001-of-MMMMM.gguf`.
/// @param[in] firstPath Path to shard `0`.
/// @param[in] shardIdx Zero-based shard index in `[0, shardCount)`.
/// @param[in] shardCount Total shard count (`>= 2`).
/// @return Formatted sibling shard path, or `std::nullopt` when `firstPath` does not match the GGUF split suffix.
/// @throws std::bad_alloc when string construction fails.
/// @satisfies GGUF-005-02
[[nodiscard]] std::optional<std::string> formatSiblingShardPath(
    std::string_view firstPath, std::uint32_t shardIdx, std::uint32_t shardCount)
{
    char expectedSuffix[64];
    const int sufLen = std::snprintf(expectedSuffix, sizeof(expectedSuffix), "-00001-of-%05u.gguf", shardCount);
    if ((sufLen <= 0) || (static_cast<std::size_t>(sufLen) >= sizeof(expectedSuffix)))
        return std::nullopt;
    const std::string_view expectedView(expectedSuffix, static_cast<std::size_t>(sufLen));
    if ((firstPath.size() < expectedView.size())
        || firstPath.substr(firstPath.size() - expectedView.size()) != expectedView) {
        return std::nullopt;
    }
    const std::string_view prefix = firstPath.substr(0, firstPath.size() - expectedView.size());
    char newSuffix[64];
    const int newLen = std::snprintf(newSuffix, sizeof(newSuffix), "-%05u-of-%05u.gguf", shardIdx + 1U, shardCount);
    if ((newLen <= 0) || (static_cast<std::size_t>(newLen) >= sizeof(newSuffix)))
        return std::nullopt;
    std::string out;
    out.reserve(prefix.size() + static_cast<std::size_t>(newLen));
    out.append(prefix);
    out.append(newSuffix, static_cast<std::size_t>(newLen));
    return out;
}

/// @brief Reads an optional `uint16_t` or `uint32_t` metadata integer as `uint32_t` (`GGUF-005`).
/// @param[in] view Parsed GGUF file view.
/// @param[in] key Metadata key name.
/// @return Integer value when present with type `UInt16` or `UInt32`, otherwise `std::nullopt`.
/// @throws None (noexcept).
/// @satisfies GGUF-005-02
[[nodiscard]] std::optional<std::uint32_t> getSplitUInt(const FileView& view, std::string_view key) noexcept
{
    const MetadataValue* const entry = view.findMetadata(key);
    if (!(entry != nullptr))
        return std::nullopt;
    if (entry->type == MetadataType::UInt16) {
        const std::uint16_t* const val = std::get_if<std::uint16_t>(&entry->storage);
        if (val != nullptr)
            return static_cast<std::uint32_t>(*val);
    }
    if (entry->type == MetadataType::UInt32) {
        const std::uint32_t* const val = std::get_if<std::uint32_t>(&entry->storage);
        if (val != nullptr)
            return *val;
    }
    return std::nullopt;
}

/// @brief Owns one opened shard mapping and its parsed GGUF view.
/// @satisfies GGUF-005-02
struct LoadedShard {
    std::unique_ptr<MappedFile> file; ///< Heap-pinned read-only shard mapping.
    std::unique_ptr<FileView> view; ///< Heap-pinned parsed GGUF view.
};

/// @brief Maps, parses, and validates one sibling shard against `splitCount`.
/// @param[in] firstShardPath Filesystem path to shard 0.
/// @param[in] shardIdx Zero-based shard index to load.
/// @param[in] splitCount Expected total shard count.
/// @return Owned shard pair on success, or `ErrorCode`.
/// @throws std::bad_alloc when path or view allocation fails.
/// @satisfies GGUF-005-02
[[nodiscard]] std::expected<LoadedShard, ErrorCode> loadSiblingShard(
    std::string_view firstShardPath, std::uint32_t shardIdx, std::uint32_t splitCount)
{
    const std::optional<std::string> siblingPath = formatSiblingShardPath(firstShardPath, shardIdx, splitCount);
    if (!siblingPath)
        return std::unexpected(ErrorCode::InvalidShardSequence);
    std::expected<MappedFile, ErrorCode> file = MappedFile::openReadOnly(*siblingPath);
    if (!file)
        return std::unexpected(file.error());
    std::expected<FileView, ErrorCode> view = FileView::parse(file->bytes());
    if (!view)
        return std::unexpected(view.error());

    const std::optional<std::uint32_t> shardNo  = getSplitUInt(*view, "split.no");
    const std::optional<std::uint32_t> shardCnt = getSplitUInt(*view, "split.count");
    if (!shardNo || !shardCnt || (*shardNo != shardIdx) || (*shardCnt != splitCount))
        return std::unexpected(ErrorCode::InvalidShardSequence);

    return LoadedShard {
        .file = std::make_unique<MappedFile>(std::move(*file)),
        .view = std::make_unique<FileView>(std::move(*view)),
    };
}

} // namespace

void ShardedModel::indexShard(std::size_t shardIndex)
{
    const FileView& view = *m_views[shardIndex];
    for (const TensorInfo& info : view.tensors()) {
        m_tensorIndex.try_emplace(std::string_view(info.name),
            TensorRef { .info = &info, .data = view.tensorData(info), .shardIndex = shardIndex });
    }
}

// misra-cpp23-exempt: MISRA-M23-019 (static-call-operator) - static factory method cannot be const-qualified
std::expected<ShardedModel, ErrorCode> ShardedModel::open(std::string_view firstShardPath)
{
    std::expected<MappedFile, ErrorCode> firstFile = MappedFile::openReadOnly(firstShardPath);
    if (!firstFile)
        return std::unexpected(firstFile.error());
    std::expected<FileView, ErrorCode> firstView = FileView::parse(firstFile->bytes());
    if (!firstView)
        return std::unexpected(firstView.error());

    const std::uint32_t splitCount = getSplitUInt(*firstView, "split.count").value_or(1U);
    const std::uint32_t firstNo    = getSplitUInt(*firstView, "split.no").value_or(0U);
    if ((splitCount == 0U) || (splitCount > 1024U) || ((splitCount > 1U) && (firstNo != 0U)))
        return std::unexpected(ErrorCode::InvalidShardSequence);

    const std::optional<std::uint32_t> expectedTotalTensors = getSplitUInt(*firstView, "split.tensors.count");

    ShardedModel model;
    model.m_files.reserve(splitCount);
    model.m_views.reserve(splitCount);
    model.m_files.push_back(std::make_unique<MappedFile>(std::move(*firstFile)));
    model.m_views.push_back(std::make_unique<FileView>(std::move(*firstView)));
    model.indexShard(0);

    for (std::uint32_t i = 1; i < splitCount; ++i) {
        std::expected<LoadedShard, ErrorCode> shard = loadSiblingShard(firstShardPath, i, splitCount);
        if (!shard)
            return std::unexpected(shard.error());
        model.m_files.push_back(std::move(shard->file));
        model.m_views.push_back(std::move(shard->view));
        model.indexShard(i);
    }

    if (expectedTotalTensors.has_value()
        && (model.m_tensorIndex.size() != static_cast<std::size_t>(*expectedTotalTensors)))
        return std::unexpected(ErrorCode::InvalidShardSequence);

    return model;
}

// misra-cpp23-exempt: MISRA-M23-019 (static-call-operator) - static factory method cannot be const-qualified
std::expected<ShardedModel, ErrorCode> ShardedModel::fromSingleBuffer(std::span<const std::byte> buffer)
{
    std::expected<FileView, ErrorCode> view = FileView::parse(buffer);
    if (!view)
        return std::unexpected(view.error());

    ShardedModel model;
    model.m_views.push_back(std::make_unique<FileView>(std::move(*view)));
    model.indexShard(0);
    return model;
}

std::optional<TensorRef> ShardedModel::findTensor(std::string_view name) const noexcept
{
    const std::unordered_map<std::string_view, TensorRef>::const_iterator it = m_tensorIndex.find(name);
    if (it == m_tensorIndex.end())
        return std::nullopt;
    return it->second;
}

void ShardedModel::adviseShardRandom(std::size_t shardIndex) const noexcept
{
    if ((shardIndex < m_files.size()) && (m_files[shardIndex] != nullptr))
        m_files[shardIndex]->adviseRandom();
}

void ShardedModel::releaseTensorPages(const TensorRef& ref) const noexcept
{
    if ((ref.shardIndex < m_files.size()) && (m_files[ref.shardIndex] != nullptr))
        m_files[ref.shardIndex]->releaseRange(ref.data);
}

bool ShardedModel::isShardZfs(std::size_t shardIndex) const noexcept
{
    return ((shardIndex < m_files.size()) && (m_files[shardIndex] != nullptr)) ? m_files[shardIndex]->isZfs() : false;
}

bool ShardedModel::readTensorBytes(
    std::size_t shardIndex, std::span<const std::byte> range, std::span<std::byte> dst) const noexcept
{
    return ((shardIndex < m_files.size()) && (m_files[shardIndex] != nullptr))
        ? m_files[shardIndex]->readSubspan(range, dst)
        : false;
}

} // namespace gguf
