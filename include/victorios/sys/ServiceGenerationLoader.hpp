#pragma once

#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/sys/ServiceManifestParser.hpp"
#include "victorios/sys/ServiceSupervisor.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Zero-allocation loader and digest verifier for immutable multi-service generation bundles.
namespace victorios::sys {

/// @brief Error codes returned when loading an immutable service generation bundle.
/// @satisfies VICTORIOS-SVC-004-01
enum class GenerationLoadError : uint8_t {
    /// @brief Generation bundle parsed, resolved, and verified cleanly.
    Ok = 0U,
    /// @brief Input generation bundle span was empty.
    EmptyBundle = 1U,
    /// @brief Generation header line was missing or malformed.
    InvalidHeader = 2U,
    /// @brief One embedded version-two manifest failed parsing or confinement compilation.
    ManifestFailed = 3U,
    /// @brief Resolved service graph failed capability, tree, or acyclicity validation.
    GraphFailed = 4U,
    /// @brief Computed generation `BLAKE3` digest disagreed with pinned header digest.
    DigestMismatch = 5U
};

/// @brief Parsed generation bundle metadata extracted from header lines.
/// @satisfies VICTORIOS-SVC-004-01
struct GenerationBundleHeader {
    /// @brief Declared generation identifier (`>= 1`).
    uint32_t generationId { 0U };
    /// @brief Optional pinned `32`-byte `BLAKE3` generation digest.
    uint8_t expectedDigest[victorios::crypto::kBlake3OutBytes] {};
    /// @brief True when the bundle header pinned an expected `BLAKE3` digest.
    bool hasExpectedDigest { false };
};

/// @brief Freestanding parser loading multi-service generation bundles into a validated `ServiceGraph`.
/// @satisfies VICTORIOS-SVC-004-01
class ServiceGenerationLoader {
public:
    /// @brief Load, validate, and hash a multi-service generation bundle or single JSON manifest.
    /// @param input Raw generation bundle or single JSON manifest bytes.
    /// @param posture Active deployment posture controlling confinement lock flags.
    /// @param outGraph Destination service graph populated and resolved on success.
    /// @param ioGenId Input fallback generation identifier; updated with parsed header ID when present.
    /// @param outDigest Destination `32`-byte `BLAKE3` digest of the resolved generation.
    /// @return `GenerationLoadError::Ok` on success, or specific validation error.
    /// @satisfies VICTORIOS-SVC-004-01
    static GenerationLoadError loadBundle(victorios::types::Span<const uint8_t> input, const PosturePolicy& posture,
        ServiceGraph& outGraph, uint32_t& ioGenId, uint8_t outDigest[victorios::crypto::kBlake3OutBytes]) noexcept
    {
        outGraph.reset();
        if (input.empty() || (outDigest == nullptr)) {
            return GenerationLoadError::EmptyBundle;
        }
        size_t pos = skipLeadingSpace(input);
        if (pos >= input.size()) {
            return GenerationLoadError::EmptyBundle;
        }
        if (input[pos] == static_cast<uint8_t>('{')) {
            return loadSingleManifest(input, posture, outGraph, ioGenId, outDigest);
        }
        GenerationBundleHeader hdr {};
        const GenerationLoadError herr = parseBundleHeader(input, pos, hdr);
        if (herr != GenerationLoadError::Ok) {
            return herr;
        }
        const GenerationLoadError merr = parseManifestSections(input, pos, posture, outGraph);
        if (merr != GenerationLoadError::Ok) {
            return merr;
        }
        if (outGraph.validateAndResolve() != ServiceGraphError::Ok) {
            return GenerationLoadError::GraphFailed;
        }
        if (!ServiceSupervisor::computeGenerationDigest(outGraph, outDigest)) {
            return GenerationLoadError::GraphFailed;
        }
        if (hdr.hasExpectedDigest && !digestsEqual(hdr.expectedDigest, outDigest)) {
            return GenerationLoadError::DigestMismatch;
        }
        ioGenId = hdr.generationId;
        return GenerationLoadError::Ok;
    }

private:
    /// @brief Advance index past ASCII whitespace bytes.
    /// @param input Source byte span. @return Index of first non-whitespace byte.
    static constexpr size_t skipLeadingSpace(victorios::types::Span<const uint8_t> input) noexcept
    {
        size_t pos = 0U;
        for (size_t step = 0U; (step < 64U) && (pos < input.size()); ++step) {
            const uint8_t c = input[pos];
            if ((c == ' ') || (c == '\t') || (c == '\r') || (c == '\n')) {
                ++pos;
            } else {
                break;
            }
        }
        return pos;
    }

    /// @brief Constant-time equality check over two `32`-byte digests.
    /// @param a First digest. @param b Second digest. @return True when all 32 bytes match.
    static constexpr bool digestsEqual(const uint8_t a[victorios::crypto::kBlake3OutBytes],
        const uint8_t b[victorios::crypto::kBlake3OutBytes]) noexcept
    {
        unsigned int diff = 0U;
        for (size_t i = 0U; i < victorios::crypto::kBlake3OutBytes; ++i) {
            diff |= (static_cast<unsigned int>(a[i]) ^ static_cast<unsigned int>(b[i]));
        }
        return diff == 0U;
    }

    /// @brief Decode one hexadecimal character into a nibble in `[0, 15]`.
    /// @param ch Raw ASCII byte. @param outNibble Output nibble. @return True on valid hex.
    static constexpr bool decodeHexNibble(uint8_t ch, uint8_t& outNibble) noexcept
    {
        if ((ch >= '0') && (ch <= '9')) {
            outNibble = static_cast<uint8_t>(ch - '0');
            return true;
        }
        if ((ch >= 'a') && (ch <= 'f')) {
            outNibble = static_cast<uint8_t>(10U + static_cast<uint8_t>(ch - 'a'));
            return true;
        }
        if ((ch >= 'A') && (ch <= 'F')) {
            outNibble = static_cast<uint8_t>(10U + static_cast<uint8_t>(ch - 'A'));
            return true;
        }
        return false;
    }

    /// @brief Check whether byte slice `line` begins with ASCII literal `prefix`.
    /// @param line Source slice. @param prefix Null-terminated literal. @param plen Literal length. @return True on
    /// match.
    static constexpr bool startsWith(
        victorios::types::Span<const uint8_t> line, const char* prefix, size_t plen) noexcept
    {
        if (line.size() < plen) {
            return false;
        }
        for (size_t i = 0U; i < plen; ++i) {
            if (line[i] != static_cast<uint8_t>(prefix[i])) {
                return false;
            }
        }
        return true;
    }

    /// @brief Check whether `line` equals the `---` manifest section separator.
    /// @param line Trimmed line slice. @return True when equal to `---`.
    static constexpr bool isSectionSeparator(victorios::types::Span<const uint8_t> line) noexcept
    {
        return (line.size() == 3U) && (line[0] == '-') && (line[1] == '-') && (line[2] == '-');
    }

    /// @brief Read the next line starting at `pos` (stripping trailing `\r`), advancing `pos` past `\n`.
    /// @param input Source byte span. @param pos In-out byte offset. @return Slice covering the line.
    static constexpr victorios::types::Span<const uint8_t> nextLine(
        victorios::types::Span<const uint8_t> input, size_t& pos) noexcept
    {
        const size_t start = pos;
        while ((pos < input.size()) && (input[pos] != '\n')) {
            ++pos;
        }
        size_t end = pos;
        if (pos < input.size()) {
            ++pos;
        }
        if ((end > start) && (input[end - 1U] == '\r')) {
            --end;
        }
        return victorios::types::Span<const uint8_t>(input.data() + start, end - start);
    }

    /// @brief Parse a non-empty positive 32-bit decimal generation identifier.
    /// @param text Decimal digit slice. @param outVal Parsed integer. @return True on valid positive value.
    static constexpr bool parsePositiveU32(victorios::types::Span<const uint8_t> text, uint32_t& outVal) noexcept
    {
        if (text.empty()) {
            return false;
        }
        uint64_t acc = 0ULL;
        for (size_t i = 0U; i < text.size(); ++i) {
            if ((text[i] < '0') || (text[i] > '9')) {
                return false;
            }
            acc = (acc * 10ULL) + static_cast<uint64_t>(text[i] - '0');
            if (acc > 0xFFFFFFFFULL) {
                return false;
            }
        }
        if (acc == 0ULL) {
            return false;
        }
        outVal = static_cast<uint32_t>(acc);
        return true;
    }

    /// @brief Parse a 64-character hexadecimal `BLAKE3` digest slice.
    /// @param hex 64-byte hex slice. @param outDigest Destination 32-byte digest. @return True on success.
    static constexpr bool parseDigest64(
        victorios::types::Span<const uint8_t> hex, uint8_t outDigest[victorios::crypto::kBlake3OutBytes]) noexcept
    {
        if (hex.size() != 64U) {
            return false;
        }
        for (size_t i = 0U; i < victorios::crypto::kBlake3OutBytes; ++i) {
            uint8_t hi = 0U;
            uint8_t lo = 0U;
            if (!decodeHexNibble(hex[i * 2U], hi) || !decodeHexNibble(hex[(i * 2U) + 1U], lo)) {
                return false;
            }
            outDigest[i] = static_cast<uint8_t>((static_cast<unsigned int>(hi) << 4U) | static_cast<unsigned int>(lo));
        }
        return true;
    }

    /// @brief Apply one non-empty header line (`generation` or `blake3`) to `hdr`.
    /// @param line Trimmed header line slice. @param hdr Output parsed header.
    /// @return `GenerationLoadError::Ok` on valid line, or `InvalidHeader`.
    static constexpr GenerationLoadError applyHeaderLine(
        victorios::types::Span<const uint8_t> line, GenerationBundleHeader& hdr) noexcept
    {
        if (startsWith(line, "generation ", 11U)) {
            const victorios::types::Span<const uint8_t> val(line.data() + 11U, line.size() - 11U);
            return ((hdr.generationId == 0U) && parsePositiveU32(val, hdr.generationId))
                ? GenerationLoadError::Ok
                : GenerationLoadError::InvalidHeader;
        }
        if (startsWith(line, "blake3 ", 7U)) {
            const victorios::types::Span<const uint8_t> val(line.data() + 7U, line.size() - 7U);
            if (hdr.hasExpectedDigest || !parseDigest64(val, hdr.expectedDigest)) {
                return GenerationLoadError::InvalidHeader;
            }
            hdr.hasExpectedDigest = true;
            return GenerationLoadError::Ok;
        }
        return GenerationLoadError::InvalidHeader;
    }

    /// @brief Parse generation header lines until the first `---` manifest separator.
    /// @param input Full bundle span. @param pos In-out byte offset. @param hdr Output parsed header.
    /// @return `GenerationLoadError::Ok` when `generation <id>` and first `---` are valid.
    static constexpr GenerationLoadError parseBundleHeader(
        victorios::types::Span<const uint8_t> input, size_t& pos, GenerationBundleHeader& hdr) noexcept
    {
        for (size_t lineIdx = 0U; (lineIdx < 16U) && (pos < input.size()); ++lineIdx) {
            const victorios::types::Span<const uint8_t> line = nextLine(input, pos);
            if (line.empty() || (line[0] == '#')) {
                continue;
            }
            if (isSectionSeparator(line)) {
                return (hdr.generationId != 0U) ? GenerationLoadError::Ok : GenerationLoadError::InvalidHeader;
            }
            const GenerationLoadError rc = applyHeaderLine(line, hdr);
            if (rc != GenerationLoadError::Ok) {
                return rc;
            }
        }
        return GenerationLoadError::InvalidHeader;
    }

    /// @brief Parse one JSON manifest slice and register it in `outGraph`.
    /// @param slice Raw JSON bytes. @param posture Deployment posture. @param outGraph Target graph.
    /// @return `GenerationLoadError::Ok` on success.
    static GenerationLoadError addManifestSlice(
        victorios::types::Span<const uint8_t> slice, const PosturePolicy& posture, ServiceGraph& outGraph) noexcept
    {
        ServiceManifest manifest {};
        if (ServiceManifestParser::parse(slice, manifest) != ServiceManifestError::Ok) {
            return GenerationLoadError::ManifestFailed;
        }
        ConfinementBundle bundle {};
        if (!compileServiceConfinement(manifest, posture, bundle)) {
            return GenerationLoadError::ManifestFailed;
        }
        if (outGraph.addService(manifest, bundle) != ServiceGraphError::Ok) {
            return GenerationLoadError::GraphFailed;
        }
        return GenerationLoadError::Ok;
    }

    /// @brief Load a single standalone JSON manifest as a one-service generation.
    /// @param input Raw JSON manifest bytes. @param posture Active posture. @param outGraph Target graph.
    /// @param genId Fallback generation ID (requires `>= 1`). @param outDigest Output 32-byte digest.
    /// @return `GenerationLoadError::Ok` on success.
    static GenerationLoadError loadSingleManifest(victorios::types::Span<const uint8_t> input,
        const PosturePolicy& posture, ServiceGraph& outGraph, uint32_t genId,
        uint8_t outDigest[victorios::crypto::kBlake3OutBytes]) noexcept
    {
        if (genId == 0U) {
            return GenerationLoadError::InvalidHeader;
        }
        const GenerationLoadError err = addManifestSlice(input, posture, outGraph);
        if (err != GenerationLoadError::Ok) {
            return err;
        }
        if ((outGraph.validateAndResolve() != ServiceGraphError::Ok)
            || !ServiceSupervisor::computeGenerationDigest(outGraph, outDigest)) {
            return GenerationLoadError::GraphFailed;
        }
        return GenerationLoadError::Ok;
    }

    /// @brief Split remaining bundle bytes on `---` delimiters and register each JSON manifest.
    /// @param input Full bundle span. @param pos Byte offset right after first `---`. @param posture Active posture.
    /// @param outGraph Destination service graph. @return `GenerationLoadError::Ok` on success.
    static GenerationLoadError parseManifestSections(victorios::types::Span<const uint8_t> input, size_t pos,
        const PosturePolicy& posture, ServiceGraph& outGraph) noexcept
    {
        for (size_t svcIdx = 0U; (svcIdx < kMaxServices) && (pos < input.size()); ++svcIdx) {
            const size_t secStart = pos;
            size_t secEnd         = input.size();
            while (pos < input.size()) {
                const size_t lineStart                           = pos;
                const victorios::types::Span<const uint8_t> line = nextLine(input, pos);
                if (isSectionSeparator(line)) {
                    secEnd = lineStart;
                    break;
                }
            }
            const victorios::types::Span<const uint8_t> slice(input.data() + secStart, secEnd - secStart);
            if (skipLeadingSpace(slice) < slice.size()) {
                const GenerationLoadError err = addManifestSlice(slice, posture, outGraph);
                if (err != GenerationLoadError::Ok) {
                    return err;
                }
            }
        }
        while (pos < input.size()) {
            const victorios::types::Span<const uint8_t> tail = nextLine(input, pos);
            if (!isSectionSeparator(tail) && (skipLeadingSpace(tail) < tail.size())) {
                return GenerationLoadError::GraphFailed;
            }
        }
        return (outGraph.serviceCount() > 0U) ? GenerationLoadError::Ok : GenerationLoadError::EmptyBundle;
    }
};

} // namespace victorios::sys
