#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding filesystem archive, pipe, and Virtual File System (VFS) primitives.
namespace victorios::fs {

/// @brief Fixed 512-byte sector size for POSIX Tape Archive (TAR) blocks.
inline constexpr size_t kTarBlockSize = 512U;

/// @brief 512-byte Uniform Standard Tape Archive (USTAR) file header layout.
/// @satisfies VICTORIOS-SRV-VFS-001-04
struct [[gnu::packed]] TarHeader {
    /// @brief Null-terminated entry path relative to archive root.
    char name[100];
    /// @brief Octal ASCII Unix permission mode string.
    char mode[8];
    /// @brief Octal ASCII owner user identifier string.
    char uid[8];
    /// @brief Octal ASCII owner group identifier string.
    char gid[8];
    /// @brief Octal ASCII payload size in bytes.
    char size[12];
    /// @brief Octal ASCII modification timestamp.
    char mtime[12];
    /// @brief Octal ASCII header checksum field.
    char chksum[8];
    /// @brief Entry type character ('0' or '\\0' for file, '5' for directory).
    char typeflag;
    /// @brief Target path for symbolic or hard links.
    char linkname[100];
    /// @brief USTAR magic string ("ustar").
    char magic[6];
    /// @brief USTAR version characters ("00").
    char version[2];
    /// @brief Owner user name string.
    char uname[32];
    /// @brief Owner group name string.
    char gname[32];
    /// @brief Character or block device major number.
    char devmajor[8];
    /// @brief Character or block device minor number.
    char devminor[8];
    /// @brief Optional path prefix prepended before name.
    char prefix[155];
    /// @brief Trailing zero padding aligning TarHeader to 512 bytes.
    char padding[12];
};

static_assert(sizeof(TarHeader) == kTarBlockSize, "TarHeader must be 512 bytes");

/// @brief Read-only descriptor of one parsed entry inside an in-memory TAR image.
/// @satisfies VICTORIOS-SRV-VFS-001-04
struct TarEntryView {
    /// @brief Entry path slice relative to archive root.
    victorios::types::StringView name;
    /// @brief Payload byte slice inside the archive backing buffer.
    victorios::types::Span<const uint8_t> data;
    /// @brief Optional normalised link target path when isSymlink is true.
    victorios::types::StringView linkTarget {};
    /// @brief Unix permission mode bits parsed from the TAR header.
    uint32_t mode { 0x1A4U };
    /// @brief True when this TAR entry represents a directory ('5').
    bool isDirectory { false };
    /// @brief True when this TAR entry represents a symbolic link ('2').
    bool isSymlink { false };
};

/// @brief Zero-allocation POSIX USTAR archive validator and reader.
/// @satisfies VICTORIOS-SRV-VFS-001-04
class TarArchive {
public:
    /// @brief Parse an ASCII octal field bounded by spaces or null bytes.
    /// @param field Character array holding octal digits.
    /// @param length Byte capacity of field.
    /// @param outValue Output 64-bit unsigned integer parsed from field.
    /// @return True when at least one valid octal digit was parsed without errors.
    static constexpr bool parseOctal(const char* field, size_t length, uint64_t& outValue) noexcept
    {
        if ((field == nullptr) || (length == 0U))
            return false;

        size_t i = 0U;
        while ((i < length) && ((field[i] == ' ') || (field[i] == '\0')))
            ++i;

        uint64_t value = 0ULL;
        bool sawDigit  = false;
        for (; i < length; ++i) {
            const char ch = field[i];
            if ((ch == ' ') || (ch == '\0'))
                break;
            if ((ch < '0') || (ch > '7'))
                return false;
            value    = (value << 3U) | static_cast<uint64_t>(ch - '0');
            sawDigit = true;
        }
        if (!sawDigit)
            return false;

        outValue = value;
        return true;
    }

    /// @brief Verify the unsigned byte checksum of a 512-byte TAR header block.
    /// @param hdr Parsed 512-byte TarHeader structure.
    /// @return True when the stored octal checksum matches the computed unsigned byte sum.
    static bool verifyChecksum(const TarHeader& hdr) noexcept
    {
        uint64_t expected = 0ULL;
        if (!parseOctal(hdr.chksum, sizeof(hdr.chksum), expected))
            return false;

        const auto* raw = static_cast<const uint8_t*>(static_cast<const void*>(&hdr));
        uint64_t sum    = 0ULL;
        for (size_t i = 0U; i < kTarBlockSize; ++i) {
            const bool inChecksum = ((i >= 148U) && (i < 156U));
            sum += inChecksum ? static_cast<uint64_t>(' ') : static_cast<uint64_t>(raw[i]);
        }
        return sum == expected;
    }

    /// @brief Check whether a 512-byte TAR block consists entirely of zero bytes.
    /// @param block Pointer to at least kTarBlockSize readable bytes.
    /// @return True when block is non-null and every byte equals zero.
    static constexpr bool isZeroBlock(const uint8_t* block) noexcept
    {
        if (block == nullptr)
            return false;
        for (size_t i = 0U; i < kTarBlockSize; ++i) {
            if (block[i] != 0U)
                return false;
        }
        return true;
    }

    /// @brief Iterate every valid entry inside a TAR image and invoke callback(TarEntryView).
    /// @tparam Callback Functor accepting const TarEntryView&.
    /// @param archive Full in-memory TAR image byte span.
    /// @param callback Invoked once per valid file or directory entry.
    /// @return Count of valid entries visited before end-of-archive or corruption.
    template <typename Callback>
    static size_t forEachEntry(victorios::types::Span<const uint8_t> archive, Callback&& callback) noexcept
    {
        size_t visited = 0U;
        size_t offset  = 0U;

        while (offset + kTarBlockSize <= archive.size()) {
            const uint8_t* block = archive.data() + offset;
            if (isZeroBlock(block))
                break;

            const auto* hdr = static_cast<const TarHeader*>(static_cast<const void*>(block));
            if (!verifyChecksum(*hdr))
                break;

            uint64_t fileSize = 0ULL;
            if (!parseOctal(hdr->size, sizeof(hdr->size), fileSize))
                break;

            const uint64_t remaining = static_cast<uint64_t>(archive.size() - (offset + kTarBlockSize));
            if (fileSize > remaining)
                break;

            const TarEntryView entry
                = buildEntryView(*hdr, archive.subspan(offset + kTarBlockSize, static_cast<size_t>(fileSize)));
            callback(entry);
            ++visited;

            const uint64_t alignedPayload = alignUpBlock(fileSize);
            if (alignedPayload > remaining)
                break;
            offset += kTarBlockSize + static_cast<size_t>(alignedPayload);
        }

        return visited;
    }

    /// @brief Locate the first entry matching targetPath inside an in-memory TAR image.
    /// @param archive Full in-memory TAR image byte span.
    /// @param targetPath Relative or rooted path such as "/etc/motd" or "etc/motd".
    /// @param outEntry Output descriptor populated when targetPath is found.
    /// @return True when targetPath matched an entry inside archive.
    static bool findEntry(victorios::types::Span<const uint8_t> archive, victorios::types::StringView targetPath,
        TarEntryView& outEntry) noexcept
    {
        const victorios::types::StringView want = stripLeadingPath(targetPath);
        if (want.empty())
            return false;

        bool found = false;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - callback return count unused by caller
        (void)forEachEntry(archive, [&](const TarEntryView& entry) {
            if (!found && equalStrings(entry.name, want)) {
                outEntry = entry;
                found    = true;
            }
        });
        return found;
    }

private:
    /// @brief Build a TarEntryView descriptor from a validated TAR header and payload span.
    /// @param hdr Validated 512-byte TAR header block.
    /// @param payload Byte span covering the entry payload.
    /// @return Populated TarEntryView descriptor.
    static TarEntryView buildEntryView(const TarHeader& hdr, victorios::types::Span<const uint8_t> payload) noexcept
    {
        uint64_t parsedMode = 0x1A4ULL;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
        (void)parseOctal(hdr.mode, sizeof(hdr.mode), parsedMode);
        const bool isSym = (hdr.typeflag == '2');
        return TarEntryView {
            .name = normalizeEntryName(hdr.name, sizeof(hdr.name)),
            .data = payload,
            .linkTarget
            = isSym ? normalizeRawName(hdr.linkname, sizeof(hdr.linkname)) : victorios::types::StringView {},
            .mode        = static_cast<uint32_t>(parsedMode & 0xFFFULL),
            .isDirectory = (hdr.typeflag == '5'),
            .isSymlink   = isSym,
        };
    }

    /// @brief Align a byte size upward to the next 512-byte TAR block boundary.
    /// @param bytes Payload size in bytes.
    /// @return Block-aligned byte count.
    static constexpr uint64_t alignUpBlock(uint64_t bytes) noexcept
    {
        return (bytes + kTarBlockSize - 1ULL) & ~(static_cast<uint64_t>(kTarBlockSize) - 1ULL);
    }

    /// @brief Strip leading "./", leading '/', and trailing '/' slashes from a path slice.
    /// @param path Input path StringView.
    /// @return Normalised path StringView relative to archive root.
    static constexpr victorios::types::StringView stripLeadingPath(victorios::types::StringView path) noexcept
    {
        size_t start = 0U;
        while ((start + 1U < path.size()) && (path[start] == '.') && (path[start + 1U] == '/'))
            start += 2U;
        while ((start < path.size()) && (path[start] == '/'))
            ++start;
        size_t end = path.size();
        while ((end > start) && (path[end - 1U] == '/'))
            --end;
        return victorios::types::StringView(path.data() + start, end - start);
    }

    /// @brief Extract and normalise a bounded TAR header filename into a StringView.
    /// @param rawName Header name buffer.
    /// @param cap Byte capacity of rawName.
    /// @return Normalised relative StringView pointing inside rawName.
    static constexpr victorios::types::StringView normalizeEntryName(const char* rawName, size_t cap) noexcept
    {
        size_t len = 0U;
        while ((len < cap) && (rawName[len] != '\0'))
            ++len;
        return stripLeadingPath(victorios::types::StringView(rawName, len));
    }

    /// @brief Extract a null-terminated link target string without altering leading slashes.
    /// @param rawName Header linkname buffer.
    /// @param cap Byte capacity of rawName.
    /// @return Bounded StringView slice inside rawName.
    static constexpr victorios::types::StringView normalizeRawName(const char* rawName, size_t cap) noexcept
    {
        size_t len = 0U;
        while ((len < cap) && (rawName[len] != '\0'))
            ++len;
        return victorios::types::StringView(rawName, len);
    }

    /// @brief Compare two StringView values byte-for-byte.
    /// @param lhs Left string slice.
    /// @param rhs Right string slice.
    /// @return True when sizes and characters match identically.
    static constexpr bool equalStrings(victorios::types::StringView lhs, victorios::types::StringView rhs) noexcept
    {
        if (lhs.size() != rhs.size())
            return false;
        for (size_t i = 0U; i < lhs.size(); ++i) {
            if (lhs[i] != rhs[i])
                return false;
        }
        return true;
    }
};

} // namespace victorios::fs
