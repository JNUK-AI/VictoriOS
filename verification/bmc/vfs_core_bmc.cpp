// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 26
#include "victorios/fs/Ext2Fs.hpp"
#include "victorios/fs/TarArchive.hpp"
#include "victorios/fs/VfsCore.hpp"
#include "victorios/sys/ProcFs.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);

struct BmcMockBlockDev {
    bool readSectors(uint64_t, uint32_t, victorios::types::Span<uint8_t>) const noexcept
    {
        return false;
    }
    bool writeSectors(uint64_t, uint32_t, victorios::types::Span<const uint8_t>) noexcept
    {
        return false;
    }
    bool flush() const noexcept
    {
        return false;
    }
    uint64_t sectorCount() const noexcept
    {
        return 0ULL;
    }
    bool isInitialized() const noexcept
    {
        return false;
    }
};

int main()
{
    // VfsCore path normalisation stays rooted at '/' and rejects null output.
    char normBuf[16] {};
    size_t outLen = 0U;
    assert(!victorios::fs::VfsCore::normalizePath("/a", nullptr, 0U, outLen));
    assert(victorios::fs::VfsCore::normalizePath("/a/../b", normBuf, sizeof(normBuf), outLen));
    assert(normBuf[0] == '/' && normBuf[1] == 'b' && normBuf[2] == '\0' && outLen == 2U);

    // Ext2Fs superblock default invariants and layout checks.
    victorios::fs::Ext2Superblock sb {};
    assert(sb.blockSize == 1024U && sb.blocksCount == 0U);
    assert(sizeof(victorios::fs::Ext2Inode) > 0U);
    static_assert(sizeof(victorios::fs::VfsStat) > 0U);
    static_assert(victorios::fs::NodeKind::File != victorios::fs::NodeKind::Directory);
    static_assert(sizeof(victorios::fs::CachedBlockDevice<BmcMockBlockDev, 2U>) > 0U);
    static_assert(sizeof(victorios::fs::Ext2AllocBase<BmcMockBlockDev>) > 0U);

    // TarArchive octal parser and zero-block checks (non-zero byte exits on iteration 0).
    assert(!victorios::fs::TarArchive::isZeroBlock(nullptr));
    uint8_t nonZeroBlk[512] {};
    nonZeroBlk[0] = static_cast<uint8_t>((__VERIFIER_nondet_uint() & 0x7FU) | 1U);
    assert(!victorios::fs::TarArchive::isZeroBlock(nonZeroBlk));
    uint64_t parsedOct = 0ULL;
    assert(victorios::fs::TarArchive::parseOctal("000010", 6U, parsedOct) && parsedOct == 8ULL);
    assert(!victorios::fs::TarArchive::parseOctal("009999", 6U, parsedOct));

    // ProcFs bounded unsigned integer parser and telemetry formatters.
    int32_t outPid = 0;
    assert(
        victorios::sys::ProcFs::parseBoundedUint(victorios::types::StringView("42", 2U), 100, outPid) && outPid == 42);
    assert(!victorios::sys::ProcFs::parseBoundedUint(victorios::types::StringView("200", 3U), 100, outPid));
    char fmtBuf[256] {};
    victorios::abi::EdacTelemetry edacTel {};
    edacTel.totalCe = 3ULL;
    assert(victorios::sys::ProcFs::formatEdacInfo(edacTel, fmtBuf, sizeof(fmtBuf)) > 0U);
    victorios::abi::RedundancyTelemetry redTel {};
    redTel.failovers = 2ULL;
    assert(victorios::sys::ProcFs::formatRedundancyInfo(redTel, fmtBuf, sizeof(fmtBuf)) > 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
