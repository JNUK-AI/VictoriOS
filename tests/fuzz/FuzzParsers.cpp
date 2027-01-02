#include "victorios/boot/VerifiedBootPolicy.hpp"
#include "victorios/elf/DynamicSection.hpp"
#include "victorios/elf/Elf64.hpp"
#include "victorios/elf/MerkleVerity.hpp"
#include "victorios/elf/TlsOps.hpp"
#include "victorios/fs/BlkCryptoVolume.hpp"
#include "victorios/fs/TarArchive.hpp"
#include "victorios/fs/UnveilTable.hpp"
#include "victorios/hal/AcpiMadt.hpp"
#include "victorios/libc/PatternOps.hpp"
#include "victorios/libc/WordexpOps.hpp"
#include "victorios/mm/EdacConfig.hpp"
#include "victorios/net/NetProtocols.hpp"
#include "victorios/sys/AppManifest.hpp"
#include "victorios/sys/RedundancyConfig.hpp"
#include "victorios/sys/SecurityPosture.hpp"
#include "victorios/sys/ServiceGenerationLoader.hpp"
#include "victorios/sys/ServiceGraph.hpp"
#include "victorios/sys/ServiceManifestParser.hpp"
#include "victorios/xcu/MdocParser.hpp"
#include "victorios/xcu/ShellCore.hpp"
#include "victorios/xcu/XcuArchiveMacroParsers.hpp"
#include "victorios/xcu/XcuFsCore.hpp"
#include "victorios/xcu/XcuParsers.hpp"
#include "victorios/xcu/XcuProgCore.hpp"
#include "victorios/xcu/XcuSearchCore.hpp"
#include "victorios/xcu/XcuTextCore.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

namespace {

/// @brief In-memory physical memory reader backing `AcpiMadtParser` fuzzing.
struct FuzzAcpiMem {
    /// @brief Maximum fuzzed payload prefix length copied into the ACPI window.
    static constexpr size_t kMaxPayloadBytes = 4096U;
    /// @brief Minimum readable table window required by `AcpiMadtParser` (`65536` bytes).
    static constexpr size_t kTableWindowBytes = 65536U;
    /// @brief Zero-padded physical memory backing store for ACPI fuzzing.
    static inline uint8_t mem[kMaxPayloadBytes + kTableWindowBytes] {};
    /// @brief Active fuzzed payload length in bytes (`<= kMaxPayloadBytes`).
    static inline size_t activeLen { 0U };

    /// @brief Copy fuzzed bytes into the start of `mem`.
    /// @param src Fuzz payload pointer.
    /// @param len Fuzz payload byte length.
    static void load(const uint8_t* src, size_t len) noexcept
    {
        activeLen = len < kMaxPayloadBytes ? len : kMaxPayloadBytes;
        for (size_t i = 0U; i < activeLen; ++i)
            mem[i] = src[i];
    }

    /// @brief Zero the active fuzzed prefix after each iteration.
    static void clear() noexcept
    {
        for (size_t i = 0U; i < activeLen; ++i)
            mem[i] = 0U;
        activeLen = 0U;
    }

    /// @brief Return a pointer inside `mem` for offsets in `[1, activeLen]`.
    /// @param phys Synthetic 1-based physical offset.
    /// @return Pointer with at least `kTableWindowBytes` readable bytes, or `nullptr`.
    static const void* readPtr(uint64_t phys) noexcept
    {
        if (phys == 0ULL || phys > activeLen)
            return nullptr;
        return mem + (phys - 1ULL);
    }
};

} // namespace

/// @brief Structure-aware `libFuzzer` entry point exercising core freestanding parsers.
/// @param data Raw fuzz input bytes.
/// @param size Number of bytes in `data`.
/// @return Always zero.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if (data == nullptr || size == 0U)
        return 0;

    const uint8_t mode     = static_cast<uint8_t>(data[0] % 25U);
    const uint8_t* payload = data + 1U;
    const size_t len       = size - 1U;
    const victorios::types::Span<const uint8_t> span(payload, len);

    char text[128] {};
    const size_t copyLen = len < 127U ? len : 127U;
    for (size_t i = 0U; i < copyLen; ++i)
        text[i] = static_cast<char>(payload[i]);

    switch (mode) {
    case 0U: {
        victorios::elf::LoadSpan outSpan {};
        (void)victorios::elf::Elf64Parser::validate(span);
        (void)victorios::elf::Elf64Parser::computeLoadSpan(span, outSpan);
        break;
    }
    case 1U: {
        (void)victorios::fs::TarArchive::forEachEntry(span, [](const victorios::fs::TarEntryView&) noexcept {});
        break;
    }
    case 2U: {
        victorios::net::EthernetView eth {};
        if (victorios::net::parseEthernet(span, eth)) {
            victorios::net::ArpPacket arp {};
            (void)victorios::net::parseArp(eth.payload, arp);
            victorios::net::Ipv4View ip {};
            if (victorios::net::parseIpv4(eth.payload, ip)) {
                victorios::net::UdpView udp {};
                victorios::net::TcpView tcp {};
                (void)victorios::net::parseUdp(ip.srcIp, ip.dstIp, ip.payload, udp);
                (void)victorios::net::parseTcp(ip.srcIp, ip.dstIp, ip.payload, tcp);
            }
        }
        break;
    }
    case 3U: {
        char pat[64] {};
        char str[64] {};
        const size_t half = len / 2U;
        const size_t pLen = half < 63U ? half : 63U;
        const size_t sLen = (len - half) < 63U ? (len - half) : 63U;
        for (size_t i = 0U; i < pLen; ++i)
            pat[i] = static_cast<char>(payload[i]);
        for (size_t i = 0U; i < sLen; ++i)
            str[i] = static_cast<char>(payload[half + i]);
        (void)victorios::libc::fnMatch(pat, str, victorios::libc::kFnmPathname);
        break;
    }
    case 4U: {
        victorios::libc::WordexpResult res {};
        (void)victorios::libc::wordexpSplitWords(text, res);
        break;
    }
    case 5U: {
        victorios::xcu::ShellToken toks[32] {};
        const size_t nToks = victorios::xcu::lexShellLine(text, copyLen, toks, 32U);
        assert(nToks <= 32U);
        char decoded[64] {};
        (void)victorios::xcu::decodeAnsiCString(text, copyLen, decoded, sizeof(decoded));
        int64_t val = 0;
        (void)victorios::xcu::evalShellArith(text, val);
        victorios::xcu::ParamSpec spec {};
        (void)victorios::xcu::parseParamExpansion(text, copyLen, spec);
        break;
    }
    case 6U: {
        uint32_t outMode = 0U;
        (void)victorios::xcu::parseChmodMode(text, 0644U, outMode);
        uint64_t bytes = 0U;
        (void)victorios::xcu::parseDdSize(text, bytes);
        break;
    }
    case 7U: {
        victorios::xcu::CutRange ranges[8] {};
        (void)victorios::xcu::parseCutRanges(text, ranges, 8U);
        uint8_t setBuf[64] {};
        (void)victorios::xcu::expandTrSet(text, setBuf, sizeof(setBuf));
        break;
    }
    case 8U: {
        (void)victorios::xcu::matchSimpleRegex(text, "sample input", false);
        victorios::xcu::SedRange sed {};
        (void)victorios::xcu::parseSedCommandHeader(text, sed);
        victorios::xcu::DiffHunkHeader hunk {};
        (void)victorios::xcu::parseUnifiedHunkHeader(text, hunk);
        int32_t line = 0;
        (void)victorios::xcu::parseEdAddress(text, 1, 100, line);
        break;
    }
    case 9U: {
        victorios::xcu::AwkField fields[8] {};
        const victorios::xcu::AwkSplitRequest awkReq { text, copyLen, ':', false };
        const size_t nFields = victorios::xcu::splitAwkFields(awkReq, fields, 8U);
        assert(nFields <= 8U);
        int64_t val = 0;
        (void)victorios::xcu::evalBcIntegerExpr(text, val);
        victorios::xcu::PrintfSpec spec {};
        (void)victorios::xcu::parsePrintfSpec(text, spec);
        break;
    }
    case 10U: {
        int64_t val = 0;
        (void)victorios::xcu::evalM4Expr(text, val);
        uint64_t oct = 0U;
        (void)victorios::xcu::parseOctalField(text, copyLen, oct);
        char quote          = '\0';
        int msgId           = 0;
        const char* msgText = nullptr;
        size_t msgLen       = 0U;
        (void)victorios::xcu::parseGencatLine(text, quote, msgId, msgText, msgLen);
        const char* joinField = nullptr;
        size_t joinLen        = 0U;
        const victorios::xcu::JoinFieldSpec joinSpec { text, 1U, ':', (copyLen & 1U) != 0U };
        (void)victorios::xcu::extractJoinField(joinSpec, joinField, joinLen);
        int joinFile   = 0;
        size_t joinIdx = 0U;
        (void)victorios::xcu::parseJoinOutToken(text, joinFile, joinIdx);
        int firstPage = 1;
        int columns   = 1;
        (void)victorios::xcu::parsePrPageSpec(text, firstPage, columns);
        break;
    }
    case 11U: {
        victorios::xcu::MdocToken toks[16] {};
        const size_t nMdoc = victorios::xcu::splitMdocTokens(text, copyLen, toks, 16U);
        assert(nMdoc <= 16U);
        break;
    }
    case 12U: {
        victorios::net::IcmpEchoView icmp {};
        (void)victorios::net::parseIcmpEcho(span, icmp);
        char dnsName[256] {};
        size_t nextOff = 0U;
        (void)victorios::net::decodeDnsName(span, 0U, dnsName, sizeof(dnsName), nextOff);
        uint32_t outIp = 0U;
        (void)victorios::net::parseDnsAReply(span, 0x1234U, "example.com", outIp);
        break;
    }
    case 13U: {
        victorios::elf::TlsSegmentInfo tlsInfo {};
        (void)victorios::elf::TlsOps::parseTlsSegment(span, tlsInfo);
        break;
    }
    case 14U: {
        victorios::elf::DynamicInfo dynInfo {};
        (void)victorios::elf::DynamicSectionParser::parse(span, dynInfo);
        break;
    }
    case 15U: {
        FuzzAcpiMem::load(payload, len);
        victorios::hal::MadtInfo madtInfo {};
        (void)victorios::hal::AcpiMadtParser<FuzzAcpiMem>::parse(1ULL, madtInfo);
        FuzzAcpiMem::clear();
        break;
    }
    case 16U: {
        victorios::mm::EdacRuntimeConfig cfg {};
        const victorios::mm::EdacBuildCaps caps = victorios::mm::defaultBuildCaps();
        const bool ok                           = victorios::mm::EdacConfigParser::parse(span, caps, cfg);
        assert(cfg.domains[0].enforce != victorios::mm::EdacEnforce::StrictTrap);
        assert(ok || (cfg.badRangeCount == 0U));
        break;
    }
    case 17U: {
        victorios::sys::RedundancyRuntimeConfig rcfg {};
        const victorios::sys::RedundancyBuildCaps rcaps = victorios::sys::defaultRedundancyBuildCaps();
        const bool ok = victorios::sys::RedundancyConfigParser::parse(span, rcaps, rcfg);
        assert(ok || (rcfg.groupCount == 3U));
        break;
    }
    case 18U: {
        victorios::sys::PosturePolicy policy {};
        const bool ok = victorios::sys::SecurityPostureParser::parse(span, policy);
        assert(!ok || (policy.minRamMb >= 512U));
        assert(!ok || (policy.maxIpcOverheadPct <= 20U));
        break;
    }
    case 19U: {
        (void)victorios::sys::AppManifestParser::validateSchemaKeywords(span);
        victorios::sys::AppManifest manifest {};
        const victorios::sys::ManifestError rc = victorios::sys::AppManifestParser::parseManifest(span, manifest);
        if (rc == victorios::sys::ManifestError::Ok) {
            assert(manifest.version == 1U);
            assert(manifest.unveilCount <= victorios::sys::kMaxManifestUnveils);
            assert(manifest.socketCount <= victorios::sys::kMaxManifestSockets);
        }
        break;
    }
    case 20U: {
        victorios::boot::PcrBankState bank {};
        bank.reset();
        uint8_t meas[32] {};
        for (size_t i = 0U; i < 32U && i < len; ++i)
            meas[i] = payload[i];
        const size_t idx = len > 0U ? static_cast<size_t>(payload[0] % 20U) : 0U;
        const bool ok    = victorios::boot::extendPcrDigest(bank, idx, meas);
        assert(ok == (idx < victorios::boot::kPcrBankCount));
        break;
    }
    case 21U: {
        victorios::elf::VerityHeader hdr {};
        hdr.magic         = victorios::elf::kVerityHeaderMagic;
        hdr.version       = victorios::elf::kVerityHeaderVersion;
        hdr.pageCount     = 4U;
        hdr.fileSizeBytes = 4ULL * victorios::elf::kVerityPageBytes;
        victorios::elf::MerkleProof proof {};
        proof.pageIndex = len > 0U ? static_cast<uint32_t>(payload[0] % 8U) : 0U;
        proof.depth     = len > 1U ? static_cast<uint32_t>(payload[1] % 20U) : 0U;
        (void)victorios::elf::verifyMerklePage(hdr, span, proof);
        break;
    }
    case 22U: {
        uint8_t tweak[16] {};
        for (size_t i = 0U; i < 16U && i < len; ++i)
            tweak[i] = payload[i];
        victorios::fs::XtsOps::gfMulX(tweak);
        break;
    }
    case 23U: {
        victorios::sys::ServiceManifest svcManifest {};
        const victorios::sys::ServiceManifestError rc = victorios::sys::ServiceManifestParser::parse(span, svcManifest);
        if (rc == victorios::sys::ServiceManifestError::Ok) {
            assert(svcManifest.manifestVersion == 2U);
            assert(svcManifest.provideCount <= victorios::sys::kMaxServiceProvides);
            assert(svcManifest.requireCount <= victorios::sys::kMaxServiceRequires);
            const victorios::sys::PosturePolicy p
                = victorios::sys::SecurityPostureParser::resolvePolicy(victorios::sys::PostureId::InternetService);
            victorios::sys::ConfinementBundle bundle {};
            if (victorios::sys::compileServiceConfinement(svcManifest, p, bundle)) {
                victorios::sys::ServiceGraph g;
                (void)g.addService(svcManifest, bundle);
                (void)g.validateAndResolve();
            }
        }
        victorios::sys::ServiceGraph bg;
        uint32_t bGen = 1U;
        uint8_t bDig[32] {};
        const victorios::sys::PosturePolicy p2
            = victorios::sys::SecurityPostureParser::resolvePolicy(victorios::sys::PostureId::InternetService);
        (void)victorios::sys::ServiceGenerationLoader::loadBundle(span, p2, bg, bGen, bDig);
        break;
    }
    default: {
        char canon[victorios::fs::kMaxUnveilPathLen] {};
        size_t canonLen = 0U;
        (void)victorios::fs::canonicaliseUnveilPath(victorios::types::StringView(text, copyLen), canon, canonLen);
        break;
    }
    }
    return 0;
}
