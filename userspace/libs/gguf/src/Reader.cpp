// REQ-007, REQ-009, REQ-010, REQ-011 / GGUF-001, GGUF-002.
#include "gguf/Reader.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <unordered_set>
#include <utility>

namespace gguf {

namespace {

/// @brief Checks whether `value` is a non-zero power of two (`GGUF v3` alignment rule).
/// @param[in] value Candidate alignment value.
/// @return `true` when `value` is a positive power of two.
/// @throws None (noexcept).
/// @satisfies GGUF-001-03
[[nodiscard]] bool isPowerOfTwo(std::uint64_t value) noexcept
{
    return (value != 0) && ((value & (value - 1)) == 0);
}

/// @brief Overflow-checked addition of two unsigned 64-bit integers.
/// @param[in] lhs First addend.
/// @param[in] rhs Second addend.
/// @return Sum on success, or `ErrorCode::ArithmeticOverflow`.
/// @throws None (noexcept).
/// @satisfies GGUF-001-03
[[nodiscard]] std::expected<std::uint64_t, ErrorCode> checkedAdd(std::uint64_t lhs, std::uint64_t rhs) noexcept
{
    if (lhs > std::numeric_limits<std::uint64_t>::max() - rhs)
        return std::unexpected(ErrorCode::ArithmeticOverflow);
    return lhs + rhs;
}

/// @brief Overflow-checked multiplication of two unsigned 64-bit integers.
/// @param[in] lhs First factor.
/// @param[in] rhs Second factor.
/// @return Product on success, or `ErrorCode::ArithmeticOverflow`.
/// @throws None (noexcept).
/// @satisfies GGUF-001-03
[[nodiscard]] std::expected<std::uint64_t, ErrorCode> checkedMul(std::uint64_t lhs, std::uint64_t rhs) noexcept
{
    if ((lhs != 0) && (rhs > std::numeric_limits<std::uint64_t>::max() / lhs))
        return std::unexpected(ErrorCode::ArithmeticOverflow);
    return lhs * rhs;
}

/// @brief Maps one raw GGUF tensor tag to its `TensorType` enumerator.
/// @satisfies GGUF-001-03
struct TensorTypeEntry {
    /// @brief Raw little-endian GGUF tensor tag.
    std::uint32_t raw;
    /// @brief Corresponding `TensorType` value.
    TensorType type;
};

/// @brief Converts a raw `uint32_t` tag into a validated `TensorType`.
/// @param[in] raw Raw little-endian tensor type code from GGUF header.
/// @return Validated `TensorType`, or `std::nullopt` when unknown.
/// @throws None (noexcept).
/// @satisfies GGUF-001-03
[[nodiscard]] std::optional<TensorType> toTensorType(std::uint32_t raw) noexcept
{
    static constexpr std::array<TensorTypeEntry, 24> kTable { {
        { 0, TensorType::F32 },
        { 1, TensorType::F16 },
        { 2, TensorType::Q4_0 },
        { 3, TensorType::Q4_1 },
        { 6, TensorType::Q5_0 },
        { 7, TensorType::Q5_1 },
        { 8, TensorType::Q8_0 },
        { 9, TensorType::Q8_1 },
        { 10, TensorType::Q2_K },
        { 11, TensorType::Q3_K },
        { 12, TensorType::Q4_K },
        { 13, TensorType::Q5_K },
        { 14, TensorType::Q6_K },
        { 15, TensorType::Q8_K },
        { 16, TensorType::IQ2_XXS },
        { 17, TensorType::IQ2_XS },
        { 18, TensorType::IQ3_XXS },
        { 20, TensorType::IQ4_NL },
        { 21, TensorType::IQ3_S },
        { 22, TensorType::IQ2_S },
        { 23, TensorType::IQ4_XS },
        { 29, TensorType::IQ1_M },
        { 30, TensorType::BF16 },
        { 42, TensorType::Q2_0 },
    } };
    for (const TensorTypeEntry& entry : kTable) {
        if (entry.raw == raw)
            return entry.type;
    }
    return std::nullopt;
}

/// @brief Bounds-checked little-endian binary cursor over a GGUF byte span (`GGUF-001`, `GGUF-002`).
/// @details Uses `std::memcpy` for every scalar read to avoid strict-aliasing or alignment UB.
/// @satisfies GGUF-001-03
class Cursor {
public:
    /// @brief Constructs a cursor positioned at offset `0` of `buffer`.
    /// @param[in] buffer Read-only GGUF file buffer.
    /// @throws None (noexcept).
    explicit Cursor(std::span<const std::byte> buffer) noexcept
        : m_buffer(buffer)
    {
    }

    /// @brief Returns the current byte offset within the buffer.
    /// @return Current read offset.
    /// @throws None (noexcept).
    [[nodiscard]] std::size_t position() const noexcept
    {
        return m_pos;
    }

    /// @brief Reads a fixed-size trivially copyable scalar value via `std::memcpy`.
    /// @tparam T Trivially copyable scalar type.
    /// @return Decoded value, or `ErrorCode::UnexpectedEof`.
    /// @throws None (noexcept).
    template <typename T> [[nodiscard]] std::expected<T, ErrorCode> readScalar() noexcept
    {
        if ((m_pos > m_buffer.size()) || (m_buffer.size() - m_pos < sizeof(T)))
            return std::unexpected(ErrorCode::UnexpectedEof);
        T value {};
        std::memcpy(&value, m_buffer.data() + m_pos, sizeof(T));
        m_pos += sizeof(T);
        return value;
    }

    /// @brief Reads a GGUF length-prefixed UTF-8 string (`uint64_t len` + bytes).
    /// @return Decoded string, or `ErrorCode::UnexpectedEof` / `ArithmeticOverflow`.
    /// @throws std::bad_alloc when string allocation fails.
    [[nodiscard]] std::expected<std::string, ErrorCode> readString()
    {
        const auto len = readScalar<std::uint64_t>();
        if (!len)
            return std::unexpected(len.error());
        if (*len > m_buffer.size() - m_pos)
            return std::unexpected(ErrorCode::UnexpectedEof);
        const std::size_t length = static_cast<std::size_t>(*len);
        std::string result(length, '\0');
        if (length > 0)
            std::memcpy(result.data(), m_buffer.data() + m_pos, length);
        m_pos += length;
        return result;
    }

    /// @brief Reads a typed homogeneous metadata array element sequence.
    /// @tparam T Element scalar type.
    /// @param[in] count Number of elements to read.
    /// @return Vector of decoded elements, or `ErrorCode::UnexpectedEof`.
    /// @throws std::bad_alloc when vector allocation fails.
    template <typename T> [[nodiscard]] std::expected<std::vector<T>, ErrorCode> readScalarArray(std::uint64_t count)
    {
        const std::expected<std::uint64_t, ErrorCode> bytesNeeded = checkedMul(count, sizeof(T));
        if (!bytesNeeded)
            return std::unexpected(bytesNeeded.error());
        if (*bytesNeeded > m_buffer.size() - m_pos)
            return std::unexpected(ErrorCode::UnexpectedEof);

        std::vector<T> items;
        items.reserve(static_cast<std::size_t>(count));
        for (std::uint64_t i = 0; i < count; ++i) {
            T val {};
            std::memcpy(&val, m_buffer.data() + m_pos, sizeof(T));
            m_pos += sizeof(T);
            items.push_back(val);
        }
        return items;
    }

    /// @brief Reads a GGUF metadata value matching `type`.
    /// @brief Reads one scalar value of type `T` into `out.storage`.
    /// @tparam T Trivially copyable scalar type.
    /// @param[in,out] out Destination metadata value wrapper.
    /// @return Empty expected on success, or `ErrorCode`.
    /// @throws None (noexcept).
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - advances cursor via readScalar<T>
    template <typename T> [[nodiscard]] std::expected<void, ErrorCode> readScalarInto(MetadataValue& out) noexcept
    {
        const std::expected<T, ErrorCode> v = readScalar<T>();
        if (!v)
            return std::unexpected(v.error());
        out.storage = *v;
        return {};
    }

    /// @brief Reads one scalar array of element type `T` into `out.storage`.
    /// @tparam T Trivially copyable element type.
    /// @param[in] count Element count to decode.
    /// @param[in,out] out Destination metadata value wrapper.
    /// @return Empty expected on success, or `ErrorCode`.
    /// @throws std::bad_alloc when vector allocation fails.
    template <typename T>
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - advances cursor via readScalarArray<T>
    [[nodiscard]] std::expected<void, ErrorCode> readScalarArrayInto(std::uint64_t count, MetadataValue& out)
    {
        std::expected<std::vector<T>, ErrorCode> arr = readScalarArray<T>(count);
        if (!arr)
            return std::unexpected(arr.error());
        out.storage = std::move(*arr);
        return {};
    }

    /// @brief Reads a metadata array of booleans or strings into `out.storage`.
    /// @param[in] elemType Element type (`Bool` or `String`).
    /// @param[in] count Element count to decode.
    /// @param[in,out] out Destination metadata value wrapper.
    /// @return Empty expected on success, or `ErrorCode`.
    /// @throws std::bad_alloc when vector or string allocation fails.
    [[nodiscard]] std::expected<void, ErrorCode> readSpecialArrayInto(
        MetadataType elemType, std::uint64_t count, MetadataValue& out)
    {
        if (elemType == MetadataType::Bool) {
            std::expected<std::vector<std::uint8_t>, ErrorCode> raw = readScalarArray<std::uint8_t>(count);
            if (!raw)
                return std::unexpected(raw.error());
            std::vector<bool> bools;
            bools.reserve(raw->size());
            for (const std::uint8_t b : *raw)
                bools.push_back(b != 0);
            out.storage = std::move(bools);
            return {};
        }
        if (count > (m_buffer.size() - m_pos) / sizeof(std::uint64_t))
            return std::unexpected(ErrorCode::UnexpectedEof);
        std::vector<std::string> strings;
        strings.reserve(static_cast<std::size_t>(count));
        for (std::uint64_t i = 0; i < count; ++i) {
            std::expected<std::string, ErrorCode> s = readString();
            if (!s)
                return std::unexpected(s.error());
            strings.push_back(std::move(*s));
        }
        out.storage = std::move(strings);
        return {};
    }

    /// @brief Reads a metadata scalar or array of signed/unsigned 8-to-32-bit or float32 type.
    /// @param[in] type Element metadata type.
    /// @param[in] isArray True when reading an array of `count` elements.
    /// @param[in] count Element count (ignored when `isArray == false`).
    /// @param[in,out] out Destination metadata value wrapper.
    /// @return `true` when `type` matched this group, `false` otherwise, or `ErrorCode`.
    /// @throws std::bad_alloc when vector allocation fails.
    [[nodiscard]] std::expected<bool, ErrorCode> readSmallNumeric(
        MetadataType type, bool isArray, std::uint64_t count, MetadataValue& out)
    {
        auto read = [&]<typename T>() -> std::expected<bool, ErrorCode> {
            const std::expected<void, ErrorCode> r
                = isArray ? readScalarArrayInto<T>(count, out) : readScalarInto<T>(out);
            if (!r)
                return std::unexpected(r.error());
            return true;
        };
        switch (type) {
        case MetadataType::UInt8:
            return read.template operator()<std::uint8_t>();
        case MetadataType::Int8:
            return read.template operator()<std::int8_t>();
        case MetadataType::UInt16:
            return read.template operator()<std::uint16_t>();
        case MetadataType::Int16:
            return read.template operator()<std::int16_t>();
        case MetadataType::UInt32:
            return read.template operator()<std::uint32_t>();
        case MetadataType::Int32:
            return read.template operator()<std::int32_t>();
        case MetadataType::Float32:
            return read.template operator()<float>();
        default:
            return false;
        }
    }

    /// @brief Reads a metadata scalar or array of 64-bit integer or double type.
    /// @param[in] type Element metadata type.
    /// @param[in] isArray True when reading an array of `count` elements.
    /// @param[in] count Element count (ignored when `isArray == false`).
    /// @param[in,out] out Destination metadata value wrapper.
    /// @return `true` when `type` matched this group, `false` otherwise, or `ErrorCode`.
    /// @throws std::bad_alloc when vector allocation fails.
    [[nodiscard]] std::expected<bool, ErrorCode> readWideNumeric(
        MetadataType type, bool isArray, std::uint64_t count, MetadataValue& out)
    {
        auto read = [&]<typename T>() -> std::expected<bool, ErrorCode> {
            const std::expected<void, ErrorCode> r
                = isArray ? readScalarArrayInto<T>(count, out) : readScalarInto<T>(out);
            if (!r)
                return std::unexpected(r.error());
            return true;
        };
        switch (type) {
        case MetadataType::UInt64:
            return read.template operator()<std::uint64_t>();
        case MetadataType::Int64:
            return read.template operator()<std::int64_t>();
        case MetadataType::Float64:
            return read.template operator()<double>();
        default:
            return false;
        }
    }

    /// @brief Reads a metadata scalar or array using grouped numeric dispatch.
    /// @param[in] type Element metadata type.
    /// @param[in] isArray True when reading an array of `count` elements.
    /// @param[in] count Element count (ignored when `isArray == false`).
    /// @param[in,out] out Destination metadata value wrapper.
    /// @return Empty expected on success, or `ErrorCode`.
    /// @throws std::bad_alloc when vector allocation fails.
    [[nodiscard]] std::expected<void, ErrorCode> readNumericDispatch(
        MetadataType type, bool isArray, std::uint64_t count, MetadataValue& out)
    {
        const std::expected<bool, ErrorCode> small = readSmallNumeric(type, isArray, count, out);
        if (!small)
            return std::unexpected(small.error());
        if (*small)
            return {};
        const std::expected<bool, ErrorCode> wide = readWideNumeric(type, isArray, count, out);
        if (!wide)
            return std::unexpected(wide.error());
        if (*wide)
            return {};
        return std::unexpected(ErrorCode::InvalidMetadataType);
    }

    /// @brief Reads a GGUF metadata array value into `out`.
    /// @param[in,out] out Destination metadata value wrapper.
    /// @return Populated `MetadataValue`, or `ErrorCode`.
    /// @throws std::bad_alloc when vector or string allocation fails.
    [[nodiscard]] std::expected<MetadataValue, ErrorCode> readMetadataArray(MetadataValue out)
    {
        const std::expected<std::uint32_t, ErrorCode> rawElemType = readScalar<std::uint32_t>();
        if (!rawElemType)
            return std::unexpected(rawElemType.error());
        const std::expected<std::uint64_t, ErrorCode> count = readScalar<std::uint64_t>();
        if (!count)
            return std::unexpected(count.error());
        if (*rawElemType > static_cast<std::uint32_t>(MetadataType::Float64))
            return std::unexpected(ErrorCode::InvalidMetadataType);
        const MetadataType elemType = static_cast<MetadataType>(*rawElemType);
        const std::expected<void, ErrorCode> ok
            = ((elemType == MetadataType::Bool) || (elemType == MetadataType::String))
            ? readSpecialArrayInto(elemType, *count, out)
            : readNumericDispatch(elemType, true, *count, out);
        if (!ok)
            return std::unexpected(ok.error());
        return out;
    }

    /// @brief Reads a GGUF metadata value matching `type`.
    /// @param[in] type Declared metadata type tag.
    /// @return Parsed `MetadataValue`, or `ErrorCode`.
    /// @throws std::bad_alloc when string/array allocation fails.
    [[nodiscard]] std::expected<MetadataValue, ErrorCode> readMetadataValue(MetadataType type)
    {
        MetadataValue out;
        out.type = type;
        if (type == MetadataType::Array)
            return readMetadataArray(std::move(out));
        if (type == MetadataType::Bool) {
            const std::expected<std::uint8_t, ErrorCode> v = readScalar<std::uint8_t>();
            if (!v)
                return std::unexpected(v.error());
            out.storage = (*v != 0);
            return out;
        }
        if (type == MetadataType::String) {
            std::expected<std::string, ErrorCode> v = readString();
            if (!v)
                return std::unexpected(v.error());
            out.storage = std::move(*v);
            return out;
        }
        const std::expected<void, ErrorCode> ok = readNumericDispatch(type, false, 1, out);
        if (!ok)
            return std::unexpected(ok.error());
        return out;
    }

private:
    std::span<const std::byte> m_buffer; ///< Source GGUF byte span.
    std::size_t m_pos { 0 }; ///< Current byte offset.
};

/// @brief Associates one GGUF tensor type with its block element count and byte size.
/// @satisfies GGUF-001-03
struct TensorBlockSpec {
    TensorType type; ///< Tensor element or quantization tag.
    std::uint64_t elements; ///< Logical elements per encoded block.
    std::uint64_t bytes; ///< Encoded byte length per block.
};

/// @brief Canonical GGUF v3 block geometry table for supported tensor types.
constexpr std::array<TensorBlockSpec, 24> kTensorBlockSpecs { {
    { TensorType::F32, 1, 4 },
    { TensorType::F16, 1, 2 },
    { TensorType::BF16, 1, 2 },
    { TensorType::Q2_0, q20BlockElements, q20BlockBytes },
    { TensorType::Q4_0, 32, 18 },
    { TensorType::Q4_1, 32, 20 },
    { TensorType::Q5_0, 32, 22 },
    { TensorType::Q5_1, 32, 24 },
    { TensorType::Q8_0, 32, 34 },
    { TensorType::Q8_1, 32, 36 },
    { TensorType::Q2_K, superBlockElements, 84 },
    { TensorType::Q3_K, superBlockElements, 110 },
    { TensorType::Q4_K, superBlockElements, q4KBlockBytes },
    { TensorType::Q5_K, superBlockElements, 176 },
    { TensorType::Q6_K, superBlockElements, q6KBlockBytes },
    { TensorType::Q8_K, superBlockElements, 292 },
    { TensorType::IQ2_XXS, superBlockElements, iq2XxsBlockBytes },
    { TensorType::IQ2_XS, superBlockElements, iq2XsBlockBytes },
    { TensorType::IQ2_S, superBlockElements, iq2SBlockBytes },
    { TensorType::IQ3_XXS, superBlockElements, iq3XxsBlockBytes },
    { TensorType::IQ3_S, superBlockElements, iq3SBlockBytes },
    { TensorType::IQ4_NL, 32, iq4NlBlockBytes },
    { TensorType::IQ4_XS, superBlockElements, iq4XsBlockBytes },
    { TensorType::IQ1_M, superBlockElements, iq1MBlockBytes },
} };

/// @brief Associates one `ErrorCode` with its diagnostic message.
/// @satisfies GGUF-001-03
struct ErrorDescription {
    ErrorCode code; ///< Error enumerator.
    std::string_view message; ///< Static human-readable message.
};

/// @brief Diagnostic table covering every `ErrorCode` enumerator.
constexpr std::array<ErrorDescription, 12> kErrorDescriptions { {
    { ErrorCode::InvalidMagic, "Invalid GGUF magic bytes (expected 'GGUF')" },
    { ErrorCode::UnsupportedVersion, "Unsupported GGUF format version (expected v3)" },
    { ErrorCode::UnexpectedEof, "Unexpected end of GGUF file" },
    { ErrorCode::InvalidMetadataType, "Invalid or unsupported GGUF metadata type" },
    { ErrorCode::InvalidAlignment, "Invalid GGUF tensor alignment (must be a power of two)" },
    { ErrorCode::InvalidTensorDimensions, "Invalid GGUF tensor dimensions" },
    { ErrorCode::UnsupportedTensorType, "Unsupported GGUF tensor quantization type" },
    { ErrorCode::TensorOutOfBounds, "GGUF tensor payload extends past end of file" },
    { ErrorCode::ArithmeticOverflow, "Arithmetic overflow while computing GGUF offsets or sizes" },
    { ErrorCode::IoError, "POSIX I/O error while mapping GGUF file" },
    { ErrorCode::EmptyFile, "GGUF file is empty" },
    { ErrorCode::InvalidShardSequence, "Invalid multi-shard GGUF split sequence or filename" },
} };

/// @brief Parses `count` GGUF metadata key-value pairs into `out`.
/// @param[in,out] cursor Binary cursor positioned at the metadata section.
/// @param[in] count Number of metadata entries to parse.
/// @param[out] out Destination metadata table.
/// @return Empty expected on success, or `ErrorCode`.
/// @throws std::bad_alloc when metadata storage allocation fails.
/// @satisfies GGUF-001-03
[[nodiscard]] std::expected<void, ErrorCode> parseMetadataEntries(
    Cursor& cursor, std::uint64_t count, FileView::MetadataMap& out)
{
    out.reserve(static_cast<std::size_t>(std::min<std::uint64_t>(count, 4096)));
    for (std::uint64_t i = 0; i < count; ++i) {
        std::expected<std::string, ErrorCode> key = cursor.readString();
        if (!key)
            return std::unexpected(key.error());

        const std::expected<std::uint32_t, ErrorCode> rawType = cursor.readScalar<std::uint32_t>();
        if (!rawType)
            return std::unexpected(rawType.error());
        if (*rawType > static_cast<std::uint32_t>(MetadataType::Float64))
            return std::unexpected(ErrorCode::InvalidMetadataType);

        std::expected<MetadataValue, ErrorCode> value = cursor.readMetadataValue(static_cast<MetadataType>(*rawType));
        if (!value)
            return std::unexpected(value.error());

        out.emplace_back(std::move(*key), std::move(*value));
    }
    return {};
}

/// @brief Parses one GGUF tensor descriptor from `cursor`.
/// @param[in,out] cursor Binary cursor positioned at a tensor info entry.
/// @return Parsed `TensorInfo` on success, or `ErrorCode`.
/// @throws std::bad_alloc when tensor name allocation fails.
/// @satisfies GGUF-001-03
[[nodiscard]] std::expected<TensorInfo, ErrorCode> parseSingleTensor(Cursor& cursor)
{
    std::expected<std::string, ErrorCode> name = cursor.readString();
    if (!name)
        return std::unexpected(name.error());

    const std::expected<std::uint32_t, ErrorCode> dimCount = cursor.readScalar<std::uint32_t>();
    if (!dimCount)
        return std::unexpected(dimCount.error());
    if ((*dimCount == 0) || (*dimCount > maxDimensions))
        return std::unexpected(ErrorCode::InvalidTensorDimensions);

    TensorInfo info;
    info.name           = std::move(*name);
    info.dimensionCount = *dimCount;
    for (std::uint32_t d = 0; d < *dimCount; ++d) {
        const std::expected<std::uint64_t, ErrorCode> dim = cursor.readScalar<std::uint64_t>();
        if (!dim)
            return std::unexpected(dim.error());
        info.dimensions[d] = *dim;
    }

    const std::expected<std::uint32_t, ErrorCode> rawTensorType = cursor.readScalar<std::uint32_t>();
    if (!rawTensorType)
        return std::unexpected(rawTensorType.error());
    const std::optional<TensorType> tensorType = toTensorType(*rawTensorType);
    if (!tensorType)
        return std::unexpected(ErrorCode::UnsupportedTensorType);
    info.type = *tensorType;

    const std::expected<std::uint64_t, ErrorCode> offset = cursor.readScalar<std::uint64_t>();
    if (!offset)
        return std::unexpected(offset.error());
    info.offset = *offset;

    const std::expected<std::uint64_t, ErrorCode> byteSize
        = computeTensorByteSize(info.type, std::span(info.dimensions).first(info.dimensionCount));
    if (!byteSize)
        return std::unexpected(byteSize.error());
    info.byteSize = *byteSize;

    return info;
}

/// @brief Parses `count` GGUF tensor descriptors into `out`.
/// @param[in,out] cursor Binary cursor positioned at the tensor info table.
/// @param[in] count Number of tensor descriptors to parse.
/// @param[out] out Destination tensor descriptor list.
/// @return Empty expected on success, or `ErrorCode`.
/// @throws std::bad_alloc when vector allocation fails.
/// @satisfies GGUF-001-05
[[nodiscard]] std::expected<void, ErrorCode> parseTensorTable(
    Cursor& cursor, std::uint64_t count, std::vector<TensorInfo>& out)
{
    out.reserve(static_cast<std::size_t>(std::min<std::uint64_t>(count, 4096)));
    std::unordered_set<std::string> seenNames;
    for (std::uint64_t i = 0; i < count; ++i) {
        std::expected<TensorInfo, ErrorCode> info = parseSingleTensor(cursor);
        if (!info)
            return std::unexpected(info.error());
        if (!seenNames.insert(info->name).second)
            return std::unexpected(ErrorCode::InvalidTensorDimensions);
        out.push_back(std::move(*info));
    }
    return {};
}

/// @brief Verifies that every tensor payload lies strictly within `[0, bufferSize]`.
/// @param[in] dataOffset Aligned byte offset of the tensor data section.
/// @param[in] bufferSize Total size of the mapped file buffer in bytes.
/// @param[in] tensors Parsed tensor descriptors to check.
/// @return Empty expected on success, or `ErrorCode` on overflow or out-of-bounds.
/// @throws None (noexcept).
/// @satisfies GGUF-001-05
[[nodiscard]] std::expected<void, ErrorCode> validateTensorBounds(
    std::uint64_t dataOffset, std::size_t bufferSize, const std::vector<TensorInfo>& tensors) noexcept
{
    if (dataOffset > bufferSize)
        return std::unexpected(ErrorCode::TensorOutOfBounds);

    for (const TensorInfo& info : tensors) {
        const std::expected<std::uint64_t, ErrorCode> absStart = checkedAdd(dataOffset, info.offset);
        if (!absStart)
            return std::unexpected(absStart.error());
        const std::expected<std::uint64_t, ErrorCode> absEnd = checkedAdd(*absStart, info.byteSize);
        if (!absEnd)
            return std::unexpected(absEnd.error());
        if (*absEnd > bufferSize)
            return std::unexpected(ErrorCode::TensorOutOfBounds);
    }
    return {};
}

/// @brief Holds validated GGUF header version and section counts.
/// @satisfies GGUF-001-05
struct HeaderCounts {
    std::uint32_t version { 0 }; ///< Validated GGUF format version.
    std::uint64_t tensorCount { 0 }; ///< Number of tensors in the file.
    std::uint64_t metadataCount { 0 }; ///< Number of metadata KV entries.
};

/// @brief Reads and validates the GGUF version, tensor count, and metadata count.
/// @param[in,out] cursor Binary cursor positioned right after the 4-byte magic prefix.
/// @return Validated `HeaderCounts`, or `ErrorCode`.
/// @throws None (noexcept).
/// @satisfies GGUF-001-05
[[nodiscard]] std::expected<HeaderCounts, ErrorCode> parseHeaderCounts(Cursor& cursor) noexcept
{
    const std::expected<std::uint32_t, ErrorCode> version = cursor.readScalar<std::uint32_t>();
    if (!version)
        return std::unexpected(version.error());
    if (*version != supportedVersion)
        return std::unexpected(ErrorCode::UnsupportedVersion);

    const std::expected<std::uint64_t, ErrorCode> tensorCount = cursor.readScalar<std::uint64_t>();
    if (!tensorCount)
        return std::unexpected(tensorCount.error());

    const std::expected<std::uint64_t, ErrorCode> metadataCount = cursor.readScalar<std::uint64_t>();
    if (!metadataCount)
        return std::unexpected(metadataCount.error());

    return HeaderCounts { .version = *version, .tensorCount = *tensorCount, .metadataCount = *metadataCount };
}

} // namespace

/// @satisfies GGUF-001-05
std::optional<std::uint64_t> tensorBlockElements(TensorType type) noexcept
{
    for (const TensorBlockSpec& spec : kTensorBlockSpecs) {
        if (spec.type == type)
            return spec.elements;
    }
    return std::nullopt;
}

/// @satisfies GGUF-001-05
std::optional<std::uint64_t> tensorBlockBytes(TensorType type) noexcept
{
    for (const TensorBlockSpec& spec : kTensorBlockSpecs) {
        if (spec.type == type)
            return spec.bytes;
    }
    return std::nullopt;
}

/// @satisfies GGUF-001-05
std::expected<std::uint64_t, ErrorCode> computeTensorByteSize(
    TensorType type, std::span<const std::uint64_t> dimensions) noexcept
{
    if (dimensions.empty() || (dimensions.size() > maxDimensions))
        return std::unexpected(ErrorCode::InvalidTensorDimensions);

    const std::optional<std::uint64_t> blockElems = tensorBlockElements(type);
    const std::optional<std::uint64_t> blockBytes = tensorBlockBytes(type);
    if (!blockElems || !blockBytes)
        return std::unexpected(ErrorCode::UnsupportedTensorType);

    std::uint64_t totalElems = 1;
    for (const std::uint64_t dim : dimensions) {
        if (dim == 0)
            return std::unexpected(ErrorCode::InvalidTensorDimensions);
        const std::expected<std::uint64_t, ErrorCode> prod = checkedMul(totalElems, dim);
        if (!prod)
            return std::unexpected(prod.error());
        totalElems = *prod;
    }

    if ((totalElems % *blockElems) != 0)
        return std::unexpected(ErrorCode::InvalidTensorDimensions);

    const std::uint64_t blocks = totalElems / *blockElems;
    return checkedMul(blocks, *blockBytes);
}

/// @satisfies GGUF-001-05
std::string_view describeError(ErrorCode code) noexcept
{
    for (const ErrorDescription& entry : kErrorDescriptions) {
        if (entry.code == code)
            return entry.message;
    }
    return "Unknown GGUF error";
}

// misra-cpp23-exempt: MISRA-M23-019 (static-call-operator) - static factory method cannot be const-qualified
std::expected<FileView, ErrorCode> FileView::parse(std::span<const std::byte> buffer)
{
    if (buffer.size() < magicBytes.size())
        return std::unexpected(ErrorCode::UnexpectedEof);
    if (std::memcmp(buffer.data(), magicBytes.data(), magicBytes.size()) != 0)
        return std::unexpected(ErrorCode::InvalidMagic);

    Cursor cursor(buffer.subspan(magicBytes.size()));
    const std::expected<HeaderCounts, ErrorCode> header = parseHeaderCounts(cursor);
    if (!header)
        return std::unexpected(header.error());

    FileView view;
    view.m_buffer  = buffer;
    view.m_version = header->version;

    if (const std::expected<void, ErrorCode> metaRes
        = parseMetadataEntries(cursor, header->metadataCount, view.m_metadata);
        !metaRes) {
        return std::unexpected(metaRes.error());
    }
    const std::optional<std::uint32_t> alignOpt = view.getUInt32("general.alignment");
    if (alignOpt) {
        if (!isPowerOfTwo(*alignOpt))
            return std::unexpected(ErrorCode::InvalidAlignment);
        view.m_alignment = static_cast<std::size_t>(*alignOpt);
    }
    const std::expected<void, ErrorCode> tensorRes = parseTensorTable(cursor, header->tensorCount, view.m_tensors);
    if (!tensorRes) {
        return std::unexpected(tensorRes.error());
    }

    const std::uint64_t rawHeaderEnd = static_cast<std::uint64_t>(magicBytes.size() + cursor.position());
    const std::uint64_t alignMask    = static_cast<std::uint64_t>(view.m_alignment - 1);

    const std::expected<std::uint64_t, ErrorCode> padded = checkedAdd(rawHeaderEnd, alignMask);
    if (!padded)
        return std::unexpected(padded.error());
    view.m_tensorDataOffset = *padded & ~alignMask;

    if (const std::expected<void, ErrorCode> boundsRes
        = validateTensorBounds(view.m_tensorDataOffset, buffer.size(), view.m_tensors);
        !boundsRes) {
        return std::unexpected(boundsRes.error());
    }
    return view;
}

} // namespace gguf
