#include "victorios/mm/EdacCodecs.hpp"
#include "victorios/mm/EdacConfig.hpp"
#include "victorios/mm/EdacPageTracker.hpp"
#include "victorios/mm/EdacStepState.hpp"
#include "victorios/mm/PhysicalAllocator.hpp"
#include "victorios/mm/UserSpace.hpp"
#include "victorios/sys/ProcFs.hpp"

#include <gtest/gtest.h>
#include <stdint.h>
#include <string>

namespace {

using victorios::mm::Crc32c;
using victorios::mm::DramFrameScreener;
using victorios::mm::EccProtected;
using victorios::mm::EdacBootScreen;
using victorios::mm::EdacBuildCaps;
using victorios::mm::EdacCodec;
using victorios::mm::EdacConfigParser;
using victorios::mm::EdacDomain;
using victorios::mm::EdacDomainPolicy;
using victorios::mm::EdacEnforce;
using victorios::mm::EdacPageRegSpec;
using victorios::mm::EdacPageTracker;
using victorios::mm::EdacRuntimeConfig;
using victorios::mm::EdacStatus;
using victorios::mm::EdacStepWindow;
using victorios::mm::EdacUePolicy;
using victorios::mm::PhysicalAllocator;
using victorios::mm::SecDed64;

struct HostEdacBackend {
    static constexpr size_t kFrameCount = 8U;
    alignas(16) uint8_t frames[kFrameCount][4096] {};
    bool used[kFrameCount] {};
    bool failAlloc { false };
    bool failVirt { false };

    uint64_t allocateZeroedFrame() noexcept
    {
        if (failAlloc) {
            return 0ULL;
        }
        for (size_t i = 0U; i < kFrameCount; ++i) {
            if (!used[i]) {
                used[i] = true;
                for (size_t b = 0U; b < 4096U; ++b) {
                    frames[i][b] = 0U;
                }
                return static_cast<uint64_t>(i + 1U) * 4096ULL;
            }
        }
        return 0ULL;
    }

    bool freeFrame(uint64_t phys) noexcept
    {
        if ((phys == 0ULL) || ((phys & 4095ULL) != 0ULL)) {
            return false;
        }
        const size_t idx = static_cast<size_t>((phys / 4096ULL) - 1U);
        if ((idx >= kFrameCount) || !used[idx]) {
            return false;
        }
        used[idx] = false;
        return true;
    }

    void* physToVirt(uint64_t phys) noexcept
    {
        if (failVirt || (phys == 0ULL) || ((phys & 4095ULL) != 0ULL)) {
            return nullptr;
        }
        const size_t idx = static_cast<size_t>((phys / 4096ULL) - 1U);
        return idx < kFrameCount ? frames[idx] : nullptr;
    }
};

victorios::types::Span<const uint8_t> asBytes(const char* text, size_t len) noexcept
{
    return victorios::types::Span<const uint8_t>(static_cast<const uint8_t*>(static_cast<const void*>(text)), len);
}

TEST(EdacCodecsTest, Crc32cMatchesCastagnoliVectorAndHandlesNull)
{
    const char vec[] = "123456789";
    EXPECT_EQ(Crc32c::compute(static_cast<const uint8_t*>(static_cast<const void*>(vec)), 9U), 0xE3069283U);
    EXPECT_EQ(Crc32c::compute(nullptr, 0U), 0U);
    EXPECT_EQ(Crc32c::computePage4K(nullptr), 0U);

    alignas(8) uint8_t page[4096] {};
    const uint32_t base = Crc32c::computePage4K(page);
    page[1023] ^= 0x01U;
    EXPECT_NE(Crc32c::computePage4K(page), base);
}

TEST(EdacCodecsTest, SecDed64CorrectsAllSingleBitFlipsAndDetectsDoubleBitFlips)
{
    const uint64_t patterns[] = {
        0x0000000000000000ULL,
        0xFFFFFFFFFFFFFFFFULL,
        0x0123456789ABCDEFULL,
        0xA55A5AA5F00F0FF0ULL,
    };
    for (const uint64_t base : patterns) {
        const uint8_t baseEcc = SecDed64::encode(base);
        uint64_t d            = base;
        uint8_t e             = baseEcc;
        EXPECT_EQ(SecDed64::decode(d, e), EdacStatus::Clean);

        for (unsigned int bit = 0U; bit < 64U; ++bit) {
            d = base ^ (1ULL << bit);
            e = baseEcc;
            EXPECT_EQ(SecDed64::decode(d, e), EdacStatus::Corrected);
            EXPECT_EQ(d, base);
            EXPECT_EQ(e, baseEcc);
        }
        for (unsigned int ebit = 0U; ebit < 8U; ++ebit) {
            d = base;
            e = static_cast<uint8_t>(baseEcc ^ static_cast<uint8_t>(1U << ebit));
            EXPECT_EQ(SecDed64::decode(d, e), EdacStatus::Corrected);
            EXPECT_EQ(d, base);
            EXPECT_EQ(e, baseEcc);
        }
    }

    const uint64_t sample = 0xCAFEBABE12345678ULL;
    const uint8_t ecc     = SecDed64::encode(sample);
    for (unsigned int i = 0U; i < 64U; i += 7U) {
        for (unsigned int j = i + 1U; j < 64U; j += 11U) {
            uint64_t d = sample ^ (1ULL << i) ^ (1ULL << j);
            uint8_t e  = ecc;
            EXPECT_EQ(SecDed64::decode(d, e), EdacStatus::Uncorrectable);
        }
    }
    uint64_t badData = sample ^ (1ULL << 5U);
    uint8_t badEcc   = static_cast<uint8_t>(ecc ^ 0x04U);
    EXPECT_EQ(SecDed64::decode(badData, badEcc), EdacStatus::Uncorrectable);
    EXPECT_EQ(SecDed64::dataBitToPos(99U), SecDed64::kNoDataBit);
    EXPECT_EQ(SecDed64::posToDataBit(0U), SecDed64::kNoDataBit);
    EXPECT_EQ(SecDed64::posToDataBit(4U), SecDed64::kNoDataBit);
    EXPECT_EQ(SecDed64::posToDataBit(72U), SecDed64::kNoDataBit);
}

TEST(EdacCodecsTest, SecDed64PageAndEccProtectedWrapper)
{
    uint64_t words[victorios::mm::kEdacWordsPerPage4K] {};
    uint8_t ecc[victorios::mm::kEdacWordsPerPage4K] {};
    words[0]  = 0x1122334455667788ULL;
    words[99] = 0x8877665544332211ULL;
    SecDed64::encodePage4K(nullptr, ecc);
    SecDed64::encodePage4K(words, ecc);
    words[0] ^= (1ULL << 12U);
    uint32_t corrected     = 0U;
    uint32_t uncorrectable = 0U;
    EXPECT_EQ(SecDed64::decodePage4K(nullptr, ecc, corrected, uncorrectable), EdacStatus::Uncorrectable);
    EXPECT_EQ(SecDed64::decodePage4K(words, ecc, corrected, uncorrectable), EdacStatus::Corrected);
    EXPECT_EQ(corrected, 1U);
    EXPECT_EQ(uncorrectable, 0U);
    EXPECT_EQ(words[0], 0x1122334455667788ULL);

    words[99] ^= (1ULL << 2U) | (1ULL << 19U);
    EXPECT_EQ(SecDed64::decodePage4K(words, ecc, corrected, uncorrectable), EdacStatus::Uncorrectable);
    EXPECT_EQ(uncorrectable, 1U);

    EccProtected<uint64_t> box {};
    box.write(0x55AA55AA00FF00FFULL);
    uint64_t out = 0ULL;
    EXPECT_EQ(box.read(out), EdacStatus::Clean);
    EXPECT_EQ(out, 0x55AA55AA00FF00FFULL);
    EXPECT_EQ(box.rawWordPtrForFaultTest(1U), nullptr);
    *box.rawWordPtrForFaultTest(0U) ^= (1ULL << 31U);
    EXPECT_EQ(box.read(out), EdacStatus::Corrected);
    EXPECT_EQ(out, 0x55AA55AA00FF00FFULL);
    *box.rawWordPtrForFaultTest(0U) ^= (1ULL << 1U) | (1ULL << 2U);
    EXPECT_EQ(box.read(out), EdacStatus::Uncorrectable);
}

TEST(EdacConfigTest, ParsesFullConfigOverridesAndRanges)
{
    static constexpr char kText[] = "# comment\n"
                                    "\n"
                                    "boot.screen = march_clflush\n"
                                    "boot.screen_max_frames = 32\n"
                                    "boot.bad_frames = 0x200000-0x204000\n"
                                    "boot.fault_inject = false\n"
                                    "scrub.pages_per_tick = 12\n"
                                    "scrub.clflush = false\n"
                                    "kernel.codec = secded64\n"
                                    "kernel.enforce = strict_trap\n"
                                    "kernel.on_ue = panic\n"
                                    "servers.codec = replica_crc\n"
                                    "servers.enforce = cold_seal\n"
                                    "servers.ce_threshold = 0\n"
                                    "servers.clflush = true\n"
                                    "userspace.codec = crc32c\n"
                                    "userspace.enforce = scrub_ro\n"
                                    "userspace.on_ue = log\n"
                                    "program./bin/crit.codec = secded64\n"
                                    "program./bin/crit.enforce = strict_trap\n"
                                    "program./bin/crit.on_ue = sigbus\n";

    const EdacBuildCaps caps { true, true, true, true, true };
    EdacRuntimeConfig cfg {};
    ASSERT_TRUE(EdacConfigParser::parse(asBytes(kText, sizeof(kText) - 1U), caps, cfg));
    EXPECT_EQ(cfg.bootScreen, EdacBootScreen::MarchClflush);
    EXPECT_EQ(cfg.bootScreenMaxFrames, 32U);
    EXPECT_EQ(cfg.scrubPagesPerTick, 12U);
    EXPECT_FALSE(cfg.scrubClflush);
    EXPECT_FALSE(cfg.faultInjectSelfTest);
    EXPECT_EQ(cfg.badRangeCount, 1U);
    EXPECT_EQ(cfg.badRanges[0].startPhys, 0x200000ULL);
    EXPECT_EQ(cfg.badRanges[0].endPhys, 0x204000ULL);
    // Kernel always forbids strict_trap.
    EXPECT_EQ(cfg.domains[0].enforce, EdacEnforce::ScrubRo);
    EXPECT_EQ(cfg.domains[1].codec, EdacCodec::ReplicaCrc);
    EXPECT_EQ(cfg.domains[1].ceThreshold, 1U);
    EXPECT_EQ(cfg.domains[2].onUe, EdacUePolicy::Log);

    const EdacDomainPolicy crit = EdacConfigParser::resolvePolicy(cfg, EdacDomain::Userspace, "/bin/crit");
    EXPECT_EQ(crit.codec, EdacCodec::SecDed64);
    EXPECT_EQ(crit.enforce, EdacEnforce::StrictTrap);
    EXPECT_EQ(EdacConfigParser::resolvePolicy(cfg, EdacDomain::Userspace, "/bin/other").codec, EdacCodec::Crc32c);
    EXPECT_NE(EdacConfigParser::encodeActiveFlags(cfg), 0ULL);
}

TEST(EdacConfigTest, RejectsInvalidLinesAndClampsBuildCaps)
{
    static constexpr char kReq[] = "boot.screen = quick\n"
                                   "boot.fault_inject = 1\n"
                                   "servers.codec = replica_crc\n"
                                   "userspace.enforce = strict_trap\n";
    const EdacBuildCaps restricted { true, false, false, false, false };
    EdacRuntimeConfig cfg {};
    ASSERT_TRUE(EdacConfigParser::parse(asBytes(kReq, sizeof(kReq) - 1U), restricted, cfg));
    EXPECT_EQ(cfg.bootScreen, EdacBootScreen::Off);
    EXPECT_FALSE(cfg.faultInjectSelfTest);
    EXPECT_EQ(cfg.domains[1].codec, EdacCodec::SecDed64);
    EXPECT_EQ(cfg.domains[2].enforce, EdacEnforce::ColdSeal);

    const EdacBuildCaps disabled { false, false, false, false, false };
    ASSERT_TRUE(EdacConfigParser::parse(asBytes(kReq, sizeof(kReq) - 1U), disabled, cfg));
    EXPECT_EQ(cfg.domains[0].codec, EdacCodec::Off);
    EXPECT_EQ(cfg.domains[1].codec, EdacCodec::Off);
    EXPECT_EQ(cfg.domains[2].codec, EdacCodec::Off);

    const char* badConfigs[] = {
        "no_equals_sign\n",
        "boot.screen = bogus\n",
        "boot.bad_frames = 0x5000-0x2000\n",
        "boot.bad_frames = nothex-0x2000\n",
        "boot.bad_frames = 0x1000\n",
        "boot.fault_inject = maybe\n",
        "scrub.pages_per_tick = 999\n",
        "scrub.unknown = true\n",
        "servers.codec = turbo\n",
        "servers.enforce = magic\n",
        "servers.on_ue = ignore\n",
        "servers.badfield = 1\n",
        "program.nodot = off\n",
        "unknown.key = value\n",
    };
    const EdacBuildCaps full { true, true, true, true, true };
    for (const char* bad : badConfigs) {
        size_t len = 0U;
        while (bad[len] != '\0') {
            ++len;
        }
        EXPECT_FALSE(EdacConfigParser::parse(asBytes(bad, len), full, cfg)) << bad;
    }
    EXPECT_FALSE(EdacConfigParser::parse(victorios::types::Span<const uint8_t>(nullptr, 5000U), full, cfg));
}

TEST(EdacQuarantineTest, QuarantinedFramesNeverReturnToFreePool)
{
    constexpr size_t kTotalFrames = 264U;
    constexpr size_t kBitmapBytes = kTotalFrames / 8U;
    uint8_t bitmap[kBitmapBytes] {};
    uint8_t qBitmap[kBitmapBytes] {};
    uint16_t refs[kTotalFrames] {};
    const victorios::boot::MemoryRegion region {
        .baseAddress = victorios::mm::kLowReservedLimit,
        .lengthBytes = 8ULL * victorios::mm::kFrameSize,
        .kind        = victorios::boot::MemoryKind::Usable,
        .reserved    = 0U,
    };
    victorios::boot::BootInfo info {};
    info.magic       = victorios::boot::kBootInfoMagic;
    info.version     = victorios::boot::kBootInfoVersion;
    info.regionCount = 1U;
    info.hhdmOffset  = 0xFFFF800000000000ULL;
    info.regions     = &region;

    PhysicalAllocator alloc {};
    ASSERT_TRUE(alloc.initialize(info, victorios::types::Span<uint8_t>(bitmap, kBitmapBytes), 0ULL));
    ASSERT_TRUE(alloc.attachRefCounts(victorios::types::Span<uint16_t>(refs, kTotalFrames), 0ULL));
    ASSERT_TRUE(alloc.attachQuarantineBitmap(victorios::types::Span<uint8_t>(qBitmap, kBitmapBytes), 0ULL));

    EXPECT_FALSE(alloc.quarantineFrame(0ULL));
    EXPECT_FALSE(alloc.quarantineFrame(victorios::mm::kLowReservedLimit + 1ULL));
    EXPECT_EQ(alloc.quarantineRange(0x200000ULL, 0x100000ULL), 0U);

    const uint64_t f1 = alloc.allocateFrame();
    ASSERT_NE(f1, 0ULL);
    ASSERT_TRUE(alloc.retainFrame(f1));
    ASSERT_TRUE(alloc.quarantineFrame(f1));
    EXPECT_TRUE(alloc.quarantineFrame(f1));
    EXPECT_TRUE(alloc.isFrameQuarantined(f1));
    EXPECT_EQ(alloc.quarantinedFrames(), 1U);
    EXPECT_FALSE(alloc.retainFrame(f1));
    EXPECT_TRUE(alloc.freeFrame(f1));
    EXPECT_EQ(alloc.frameRefCount(f1), 1U);
    EXPECT_TRUE(alloc.freeFrame(f1));
    EXPECT_EQ(alloc.freeFrames(), 7U);

    const uint64_t fFree = victorios::mm::kLowReservedLimit + (3ULL * victorios::mm::kFrameSize);
    EXPECT_EQ(alloc.quarantineRange(fFree, fFree + (2ULL * victorios::mm::kFrameSize)), 2U);
    EXPECT_EQ(alloc.quarantinedFrames(), 3U);
    EXPECT_EQ(alloc.freeFrames(), 5U);
}

TEST(EdacTrackerAndStepTest, CoversCodecsMigrationWindowScreenerAndProcFs)
{
    HostEdacBackend backend {};
    const uint64_t p1 = backend.allocateZeroedFrame();
    const uint64_t p2 = backend.allocateZeroedFrame();
    const uint64_t p3 = backend.allocateZeroedFrame();
    ASSERT_NE(p1, 0ULL);
    ASSERT_NE(p2, 0ULL);
    ASSERT_NE(p3, 0ULL);

    EXPECT_TRUE(DramFrameScreener<>::screenFrame(nullptr, EdacBootScreen::Off));
    EXPECT_FALSE(DramFrameScreener<>::screenFrame(nullptr, EdacBootScreen::Quick));
    EXPECT_TRUE(DramFrameScreener<>::screenFrame(backend.physToVirt(p1), EdacBootScreen::Quick));
    EXPECT_TRUE(DramFrameScreener<>::screenFrame(backend.physToVirt(p1), EdacBootScreen::MarchClflush));

    EdacStepWindow win {};
    EXPECT_FALSE(win.isStepping());
    EXPECT_TRUE(win.beginOrExtend(0U, 0x1000ULL));
    EXPECT_TRUE(win.beginOrExtend(0U, 0x1000ULL));
    EXPECT_TRUE(win.beginOrExtend(1U, 0x2000ULL));
    EXPECT_TRUE(win.beginOrExtend(2U, 0x3000ULL));
    EXPECT_TRUE(win.beginOrExtend(3U, 0x4000ULL));
    EXPECT_TRUE(win.beginOrExtend(4U, 0x5000ULL));
    EXPECT_TRUE(win.beginOrExtend(5U, 0x6000ULL));
    EXPECT_TRUE(win.beginOrExtend(6U, 0x7000ULL));
    EXPECT_TRUE(win.beginOrExtend(7U, 0x8000ULL));
    EXPECT_FALSE(win.beginOrExtend(8U, 0x9000ULL));
    EXPECT_EQ(win.slotAt(2U), 2U);
    EXPECT_EQ(win.virtAt(2U), 0x3000ULL);
    EXPECT_EQ(win.slotAt(9U), 0U);
    EXPECT_EQ(win.virtAt(9U), 0ULL);
    win.reset();
    EXPECT_FALSE(win.isStepping());

    EdacPageTracker<4U> tracker {};
    EXPECT_EQ(tracker.findSlot(0ULL, 0x1000ULL), -1);
    size_t cursor = 0U;
    EXPECT_EQ(tracker.nextScrubSlot(cursor), -1);

    const uint64_t orig = victorios::mm::kFlagPresent | victorios::mm::kFlagUser | victorios::mm::kFlagWritable;
    const EdacDomainPolicy offPol { EdacCodec::Off, EdacEnforce::ScrubRo, EdacUePolicy::SigBus, 1U, true };
    EXPECT_EQ(tracker.registerPage(
                  EdacPageRegSpec { 0x1000ULL, 0x2000ULL, p1, orig, offPol, EdacDomain::Userspace, false }, backend),
        -1);

    const EdacDomainPolicy secPol { EdacCodec::SecDed64, EdacEnforce::ColdSeal, EdacUePolicy::SigBus, 1U, true };
    const int32_t s0 = tracker.registerPage(
        EdacPageRegSpec { 0x1000ULL, 0x2000ULL, p1, orig, secPol, EdacDomain::Servers, false }, backend);
    ASSERT_EQ(s0, 0);
    static_cast<uint8_t*>(backend.physToVirt(p1))[0] ^= 0x01U;
    EXPECT_EQ(tracker.verifyAndHealSlot(0U, backend, true), EdacStatus::Corrected);
    EXPECT_TRUE(tracker.slotAt(0U)->migrationPending);
    EXPECT_TRUE(tracker.completeMigration(0U, p2));
    EXPECT_FALSE(tracker.completeMigration(9U, p2));
    EXPECT_TRUE(tracker.reencodeSlot(0U, backend));
    EXPECT_FALSE(tracker.reencodeSlot(9U, backend));

    const EdacDomainPolicy repPol { EdacCodec::ReplicaCrc, EdacEnforce::ColdSeal, EdacUePolicy::SigBus, 1U, true };
    const int32_t s1 = tracker.registerPage(
        EdacPageRegSpec { 0x1000ULL, 0x3000ULL, p2, orig, repPol, EdacDomain::Servers, false }, backend);
    ASSERT_EQ(s1, 1);
    static_cast<uint8_t*>(backend.physToVirt(p2))[10] ^= 0xFFU;
    EXPECT_EQ(tracker.verifyAndHealSlot(1U, backend, true), EdacStatus::Corrected);
    EXPECT_TRUE(tracker.completeReplicaMigration(1U, p3, backend));
    EXPECT_EQ(tracker.verifyAndHealSlot(1U, backend, true), EdacStatus::Clean);
    static_cast<uint8_t*>(backend.physToVirt(tracker.slotAt(1U)->replicaPhys))[10] ^= 0xFFU;
    EXPECT_EQ(tracker.verifyAndHealSlot(1U, backend, true), EdacStatus::Corrected);
    static_cast<uint8_t*>(backend.physToVirt(p2))[10] ^= 0xFFU;
    static_cast<uint8_t*>(backend.physToVirt(tracker.slotAt(1U)->replicaPhys))[10] ^= 0xFFU;
    EXPECT_EQ(tracker.verifyAndHealSlot(1U, backend, true), EdacStatus::Uncorrectable);

    const EdacDomainPolicy crcPol { EdacCodec::Crc32c, EdacEnforce::ScrubRo, EdacUePolicy::SigBus, 1U, true };
    const int32_t s2 = tracker.registerPage(
        EdacPageRegSpec { 0x1000ULL, 0x4000ULL, p1, orig, crcPol, EdacDomain::Userspace, true }, backend);
    ASSERT_EQ(s2, 2);
    static_cast<uint8_t*>(backend.physToVirt(p1))[0] ^= 0x02U;
    EXPECT_EQ(tracker.verifyAndHealSlot(2U, backend, false), EdacStatus::Uncorrectable);
    EXPECT_EQ(tracker.nextScrubSlot(cursor), 0);
    tracker.recordBootScreenResult(true);
    tracker.recordBootScreenResult(false);
    tracker.recordStrictTrapStep();
    const victorios::abi::EdacTelemetry tel = tracker.telemetry(3ULL, 0x42ULL);
    EXPECT_EQ(tel.quarantinedFrames, 3ULL);
    EXPECT_EQ(tel.bootScreenedFrames, 2ULL);
    EXPECT_EQ(tel.bootBadFrames, 1ULL);
    EXPECT_EQ(tel.strictTrapSteps, 1ULL);

    int32_t pid = 0;
    EXPECT_EQ(victorios::sys::ProcFs::parsePath("/proc/edac", pid), victorios::sys::ProcPathKind::Edac);
    char buf[512] {};
    const size_t n = victorios::sys::ProcFs::formatEdacInfo(tel, buf, sizeof(buf));
    EXPECT_GT(n, 0U);
    EXPECT_NE(std::string(buf, n).find("QuarantinedFrames:  3\n"), std::string::npos);

    EXPECT_TRUE(tracker.unregisterPage(0x1000ULL, 0x2000ULL, backend));
    EXPECT_FALSE(tracker.unregisterPage(0x1000ULL, 0x2000ULL, backend));
    EXPECT_EQ(tracker.unregisterAddressSpace(0x1000ULL, backend), 2U);
}

TEST(EdacTest, SlicingCrc32cZeroSecDedAndPendingCount)
{
    const uint8_t vec[] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };
    EXPECT_EQ(Crc32c::compute(vec, 0U), 0U);
    EXPECT_EQ(Crc32c::compute(vec, 9U), 0xE3069283U);
    uint8_t data[64] {};
    for (size_t i = 0U; i < sizeof(data); ++i)
        data[i] = static_cast<uint8_t>(i * 13U + 7U);
    uint64_t words[8] {};
    __builtin_memcpy(words, data, sizeof(data));
    for (size_t len : { 1U, 3U, 4U, 7U, 8U, 9U, 64U }) {
        uint32_t ref = 0xFFFFFFFFU;
        for (size_t i = 0U; i < len; ++i)
            ref = Crc32c::stepByte(ref, data[i]);
        EXPECT_EQ(Crc32c::compute(data, len), ~ref);
    }
    EXPECT_EQ(Crc32c::computeWords(words, 8U), Crc32c::compute(data, sizeof(data)));

    uint64_t zWord = 0ULL;
    uint8_t zEcc   = SecDed64::encode(0ULL);
    EXPECT_EQ(zEcc, 0U);
    EXPECT_EQ(SecDed64::decode(zWord, zEcc), EdacStatus::Clean);
    zWord ^= 1ULL;
    EXPECT_EQ(SecDed64::decode(zWord, zEcc), EdacStatus::Corrected);
    EXPECT_EQ(zWord, 0ULL);

    HostEdacBackend backend {};
    const uint64_t p1 = backend.allocateZeroedFrame();
    const uint64_t p2 = backend.allocateZeroedFrame();
    ASSERT_NE(p1, 0ULL);
    ASSERT_NE(p2, 0ULL);
    EdacPageTracker<4U> tracker {};
    EXPECT_FALSE(tracker.hasPendingMigrations());
    const uint64_t orig = victorios::mm::kFlagPresent | victorios::mm::kFlagUser | victorios::mm::kFlagWritable;
    const EdacDomainPolicy secPol { EdacCodec::SecDed64, EdacEnforce::ColdSeal, EdacUePolicy::SigBus, 1U, true };
    ASSERT_EQ(tracker.registerPage(
                  EdacPageRegSpec { 0x1000ULL, 0x2000ULL, p1, orig, secPol, EdacDomain::Servers, false }, backend),
        0);
    static_cast<uint64_t*>(backend.physToVirt(p1))[0] ^= 1ULL;
    EXPECT_EQ(tracker.verifyAndHealSlot(0U, backend, false), EdacStatus::Corrected);
    EXPECT_TRUE(tracker.hasPendingMigrations());
    EXPECT_TRUE(tracker.completeMigration(0U, p2));
    EXPECT_FALSE(tracker.hasPendingMigrations());
    static_cast<uint64_t*>(backend.physToVirt(p2))[0] ^= 1ULL;
    EXPECT_EQ(tracker.verifyAndHealSlot(0U, backend, false), EdacStatus::Corrected);
    EXPECT_TRUE(tracker.hasPendingMigrations());
    EXPECT_TRUE(tracker.unregisterPage(0x1000ULL, 0x2000ULL, backend));
    EXPECT_FALSE(tracker.hasPendingMigrations());
}

TEST(EdacTest, ColdSealIdleStateMachineAndPendingQueue)
{
    using victorios::mm::ColdSealAction;
    using victorios::mm::computeUnsealedPteFlags;
    using victorios::mm::stepColdSealIdle;

    uint8_t strikes = 0U;
    EXPECT_EQ(stepColdSealIdle(true, strikes), ColdSealAction::ClearDirtyAndFlush);
    EXPECT_EQ(strikes, 1U);
    EXPECT_EQ(stepColdSealIdle(true, strikes), ColdSealAction::ClearDirtyAndFlush);
    EXPECT_EQ(strikes, 1U);
    EXPECT_EQ(stepColdSealIdle(false, strikes), ColdSealAction::ProtectFlushAndEncode);
    EXPECT_EQ(strikes, 0U);
    EXPECT_EQ(stepColdSealIdle(false, strikes), ColdSealAction::ClearDirtyAndFlush);
    EXPECT_EQ(strikes, 1U);

    const uint64_t dirtySealed = victorios::mm::kFlagPresent | victorios::mm::kFlagUser | victorios::mm::kFlagWritable
        | victorios::mm::kFlagDirty | victorios::mm::kFlagEdacSealed;
    const uint64_t opened = computeUnsealedPteFlags(dirtySealed);
    EXPECT_NE(opened & victorios::mm::kFlagPresent, 0ULL);
    EXPECT_EQ(opened & victorios::mm::kFlagEdacSealed, 0ULL);
    EXPECT_EQ(opened & victorios::mm::kFlagDirty, 0ULL);

    HostEdacBackend backend {};
    const uint64_t p1 = backend.allocateZeroedFrame();
    const uint64_t p2 = backend.allocateZeroedFrame();
    const uint64_t p3 = backend.allocateZeroedFrame();
    ASSERT_NE(p1, 0ULL);
    ASSERT_NE(p2, 0ULL);
    ASSERT_NE(p3, 0ULL);
    EdacPageTracker<4U> tracker {};
    const uint64_t orig = victorios::mm::kFlagPresent | victorios::mm::kFlagUser | victorios::mm::kFlagWritable;
    const EdacDomainPolicy coldPol { EdacCodec::SecDed64, EdacEnforce::ColdSeal, EdacUePolicy::SigBus, 1U, true };
    const EdacDomainPolicy scrubPol { EdacCodec::Crc32c, EdacEnforce::ScrubRo, EdacUePolicy::SigBus, 1U, true };
    ASSERT_EQ(tracker.registerPage(
                  EdacPageRegSpec { 0x1000ULL, 0x2000ULL, p1, orig, coldPol, EdacDomain::Servers, false }, backend),
        0);
    ASSERT_EQ(tracker.registerPage(
                  EdacPageRegSpec { 0x1000ULL, 0x3000ULL, p2, orig, coldPol, EdacDomain::Servers, true }, backend),
        1);
    ASSERT_EQ(tracker.registerPage(
                  EdacPageRegSpec { 0x1000ULL, 0x4000ULL, p3, orig, scrubPol, EdacDomain::Userspace, false }, backend),
        2);

    EXPECT_FALSE(tracker.hasPendingColdReseals());
    EXPECT_FALSE(tracker.markColdResealPending(99U));
    EXPECT_FALSE(tracker.markColdResealPending(1U));
    EXPECT_FALSE(tracker.markColdResealPending(2U));
    EXPECT_TRUE(tracker.markColdResealPending(0U));
    EXPECT_TRUE(tracker.markColdResealPending(0U));
    EXPECT_TRUE(tracker.hasPendingColdReseals());
    tracker.slotMutAt(0U)->sealed = true;
    EXPECT_FALSE(tracker.markColdResealPending(0U));
    tracker.slotMutAt(0U)->sealed    = false;
    tracker.slotMutAt(0U)->resealing = true;
    EXPECT_FALSE(tracker.markColdResealPending(0U));
    tracker.resetColdSealIdle(0U);
    EXPECT_FALSE(tracker.hasPendingColdReseals());
    EXPECT_FALSE(tracker.slotAt(0U)->resealing);
    EXPECT_EQ(tracker.slotAt(0U)->coldIdleStrikes, 0U);
    EXPECT_TRUE(tracker.markColdResealPending(0U));
    EXPECT_TRUE(tracker.clearColdResealPending(0U));
    EXPECT_FALSE(tracker.hasPendingColdReseals());
    EXPECT_TRUE(tracker.markColdResealPending(0U));
    EXPECT_TRUE(tracker.unregisterPage(0x1000ULL, 0x2000ULL, backend));
    EXPECT_FALSE(tracker.hasPendingColdReseals());
}

struct HostCowBackend {
    static constexpr size_t kMaxFrames = 32U;
    alignas(16) uint8_t frames[kMaxFrames][victorios::mm::kPageSize4K] {};
    uint16_t refs[kMaxFrames] {};

    uint64_t allocateZeroedFrame() noexcept
    {
        for (size_t i = 1U; i < kMaxFrames; ++i) {
            if (refs[i] == 0U) {
                for (size_t b = 0U; b < victorios::mm::kPageSize4K; ++b) {
                    frames[i][b] = 0U;
                }
                refs[i] = 1U;
                return static_cast<uint64_t>(i) * victorios::mm::kPageSize4K;
            }
        }
        return 0ULL;
    }

    bool retainFrame(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / victorios::mm::kPageSize4K);
        if ((idx == 0U) || (idx >= kMaxFrames) || (refs[idx] == 0U)) {
            return false;
        }
        ++refs[idx];
        return true;
    }

    uint16_t frameRefCount(uint64_t phys) const noexcept
    {
        const size_t idx = static_cast<size_t>(phys / victorios::mm::kPageSize4K);
        return ((idx > 0U) && (idx < kMaxFrames)) ? refs[idx] : 0U;
    }

    bool freeFrame(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / victorios::mm::kPageSize4K);
        if ((idx == 0U) || (idx >= kMaxFrames) || (refs[idx] == 0U)) {
            return false;
        }
        --refs[idx];
        return true;
    }

    void* physToVirt(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / victorios::mm::kPageSize4K);
        return (idx < kMaxFrames) ? frames[idx] : nullptr;
    }
};

TEST(EdacTest, ForkCloneStripsEdacSealedFlag)
{
    HostCowBackend backend {};
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    const uint64_t parentPml4 = backend.allocateZeroedFrame();
    const uint64_t roPhys     = backend.allocateZeroedFrame();
    const uint64_t rwPhys     = backend.allocateZeroedFrame();
    ASSERT_NE(kernelPml4, 0ULL);
    ASSERT_NE(parentPml4, 0ULL);
    ASSERT_NE(roPhys, 0ULL);
    ASSERT_NE(rwPhys, 0ULL);

    victorios::mm::PageTableMapper<HostCowBackend> mapper(backend);
    constexpr uint64_t kRoVirt = 0x400000ULL;
    constexpr uint64_t kRwVirt = 0x401000ULL;
    constexpr uint64_t kRoFlags
        = victorios::mm::kFlagUser | victorios::mm::kFlagNoExecute | victorios::mm::kFlagEdacSealed;
    constexpr uint64_t kRwFlags
        = victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute;
    ASSERT_TRUE(mapper.mapPage4K(parentPml4, kRoVirt, roPhys, kRoFlags));
    ASSERT_TRUE(mapper.mapPage4K(parentPml4, kRwVirt, rwPhys, kRwFlags));

    victorios::mm::UserAddressSpace<HostCowBackend> space(backend);
    const uint64_t childPml4 = space.cloneUserSpaceCow(parentPml4, kernelPml4, 0ULL);
    ASSERT_NE(childPml4, 0ULL);

    uint64_t pPhys  = 0ULL;
    uint64_t pFlags = 0ULL;
    uint64_t cPhys  = 0ULL;
    uint64_t cFlags = 0ULL;
    ASSERT_TRUE(mapper.peekLeaf4K(parentPml4, kRoVirt, pPhys, pFlags));
    ASSERT_TRUE(mapper.peekLeaf4K(childPml4, kRoVirt, cPhys, cFlags));
    EXPECT_EQ(pPhys, roPhys);
    EXPECT_EQ(cPhys, roPhys);
    EXPECT_NE(pFlags & victorios::mm::kFlagEdacSealed, 0ULL);
    EXPECT_NE(cFlags & victorios::mm::kFlagPresent, 0ULL);
    EXPECT_EQ(cFlags & victorios::mm::kFlagEdacSealed, 0ULL);

    ASSERT_TRUE(mapper.peekLeaf4K(parentPml4, kRwVirt, pPhys, pFlags));
    ASSERT_TRUE(mapper.peekLeaf4K(childPml4, kRwVirt, cPhys, cFlags));
    EXPECT_NE(pFlags & victorios::mm::kFlagCow, 0ULL);
    EXPECT_EQ(pFlags & victorios::mm::kFlagWritable, 0ULL);
    EXPECT_NE(cFlags & victorios::mm::kFlagCow, 0ULL);
    EXPECT_EQ(cFlags & victorios::mm::kFlagWritable, 0ULL);
}

TEST(EdacTest, StepWindowPreservesUserTfAndMigrationChecksIdentity)
{
    victorios::mm::EdacStepWindow win {};
    EXPECT_TRUE(win.beginOrExtend(1U, 0x400000ULL, true));
    EXPECT_TRUE(win.userHadTf());
    for (uint32_t i = 2U; i <= victorios::mm::EdacStepWindow::kMaxStepPages; ++i) {
        EXPECT_TRUE(win.beginOrExtend(i, 0x400000ULL + (static_cast<uint64_t>(i) * 4096ULL), false));
    }
    EXPECT_EQ(win.count(), 8U);
    EXPECT_TRUE(win.userHadTf());
    EXPECT_FALSE(win.beginOrExtend(99U, 0x500000ULL, false));
    win.reset();
    EXPECT_FALSE(win.isStepping());
    EXPECT_FALSE(win.userHadTf());

    HostEdacBackend backend {};
    const uint64_t p1 = backend.allocateZeroedFrame();
    const uint64_t p2 = backend.allocateZeroedFrame();
    ASSERT_NE(p1, 0ULL);
    ASSERT_NE(p2, 0ULL);
    EdacPageTracker<4U, victorios::mm::NullCacheFlushPolicy, 4U> tracker {};
    const EdacDomainPolicy pol { EdacCodec::ReplicaCrc, EdacEnforce::ColdSeal, EdacUePolicy::SigBus, 1U, true };
    constexpr uint64_t kOrig = victorios::mm::kFlagPresent | victorios::mm::kFlagUser | victorios::mm::kFlagWritable;
    ASSERT_EQ(tracker.registerPage(
                  EdacPageRegSpec { 0x1000ULL, 0x2000ULL, p1, kOrig, pol, EdacDomain::Servers, false }, backend),
        0);
    EXPECT_FALSE(tracker.completeMigrationChecked(0U, 0x9999ULL, 0x2000ULL, p1, p2));
    EXPECT_FALSE(tracker.completeMigrationChecked(0U, 0x1000ULL, 0x3000ULL, p1, p2));
    EXPECT_FALSE(tracker.completeMigrationChecked(0U, 0x1000ULL, 0x2000ULL, p2, p2));
    EXPECT_TRUE(tracker.completeMigrationChecked(0U, 0x1000ULL, 0x2000ULL, p1, p2));
    EXPECT_EQ(tracker.slotAt(0U)->physAddr, p2);
}

} // namespace
