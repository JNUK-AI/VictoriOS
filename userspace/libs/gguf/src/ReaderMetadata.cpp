// REQ-007, REQ-009, REQ-010, REQ-011 / GGUF-001, GGUF-002.
#include "gguf/Reader.hpp"

#include <variant>

/// @brief GGUF metadata and tensor accessor definitions.
namespace gguf {

const MetadataValue* FileView::findMetadata(std::string_view key) const noexcept
{
    for (const auto& [entryKey, entryVal] : m_metadata) {
        if (entryKey == key)
            return &entryVal;
    }
    return nullptr;
}

std::optional<std::string_view> FileView::getString(std::string_view key) const noexcept
{
    const MetadataValue* const entry = findMetadata(key);
    if (!(entry != nullptr) || (entry->type != MetadataType::String))
        return std::nullopt;
    const std::string* const str = std::get_if<std::string>(&entry->storage);
    if (str != nullptr)
        return *str;
    return std::nullopt;
}

std::optional<std::uint32_t> FileView::getUInt32(std::string_view key) const noexcept
{
    const MetadataValue* const entry = findMetadata(key);
    if (!(entry != nullptr) || (entry->type != MetadataType::UInt32))
        return std::nullopt;
    const std::uint32_t* const val = std::get_if<std::uint32_t>(&entry->storage);
    if (val != nullptr)
        return *val;
    return std::nullopt;
}

std::optional<std::uint64_t> FileView::getUInt64(std::string_view key) const noexcept
{
    const MetadataValue* const entry = findMetadata(key);
    if (!(entry != nullptr) || (entry->type != MetadataType::UInt64))
        return std::nullopt;
    const std::uint64_t* const val = std::get_if<std::uint64_t>(&entry->storage);
    if (val != nullptr)
        return *val;
    return std::nullopt;
}

std::optional<float> FileView::getFloat32(std::string_view key) const noexcept
{
    const MetadataValue* const entry = findMetadata(key);
    if (!(entry != nullptr) || (entry->type != MetadataType::Float32))
        return std::nullopt;
    const float* const val = std::get_if<float>(&entry->storage);
    if (val != nullptr)
        return *val;
    return std::nullopt;
}

std::optional<bool> FileView::getBool(std::string_view key) const noexcept
{
    const MetadataValue* const entry = findMetadata(key);
    if (!(entry != nullptr) || (entry->type != MetadataType::Bool))
        return std::nullopt;
    const bool* const val = std::get_if<bool>(&entry->storage);
    if (val != nullptr)
        return *val;
    return std::nullopt;
}

const std::vector<bool>* FileView::getBoolArray(std::string_view key) const noexcept
{
    const MetadataValue* const entry = findMetadata(key);
    if (!(entry != nullptr) || (entry->type != MetadataType::Array))
        return nullptr;
    return std::get_if<std::vector<bool>>(&entry->storage);
}

const std::vector<std::int32_t>* FileView::getInt32Array(std::string_view key) const noexcept
{
    const MetadataValue* const entry = findMetadata(key);
    if (!(entry != nullptr) || (entry->type != MetadataType::Array))
        return nullptr;
    return std::get_if<std::vector<std::int32_t>>(&entry->storage);
}

const std::vector<std::uint32_t>* FileView::getUInt32Array(std::string_view key) const noexcept
{
    const MetadataValue* const entry = findMetadata(key);
    if (!(entry != nullptr) || (entry->type != MetadataType::Array))
        return nullptr;
    return std::get_if<std::vector<std::uint32_t>>(&entry->storage);
}

const std::vector<std::uint64_t>* FileView::getUInt64Array(std::string_view key) const noexcept
{
    const MetadataValue* const entry = findMetadata(key);
    if (!(entry != nullptr) || (entry->type != MetadataType::Array))
        return nullptr;
    return std::get_if<std::vector<std::uint64_t>>(&entry->storage);
}

const std::vector<std::int64_t>* FileView::getInt64Array(std::string_view key) const noexcept
{
    const MetadataValue* const entry = findMetadata(key);
    if (!(entry != nullptr) || (entry->type != MetadataType::Array))
        return nullptr;
    return std::get_if<std::vector<std::int64_t>>(&entry->storage);
}

const TensorInfo* FileView::findTensor(std::string_view name) const noexcept
{
    for (const TensorInfo& info : m_tensors) {
        if (info.name == name)
            return &info;
    }
    return nullptr;
}

std::span<const std::byte> FileView::tensorData(const TensorInfo& info) const noexcept
{
    const std::size_t start = static_cast<std::size_t>(m_tensorDataOffset + info.offset);
    return m_buffer.subspan(start, static_cast<std::size_t>(info.byteSize));
}

} // namespace gguf
