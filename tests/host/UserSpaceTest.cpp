#include "victorios/mm/UserSpace.hpp"
#include "victorios/elf/UserElfLoader.hpp"
#include "victorios/mm/SharedRegion.hpp"

#include <array>
#include <cstring>
#include <gtest/gtest.h>
#include <vector>

namespace {

using namespace victorios::mm;
using victorios::elf::Elf64Header;
using victorios::elf::Elf64ProgramHeader;
using victorios::elf::kElfClass64;
using victorios::elf::kElfDataLittleEndian;
using victorios::elf::kElfMachineX86_64;
using victorios::elf::kElfMagic0;
using victorios::elf::kElfMagic1;
using victorios::elf::kElfMagic2;
using victorios::elf::kElfMagic3;
using victorios::elf::kProgramTypeLoad;
using victorios::elf::kSegmentFlagExec;
using victorios::elf::kSegmentFlagRead;
using victorios::elf::kSegmentFlagWrite;

struct MockUserPageBackend {
    static constexpr size_t kMaxFrames = 64U;
    std::vector<std::array<uint8_t, kPageSize4K>> frames { kMaxFrames };
    std::vector<bool> used { std::vector<bool>(kMaxFrames, false) };
    size_t nextIndex { 1U };
    size_t allocLimit { kMaxFrames };
    size_t liveFrames { 0U };

    uint64_t allocateZeroedFrame() noexcept
    {
        for (size_t i = 1U; i < allocLimit; ++i) {
            if (!used[i]) {
                frames[i].fill(0U);
                used[i] = true;
                ++liveFrames;
                if (i >= nextIndex)
                    nextIndex = i + 1U;
                return static_cast<uint64_t>(i) * kPageSize4K;
            }
        }
        return 0ULL;
    }

    bool freeFrame(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / kPageSize4K);
        if (idx == 0U || idx >= frames.size() || !used[idx])
            return false;
        used[idx] = false;
        --liveFrames;
        return true;
    }

    void* physToVirt(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / kPageSize4K);
        if (idx >= frames.size())
            return nullptr;
        return frames[idx].data();
    }
};

static_assert(PageFrameBackend<MockUserPageBackend>);

} // namespace

TEST(UserSpaceTest, ClonesUpperHalfAndMapsUserCodeAndGuardedStack)
{
    MockUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    auto* kernelRoot          = static_cast<uint64_t*>(backend.physToVirt(kernelPml4));
    kernelRoot[0]             = 0x100000ULL | kFlagPresent;
    kernelRoot[511]           = 0x200000ULL | kFlagPresent | kFlagWritable;

    UserAddressSpace<MockUserPageBackend> space(backend);
    const uint64_t userPml4 = space.create(kernelPml4);
    ASSERT_NE(userPml4, 0ULL);

    const auto* userRoot = static_cast<const uint64_t*>(backend.physToVirt(userPml4));
    EXPECT_EQ(userRoot[0], 0ULL);
    EXPECT_EQ(userRoot[511], kernelRoot[511]);

    const uint8_t codeBytes[] = { 0x48U, 0x31U, 0xC0U, 0x0FU, 0x05U };
    ASSERT_TRUE(space.mapUserCode(userPml4, kUserCodeBase, codeBytes));
    ASSERT_TRUE(space.mapUserStack(userPml4, kUserStackTop, 2U));

    PageTableMapper<MockUserPageBackend> mapper(backend);
    uint64_t phys  = 0ULL;
    uint64_t flags = 0ULL;
    ASSERT_TRUE(mapper.translate(userPml4, kUserCodeBase, phys, flags));
    EXPECT_NE(flags & kFlagPresent, 0ULL);
    EXPECT_NE(flags & kFlagUser, 0ULL);
    EXPECT_EQ(flags & kFlagWritable, 0ULL);
    EXPECT_EQ(flags & kFlagNoExecute, 0ULL);

    const auto* mappedCode = static_cast<const uint8_t*>(backend.physToVirt(phys));
    EXPECT_EQ(mappedCode[0], 0x48U);
    EXPECT_EQ(mappedCode[4], 0x05U);

    ASSERT_TRUE(mapper.translate(userPml4, kUserStackTop - kPageSize4K, phys, flags));
    EXPECT_NE(flags & kFlagPresent, 0ULL);
    EXPECT_NE(flags & kFlagWritable, 0ULL);
    EXPECT_NE(flags & kFlagUser, 0ULL);
    EXPECT_NE(flags & kFlagNoExecute, 0ULL);

    // Guard page immediately below the mapped 2-page stack must remain unmapped.
    EXPECT_FALSE(mapper.translate(userPml4, kUserStackTop - (3U * kPageSize4K), phys, flags));
}

TEST(UserSpaceTest, RejectsInvalidInputsAndAllocationExhaustion)
{
    MockUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    UserAddressSpace<MockUserPageBackend> space(backend);
    const uint64_t userPml4 = space.create(kernelPml4);
    ASSERT_NE(userPml4, 0ULL);

    const uint8_t codeBytes[] = { 0x90U };
    EXPECT_EQ(space.create(0ULL), 0ULL);
    EXPECT_FALSE(space.mapUserCode(0ULL, kUserCodeBase, codeBytes));
    EXPECT_FALSE(space.mapUserCode(userPml4, kUserCodeBase, {}));
    EXPECT_FALSE(space.mapUserCode(userPml4, kUserCodeBase + 1ULL, codeBytes));
    EXPECT_FALSE(space.mapUserCode(userPml4, kUserCanonicalLimit, codeBytes));

    EXPECT_FALSE(space.mapUserStack(0ULL, kUserStackTop, 1U));
    EXPECT_FALSE(space.mapUserStack(userPml4, kUserStackTop, 0U));
    EXPECT_FALSE(space.mapUserStack(userPml4, kUserStackTop + 1ULL, 1U));
    EXPECT_FALSE(space.mapUserStack(userPml4, kUserCanonicalLimit + kPageSize4K, 1U));
    EXPECT_FALSE(space.mapUserStack(userPml4, kPageSize4K, 1U));

    backend.allocLimit = backend.nextIndex;
    EXPECT_EQ(space.create(kernelPml4), 0ULL);
    EXPECT_FALSE(space.mapUserCode(userPml4, kUserCodeBase, codeBytes));
    EXPECT_FALSE(space.mapUserStack(userPml4, kUserStackTop, 1U));
}

namespace {

std::vector<uint8_t> buildSyntheticElf(
    uint64_t entry, uint64_t codeVaddr, uint32_t codeFlags, uint64_t dataVaddr, uint32_t dataFlags)
{
    std::vector<uint8_t> image(256U, 0U);

    Elf64Header hdr {};
    hdr.ident[0]  = kElfMagic0;
    hdr.ident[1]  = kElfMagic1;
    hdr.ident[2]  = kElfMagic2;
    hdr.ident[3]  = kElfMagic3;
    hdr.ident[4]  = kElfClass64;
    hdr.ident[5]  = kElfDataLittleEndian;
    hdr.ident[6]  = 1U;
    hdr.type      = 2U;
    hdr.machine   = kElfMachineX86_64;
    hdr.version   = 1U;
    hdr.entry     = entry;
    hdr.phoff     = sizeof(Elf64Header);
    hdr.ehsize    = sizeof(Elf64Header);
    hdr.phentsize = sizeof(Elf64ProgramHeader);
    hdr.phnum     = 2U;

    const size_t codeOffset = sizeof(Elf64Header) + (2U * sizeof(Elf64ProgramHeader));
    const size_t dataOffset = codeOffset + 8U;
    image[codeOffset + 0U]  = 0x48U;
    image[codeOffset + 1U]  = 0xC7U;
    image[dataOffset + 0U]  = 0xAAU;
    image[dataOffset + 1U]  = 0x55U;

    Elf64ProgramHeader phCode {};
    phCode.type   = kProgramTypeLoad;
    phCode.flags  = codeFlags;
    phCode.offset = codeOffset;
    phCode.vaddr  = codeVaddr;
    phCode.paddr  = codeVaddr;
    phCode.filesz = 2U;
    phCode.memsz  = 2U;
    phCode.align  = kPageSize4K;

    Elf64ProgramHeader phData {};
    phData.type   = kProgramTypeLoad;
    phData.flags  = dataFlags;
    phData.offset = dataOffset;
    phData.vaddr  = dataVaddr;
    phData.paddr  = dataVaddr;
    phData.filesz = 2U;
    phData.memsz  = 128U; // Exercises zeroed BSS tail.
    phData.align  = kPageSize4K;

    std::memcpy(image.data(), &hdr, sizeof(hdr));
    std::memcpy(image.data() + sizeof(hdr), &phCode, sizeof(phCode));
    std::memcpy(image.data() + sizeof(hdr) + sizeof(phCode), &phData, sizeof(phData));
    return image;
}

} // namespace

TEST(UserSpaceTest, LoadsValidElf64SegmentsWithWxEnforcementAndRejectsInvalidImages)
{
    MockUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    UserAddressSpace<MockUserPageBackend> space(backend);
    const uint64_t userPml4 = space.create(kernelPml4);
    ASSERT_NE(userPml4, 0ULL);

    const auto elf = buildSyntheticElf(0x400000ULL, 0x400000ULL, kSegmentFlagRead | kSegmentFlagExec, 0x401000ULL,
        kSegmentFlagRead | kSegmentFlagWrite);
    uint64_t entry = 0ULL;
    victorios::elf::UserElfLoader<MockUserPageBackend> elfLoader(backend);
    ASSERT_TRUE(elfLoader.loadElf64(userPml4, elf, entry));
    EXPECT_EQ(entry, 0x400000ULL);

    PageTableMapper<MockUserPageBackend> mapper(backend);
    uint64_t phys  = 0ULL;
    uint64_t flags = 0ULL;
    ASSERT_TRUE(mapper.translate(userPml4, 0x400000ULL, phys, flags));
    EXPECT_NE(flags & kFlagUser, 0ULL);
    EXPECT_EQ(flags & kFlagWritable, 0ULL);
    EXPECT_EQ(flags & kFlagNoExecute, 0ULL);
    EXPECT_EQ(static_cast<const uint8_t*>(backend.physToVirt(phys))[0], 0x48U);

    ASSERT_TRUE(mapper.translate(userPml4, 0x401000ULL, phys, flags));
    EXPECT_NE(flags & kFlagUser, 0ULL);
    EXPECT_NE(flags & kFlagWritable, 0ULL);
    EXPECT_NE(flags & kFlagNoExecute, 0ULL);
    const auto* dataPage = static_cast<const uint8_t*>(backend.physToVirt(phys));
    EXPECT_EQ(dataPage[0], 0xAAU);
    EXPECT_EQ(dataPage[64], 0x00U);

    // Reject W^X executable+writable segment, kernel-half segment, bad ELF, and exhaustion.
    const auto wxElf = buildSyntheticElf(0x400000ULL, 0x400000ULL,
        kSegmentFlagRead | kSegmentFlagWrite | kSegmentFlagExec, 0x401000ULL, kSegmentFlagRead);
    EXPECT_FALSE(elfLoader.loadElf64(userPml4, wxElf, entry));

    const auto highElf
        = buildSyntheticElf(0x400000ULL, 0x400000ULL, kSegmentFlagExec, kUserCanonicalLimit, kSegmentFlagWrite);
    EXPECT_FALSE(elfLoader.loadElf64(userPml4, highElf, entry));

    const auto badEntryElf = buildSyntheticElf(0ULL, 0x400000ULL, kSegmentFlagExec, 0x401000ULL, kSegmentFlagWrite);
    EXPECT_FALSE(elfLoader.loadElf64(userPml4, badEntryElf, entry));

    EXPECT_FALSE(elfLoader.loadElf64(0ULL, elf, entry));
    EXPECT_FALSE(elfLoader.loadElf64(userPml4, {}, entry));

    backend.allocLimit = backend.nextIndex;
    EXPECT_FALSE(elfLoader.loadElf64(userPml4, elf, entry));
}

TEST(UserSpaceTest, MapsAndUnmapsSharedFramesWithWindowAndNxChecks)
{
    MockUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    const uint64_t sharedPhys = backend.allocateZeroedFrame();
    UserAddressSpace<MockUserPageBackend> space(backend);
    const uint64_t userPml4 = space.create(kernelPml4);
    ASSERT_NE(userPml4, 0ULL);

    ASSERT_TRUE(space.mapSharedFrame(userPml4, kUserIpcBufferBase, sharedPhys, true));
    PageTableMapper<MockUserPageBackend> mapper(backend);
    uint64_t phys  = 0ULL;
    uint64_t flags = 0ULL;
    ASSERT_TRUE(mapper.translate(userPml4, kUserIpcBufferBase, phys, flags));
    EXPECT_EQ(phys, sharedPhys);
    EXPECT_NE(flags & kFlagUser, 0ULL);
    EXPECT_NE(flags & kFlagWritable, 0ULL);
    EXPECT_NE(flags & kFlagNoExecute, 0ULL);

    ASSERT_TRUE(space.mapSharedFrame(userPml4, kUserIpcBufferBase + kPageSize4K, sharedPhys, false));
    ASSERT_TRUE(mapper.translate(userPml4, kUserIpcBufferBase + kPageSize4K, phys, flags));
    EXPECT_EQ(flags & kFlagWritable, 0ULL);
    EXPECT_NE(flags & kFlagNoExecute, 0ULL);

    EXPECT_TRUE(space.unmapSharedFrame(userPml4, kUserIpcBufferBase));
    EXPECT_FALSE(mapper.translate(userPml4, kUserIpcBufferBase, phys, flags));

    EXPECT_FALSE(space.mapSharedFrame(0ULL, kUserIpcBufferBase, sharedPhys, true));
    EXPECT_FALSE(space.mapSharedFrame(userPml4, kUserIpcBufferBase, 0ULL, true));
    EXPECT_FALSE(space.mapSharedFrame(userPml4, kUserIpcBufferBase + 1ULL, sharedPhys, true));
    EXPECT_FALSE(space.mapSharedFrame(userPml4, kUserIpcBufferBase, sharedPhys + 1ULL, true));
    EXPECT_FALSE(space.mapSharedFrame(userPml4, kUserCodeBase, sharedPhys, true));
    EXPECT_FALSE(space.mapSharedFrame(userPml4, kUserIpcBufferLimit, sharedPhys, true));

    EXPECT_FALSE(space.unmapSharedFrame(0ULL, kUserIpcBufferBase));
    EXPECT_FALSE(space.unmapSharedFrame(userPml4, kUserIpcBufferBase + 1ULL));
    EXPECT_FALSE(space.unmapSharedFrame(userPml4, kUserCodeBase));
    EXPECT_FALSE(space.unmapSharedFrame(userPml4, kUserIpcBufferLimit));
}

TEST(UserSpaceTest, MapsMultiPageRegionsAnonymousMmapAndClonesUserSpace)
{
    MockUserPageBackend backend;
    backend.frames.resize(128U);
    backend.used.assign(128U, false);
    backend.allocLimit        = 128U;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    auto* kRoot               = static_cast<uint64_t*>(backend.physToVirt(kernelPml4));
    kRoot[511]                = 0x300000ULL | kFlagPresent | kFlagWritable;

    UserAddressSpace<MockUserPageBackend> space(backend);
    const uint64_t parentPml4 = space.create(kernelPml4);
    ASSERT_NE(parentPml4, 0ULL);

    const uint64_t sharedPhys  = backend.allocateZeroedFrame();
    const uint64_t sharedPhys2 = backend.allocateZeroedFrame();
    ASSERT_EQ(sharedPhys2, sharedPhys + kPageSize4K);
    ASSERT_TRUE(space.mapSharedRegion(parentPml4, SharedRegionSpec { kUserIpcBufferBase, sharedPhys, 5000ULL, true }));
    ASSERT_TRUE(space.mapSharedRegion(
        parentPml4, SharedRegionSpec { kUserIpcBufferBase + 0x10000ULL, sharedPhys, kPageSize4K, true, true }));
    EXPECT_FALSE(space.mapSharedRegion(parentPml4, SharedRegionSpec { kUserCodeBase, sharedPhys, 4096ULL, true }));
    EXPECT_FALSE(space.mapSharedRegion(parentPml4, SharedRegionSpec { kUserIpcBufferBase, 0ULL, 4096ULL, true }));
    EXPECT_FALSE(
        space.mapSharedRegion(parentPml4, SharedRegionSpec { kUserIpcBufferBase + 1ULL, sharedPhys, 4096ULL, true }));

    ASSERT_TRUE(space.mapAnonymousRegion(parentPml4, AnonymousRegionSpec { kUserMmapBase, 8192ULL, true, false }));
    EXPECT_FALSE(space.mapAnonymousRegion(parentPml4, AnonymousRegionSpec { kUserMmapBase, 4096ULL, true, true }));
    EXPECT_FALSE(space.mapAnonymousRegion(parentPml4, AnonymousRegionSpec { kUserCodeBase, 4096ULL, true, false }));
    EXPECT_FALSE(
        space.mapAnonymousRegion(parentPml4, AnonymousRegionSpec { kUserMmapBase + 1ULL, 4096ULL, true, false }));

    PageTableMapper<MockUserPageBackend> mapper(backend);
    uint64_t mmioPhys  = 0ULL;
    uint64_t mmioFlags = 0ULL;
    ASSERT_TRUE(mapper.translate(parentPml4, kUserIpcBufferBase + 0x10000ULL, mmioPhys, mmioFlags));
    EXPECT_NE(mmioFlags & kFlagCacheDisable, 0ULL);
    EXPECT_NE(mmioFlags & kFlagWriteThrough, 0ULL);
    uint64_t anonPhys  = 0ULL;
    uint64_t anonFlags = 0ULL;
    ASSERT_TRUE(mapper.translate(parentPml4, kUserMmapBase, anonPhys, anonFlags));
    auto* anonPtr = static_cast<uint8_t*>(backend.physToVirt(anonPhys));
    anonPtr[0]    = 0x42U;
    anonPtr[7]    = 0x99U;

    const uint64_t childPml4 = space.cloneUserSpace(parentPml4, kernelPml4, kUserIpcBufferBase);
    ASSERT_NE(childPml4, 0ULL);

    uint64_t childPhys  = 0ULL;
    uint64_t childFlags = 0ULL;
    EXPECT_FALSE(mapper.translate(childPml4, kUserIpcBufferBase, childPhys, childFlags));
    ASSERT_TRUE(mapper.translate(childPml4, kUserMmapBase, childPhys, childFlags));
    EXPECT_NE(childPhys, anonPhys);
    const auto* childPtr = static_cast<const uint8_t*>(backend.physToVirt(childPhys));
    EXPECT_EQ(childPtr[0], 0x42U);
    EXPECT_EQ(childPtr[7], 0x99U);

    EXPECT_TRUE(space.unmapAnonymousRegion(parentPml4, kUserMmapBase, 8192ULL));
    EXPECT_FALSE(space.unmapAnonymousRegion(parentPml4, kUserCodeBase, 4096ULL));
    EXPECT_FALSE(space.unmapAnonymousRegion(parentPml4, kUserMmapBase, 8192ULL));
    EXPECT_EQ(space.cloneUserSpace(0ULL, kernelPml4, 0ULL), 0ULL);

    EXPECT_TRUE(space.destroyUserSpace(childPml4));
    EXPECT_TRUE(space.destroyUserSpace(parentPml4));
    EXPECT_TRUE(backend.freeFrame(sharedPhys));
    EXPECT_TRUE(backend.freeFrame(sharedPhys2));
    EXPECT_TRUE(backend.freeFrame(kernelPml4));
    EXPECT_EQ(backend.liveFrames, 0U);
    EXPECT_FALSE(space.destroyUserSpace(0ULL));
}

namespace {

struct MockCowUserPageBackend {
    static constexpr size_t kMaxFrames = 128U;
    std::vector<std::array<uint8_t, kPageSize4K>> frames { kMaxFrames };
    std::vector<uint16_t> refs { std::vector<uint16_t>(kMaxFrames, 0U) };
    size_t allocLimit { kMaxFrames };
    size_t liveFrames { 0U };

    uint64_t allocateZeroedFrame() noexcept
    {
        for (size_t i = 1U; i < allocLimit; ++i) {
            if (refs[i] == 0U) {
                frames[i].fill(0U);
                refs[i] = 1U;
                ++liveFrames;
                return static_cast<uint64_t>(i) * kPageSize4K;
            }
        }
        return 0ULL;
    }

    bool retainFrame(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / kPageSize4K);
        if (idx == 0U || idx >= frames.size() || refs[idx] == 0U || refs[idx] == 0xFFFFU)
            return false;
        ++refs[idx];
        return true;
    }

    uint16_t frameRefCount(uint64_t phys) const noexcept
    {
        const size_t idx = static_cast<size_t>(phys / kPageSize4K);
        if (idx == 0U || idx >= frames.size())
            return 0U;
        return refs[idx];
    }

    bool freeFrame(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / kPageSize4K);
        if (idx == 0U || idx >= frames.size() || refs[idx] == 0U)
            return false;
        if (refs[idx] > 1U) {
            --refs[idx];
            return true;
        }
        refs[idx] = 0U;
        --liveFrames;
        return true;
    }

    void* physToVirt(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / kPageSize4K);
        if (idx >= frames.size())
            return nullptr;
        return frames[idx].data();
    }
};

static_assert(CowPageFrameBackend<MockCowUserPageBackend>);

} // namespace

TEST(UserSpaceTest, ClonesAndResolvesCopyOnWritePagesWithZeroLeaks)
{
    MockCowUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    auto* kRoot               = static_cast<uint64_t*>(backend.physToVirt(kernelPml4));
    kRoot[511]                = 0x300000ULL | kFlagPresent | kFlagWritable;

    UserAddressSpace<MockCowUserPageBackend> space(backend);
    const uint64_t parentPml4 = space.create(kernelPml4);
    ASSERT_NE(parentPml4, 0ULL);

    const uint8_t roCode[] = { 0x90U, 0xC3U };
    ASSERT_TRUE(space.mapUserCode(parentPml4, kUserCodeBase, roCode));
    ASSERT_TRUE(space.mapUserStack(parentPml4, kUserStackTop, 2U));
    ASSERT_TRUE(space.mapAnonymousRegion(parentPml4, AnonymousRegionSpec { kUserMmapBase, kPageSize4K, true, false }));
    const uint64_t sharedIpcPhys = backend.allocateZeroedFrame();
    ASSERT_TRUE(space.mapSharedFrame(parentPml4, kUserIpcBufferBase, sharedIpcPhys, true));

    PageTableMapper<MockCowUserPageBackend> mapper(backend);
    uint64_t mmapPhys  = 0ULL;
    uint64_t mmapFlags = 0ULL;
    ASSERT_TRUE(mapper.translate(parentPml4, kUserMmapBase, mmapPhys, mmapFlags));
    auto* mmapPtr = static_cast<uint8_t*>(backend.physToVirt(mmapPhys));
    mmapPtr[0]    = 0xAAU;
    mmapPtr[17]   = 0x55U;

    uint64_t codePhys  = 0ULL;
    uint64_t codeFlags = 0ULL;
    ASSERT_TRUE(mapper.translate(parentPml4, kUserCodeBase, codePhys, codeFlags));

    const uint64_t childPml4 = space.cloneUserSpaceCow(parentPml4, kernelPml4, kUserIpcBufferBase);
    ASSERT_NE(childPml4, 0ULL);

    // Code stays read-only non-CoW and shared; writable data/stack become read-only CoW and shared.
    uint64_t childCodePhys  = 0ULL;
    uint64_t childCodeFlags = 0ULL;
    ASSERT_TRUE(mapper.translate(childPml4, kUserCodeBase, childCodePhys, childCodeFlags));
    EXPECT_EQ(childCodePhys, codePhys);
    EXPECT_EQ(childCodeFlags & kFlagCow, 0ULL);
    EXPECT_EQ(backend.frameRefCount(codePhys), 2U);

    uint64_t childMmapPhys        = 0ULL;
    uint64_t childMmapFlags       = 0ULL;
    uint64_t parentMmapPhysAfter  = 0ULL;
    uint64_t parentMmapFlagsAfter = 0ULL;
    ASSERT_TRUE(mapper.translate(childPml4, kUserMmapBase, childMmapPhys, childMmapFlags));
    ASSERT_TRUE(mapper.translate(parentPml4, kUserMmapBase, parentMmapPhysAfter, parentMmapFlagsAfter));
    EXPECT_EQ(childMmapPhys, mmapPhys);
    EXPECT_EQ(parentMmapPhysAfter, mmapPhys);
    EXPECT_NE(childMmapFlags & kFlagCow, 0ULL);
    EXPECT_EQ(childMmapFlags & kFlagWritable, 0ULL);
    EXPECT_NE(parentMmapFlagsAfter & kFlagCow, 0ULL);
    EXPECT_EQ(parentMmapFlagsAfter & kFlagWritable, 0ULL);
    EXPECT_EQ(backend.frameRefCount(mmapPhys), 2U);

    // Clone child again to verify 3-way refcounting.
    const uint64_t grandChildPml4 = space.cloneUserSpaceCow(childPml4, kernelPml4, kUserIpcBufferBase);
    ASSERT_NE(grandChildPml4, 0ULL);
    EXPECT_EQ(backend.frameRefCount(mmapPhys), 3U);

    // Writing to child splits a private copy while keeping parent + grandchild on original refCount == 2.
    ASSERT_TRUE(space.resolveCowFault(childPml4, kUserMmapBase + 17ULL));
    uint64_t splitPhys  = 0ULL;
    uint64_t splitFlags = 0ULL;
    ASSERT_TRUE(mapper.translate(childPml4, kUserMmapBase, splitPhys, splitFlags));
    EXPECT_NE(splitPhys, mmapPhys);
    EXPECT_NE(splitFlags & kFlagWritable, 0ULL);
    EXPECT_EQ(splitFlags & kFlagCow, 0ULL);
    EXPECT_EQ(backend.frameRefCount(splitPhys), 1U);
    EXPECT_EQ(backend.frameRefCount(mmapPhys), 2U);

    auto* splitPtr = static_cast<uint8_t*>(backend.physToVirt(splitPhys));
    EXPECT_EQ(splitPtr[0], 0xAAU);
    EXPECT_EQ(splitPtr[17], 0x55U);
    splitPtr[17] = 0x77U;
    EXPECT_EQ(mmapPtr[17], 0x55U);

    // Destroy child & grandchild first: parent now holds the last reference (refCount == 1) and upgrades in place.
    EXPECT_TRUE(space.destroyUserSpace(childPml4));
    EXPECT_TRUE(space.destroyUserSpace(grandChildPml4));
    EXPECT_EQ(backend.frameRefCount(mmapPhys), 1U);

    const size_t liveBeforeInPlace = backend.liveFrames;
    ASSERT_TRUE(space.resolveCowFault(parentPml4, kUserMmapBase));
    EXPECT_EQ(backend.liveFrames, liveBeforeInPlace);
    ASSERT_TRUE(mapper.translate(parentPml4, kUserMmapBase, parentMmapPhysAfter, parentMmapFlagsAfter));
    EXPECT_EQ(parentMmapPhysAfter, mmapPhys);
    EXPECT_NE(parentMmapFlagsAfter & kFlagWritable, 0ULL);
    EXPECT_EQ(parentMmapFlagsAfter & kFlagCow, 0ULL);

    // Genuine read-only fault on .text or unmapped/kernel address returns false.
    EXPECT_FALSE(space.resolveCowFault(parentPml4, kUserCodeBase));
    EXPECT_FALSE(space.resolveCowFault(parentPml4, kUserCanonicalLimit));
    EXPECT_FALSE(space.resolveCowFault(parentPml4, 0x1000ULL));
    EXPECT_FALSE(space.resolveCowFault(0ULL, kUserMmapBase));
    EXPECT_EQ(space.cloneUserSpaceCow(0ULL, kernelPml4, 0ULL), 0ULL);

    // Out-of-memory during resolveCowFault preserves CoW mapping when refCount == 2.
    const uint64_t oomChild = space.cloneUserSpaceCow(parentPml4, kernelPml4, kUserIpcBufferBase);
    ASSERT_NE(oomChild, 0ULL);
    const size_t savedLimit = backend.allocLimit;
    backend.allocLimit      = 1U;
    EXPECT_FALSE(space.resolveCowFault(oomChild, kUserMmapBase));
    backend.allocLimit = savedLimit;
    EXPECT_TRUE(space.destroyUserSpace(oomChild));

    EXPECT_TRUE(space.destroyUserSpace(parentPml4));
    EXPECT_TRUE(backend.freeFrame(sharedIpcPhys));
    EXPECT_TRUE(backend.freeFrame(kernelPml4));
    EXPECT_EQ(backend.liveFrames, 0U);
}

TEST(UserSpaceTest, ReleasesAllocatedFramesWhenMidOperationMappingExhaustsPool)
{
    MockUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    ASSERT_NE(kernelPml4, 0ULL);

    UserAddressSpace<MockUserPageBackend> space(backend);
    const uint64_t userPml4 = space.create(kernelPml4);
    ASSERT_NE(userPml4, 0ULL);

    // Trigger exhaustion after allocating the code/stack frame but before page-table child frames finish.
    const size_t baselineLive = backend.liveFrames;
    const uint8_t codeBytes[] = { 0x90U, 0xC3U };
    backend.allocLimit        = baselineLive + 2U;
    EXPECT_FALSE(space.mapUserCode(userPml4, kUserCodeBase, codeBytes));

    backend.allocLimit = baselineLive + 2U;
    EXPECT_FALSE(space.mapUserStack(userPml4, kUserStackTop, 2U));

    backend.allocLimit = baselineLive + 2U;
    EXPECT_FALSE(space.mapAnonymousRegion(userPml4, AnonymousRegionSpec { kUserMmapBase, kPageSize4K, true, false }));

    // Build a minimal valid ELF64 payload spanning 1 PT_LOAD page.
    std::vector<uint8_t> elfImage(sizeof(Elf64Header) + sizeof(Elf64ProgramHeader) + 64U, 0U);
    auto* eh      = reinterpret_cast<Elf64Header*>(elfImage.data());
    eh->ident[0]  = kElfMagic0;
    eh->ident[1]  = kElfMagic1;
    eh->ident[2]  = kElfMagic2;
    eh->ident[3]  = kElfMagic3;
    eh->ident[4]  = kElfClass64;
    eh->ident[5]  = kElfDataLittleEndian;
    eh->type      = 2U;
    eh->machine   = kElfMachineX86_64;
    eh->version   = 1U;
    eh->entry     = kUserCodeBase + 0x100000ULL;
    eh->phoff     = sizeof(Elf64Header);
    eh->ehsize    = sizeof(Elf64Header);
    eh->phentsize = sizeof(Elf64ProgramHeader);
    eh->phnum     = 1U;
    auto* ph      = reinterpret_cast<Elf64ProgramHeader*>(elfImage.data() + sizeof(Elf64Header));
    ph->type      = kProgramTypeLoad;
    ph->flags     = kSegmentFlagRead | kSegmentFlagExec;
    ph->offset    = sizeof(Elf64Header) + sizeof(Elf64ProgramHeader);
    ph->vaddr     = eh->entry;
    ph->filesz    = 64U;
    ph->memsz     = 64U;

    ElfLoadInfo info {};
    backend.allocLimit = backend.liveFrames + 2U;
    victorios::elf::UserElfLoader<MockUserPageBackend> elfLoader(backend);
    EXPECT_FALSE(elfLoader.loadElf64WithInfo(userPml4, victorios::types::Span<const uint8_t>(elfImage), info));

    backend.allocLimit = MockUserPageBackend::kMaxFrames;
    EXPECT_TRUE(space.destroyUserSpace(userPml4));
    EXPECT_TRUE(backend.freeFrame(kernelPml4));
    EXPECT_EQ(backend.liveFrames, 0U);
}

TEST(UserSpaceTest, RollsBackMultiPageMappingsOnMidLoopExhaustion)
{
    MockUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    ASSERT_NE(kernelPml4, 0ULL);
    UserAddressSpace<MockUserPageBackend> space(backend);
    const uint64_t userPml4 = space.create(kernelPml4);
    ASSERT_NE(userPml4, 0ULL);
    PageTableMapper<MockUserPageBackend> mapper(backend);

    // Pre-populate PT frames for code/stack/mmap so exhaustion hits on page 2 data frame, not PT allocation.
    std::vector<uint8_t> twoPageCode(2U * kPageSize4K, 0x90U);
    ASSERT_TRUE(space.mapUserCode(userPml4, kUserCodeBase, twoPageCode));
    uint64_t outPhys  = 0ULL;
    uint64_t outFlags = 0ULL;
    for (uint64_t off = 0ULL; off < 2U * kPageSize4K; off += kPageSize4K) {
        ASSERT_TRUE(mapper.clearLeaf4KAndGetPhys(userPml4, kUserCodeBase + off, outPhys, outFlags));
        ASSERT_TRUE(backend.freeFrame(outPhys));
    }
    const size_t codeBaseLive = backend.liveFrames;
    backend.allocLimit        = codeBaseLive + 1U;
    EXPECT_FALSE(space.mapUserCode(userPml4, kUserCodeBase, twoPageCode));
    EXPECT_EQ(backend.liveFrames, codeBaseLive);
    EXPECT_FALSE(mapper.translate(userPml4, kUserCodeBase, outPhys, outFlags));

    backend.allocLimit = MockUserPageBackend::kMaxFrames;
    ASSERT_TRUE(space.mapUserStack(userPml4, kUserStackTop, 2U));
    for (uint64_t off = 0ULL; off < 2U * kPageSize4K; off += kPageSize4K) {
        ASSERT_TRUE(mapper.clearLeaf4KAndGetPhys(userPml4, kUserStackTop - 2U * kPageSize4K + off, outPhys, outFlags));
        ASSERT_TRUE(backend.freeFrame(outPhys));
    }
    const size_t stackBaseLive = backend.liveFrames;
    backend.allocLimit         = stackBaseLive + 1U;
    EXPECT_FALSE(space.mapUserStack(userPml4, kUserStackTop, 2U));
    EXPECT_EQ(backend.liveFrames, stackBaseLive);
    EXPECT_FALSE(mapper.translate(userPml4, kUserStackTop - 2U * kPageSize4K, outPhys, outFlags));

    backend.allocLimit = MockUserPageBackend::kMaxFrames;
    ASSERT_TRUE(
        space.mapAnonymousRegion(userPml4, AnonymousRegionSpec { kUserMmapBase, 2U * kPageSize4K, true, false }));
    ASSERT_TRUE(space.unmapAnonymousRegion(userPml4, kUserMmapBase, 2U * kPageSize4K));
    const size_t mmapBaseLive = backend.liveFrames;
    backend.allocLimit        = mmapBaseLive + 1U;
    EXPECT_FALSE(
        space.mapAnonymousRegion(userPml4, AnonymousRegionSpec { kUserMmapBase, 2U * kPageSize4K, true, false }));
    EXPECT_EQ(backend.liveFrames, mmapBaseLive);
    EXPECT_FALSE(mapper.translate(userPml4, kUserMmapBase, outPhys, outFlags));

    // Fixed overwrite rollback preserves pre-existing page 0 if page 1 allocation fails.
    backend.allocLimit = MockUserPageBackend::kMaxFrames;
    ASSERT_TRUE(space.mapAnonymousRegion(userPml4, AnonymousRegionSpec { kUserMmapBase, kPageSize4K, true, false }));
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase, outPhys, outFlags));
    const uint64_t origPhys    = outPhys;
    const size_t fixedBaseLive = backend.liveFrames;
    backend.allocLimit         = fixedBaseLive + 1U;
    EXPECT_FALSE(
        space.mapAnonymousRegion(userPml4, AnonymousRegionSpec { kUserMmapBase, 2U * kPageSize4K, true, false }));
    EXPECT_EQ(backend.liveFrames, fixedBaseLive);
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase, outPhys, outFlags));
    EXPECT_EQ(outPhys, origPhys);
    EXPECT_FALSE(mapper.translate(userPml4, kUserMmapBase + kPageSize4K, outPhys, outFlags));

    // Test ELF64 mid-load exhaustion rollback on a fresh user PML4 with 2 PT_LOAD pages.
    backend.allocLimit         = MockUserPageBackend::kMaxFrames;
    const uint64_t elfUserPml4 = space.create(kernelPml4);
    ASSERT_NE(elfUserPml4, 0ULL);
    const auto twoSegElf = buildSyntheticElf(0x400000ULL, 0x400000ULL, kSegmentFlagRead | kSegmentFlagExec, 0x401000ULL,
        kSegmentFlagRead | kSegmentFlagWrite);
    uint64_t elfEntry    = 0ULL;
    victorios::elf::UserElfLoader<MockUserPageBackend> elfLoader(backend);
    ASSERT_TRUE(elfLoader.loadElf64(elfUserPml4, twoSegElf, elfEntry));
    for (uint64_t off = 0ULL; off < 2U * kPageSize4K; off += kPageSize4K) {
        ASSERT_TRUE(mapper.clearLeaf4KAndGetPhys(elfUserPml4, 0x400000ULL + off, outPhys, outFlags));
        ASSERT_TRUE(backend.freeFrame(outPhys));
    }
    const size_t elfBaseLive = backend.liveFrames;
    backend.allocLimit       = elfBaseLive + 1U;
    EXPECT_FALSE(elfLoader.loadElf64(elfUserPml4, twoSegElf, elfEntry));
    EXPECT_EQ(backend.liveFrames, elfBaseLive);
    EXPECT_FALSE(mapper.translate(elfUserPml4, 0x400000ULL, outPhys, outFlags));
    backend.allocLimit = MockUserPageBackend::kMaxFrames;
    EXPECT_TRUE(space.destroyUserSpace(elfUserPml4));

    backend.allocLimit = MockUserPageBackend::kMaxFrames;
    EXPECT_TRUE(space.destroyUserSpace(userPml4));
    EXPECT_TRUE(backend.freeFrame(kernelPml4));
    EXPECT_EQ(backend.liveFrames, 0U);
}

TEST(UserSpaceTest, ProtectRegionUpdatesLeafFlagsAndBreaksCowOnWrite)
{
    MockCowUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    UserAddressSpace<MockCowUserPageBackend> space(backend);
    const uint64_t userPml4 = space.create(kernelPml4);
    ASSERT_NE(userPml4, 0ULL);
    ASSERT_TRUE(
        space.mapAnonymousRegion(userPml4, AnonymousRegionSpec { kUserMmapBase, 2U * kPageSize4K, true, false }));

    PageTableMapper<MockCowUserPageBackend> mapper(backend);
    uint64_t phys  = 0ULL;
    uint64_t flags = 0ULL;

    // PROT_READ clears the writable bit and keeps the page present and NX.
    ASSERT_TRUE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 1U));
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase, phys, flags));
    EXPECT_NE(flags & kFlagPresent, 0ULL);
    EXPECT_EQ(flags & kFlagWritable, 0ULL);
    EXPECT_NE(flags & kFlagNoExecute, 0ULL);

    // PROT_NONE drops the present bit so accesses fault and translate fails.
    ASSERT_TRUE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 0U));
    EXPECT_FALSE(mapper.translate(userPml4, kUserMmapBase, phys, flags));

    // PROT_READ|PROT_WRITE restores presence and writability, still NX.
    ASSERT_TRUE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 3U));
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase, phys, flags));
    EXPECT_NE(flags & kFlagPresent, 0ULL);
    EXPECT_NE(flags & kFlagWritable, 0ULL);
    EXPECT_NE(flags & kFlagNoExecute, 0ULL);

    // PROT_EXEC clears write and NX.
    ASSERT_TRUE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 4U));
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase, phys, flags));
    EXPECT_EQ(flags & kFlagWritable, 0ULL);
    EXPECT_EQ(flags & kFlagNoExecute, 0ULL);

    // Out-of-window and unmapped ranges fail.
    EXPECT_FALSE(space.protectRegion(userPml4, kUserCodeBase, kPageSize4K, 3U));
    EXPECT_FALSE(space.protectRegion(userPml4, kUserMmapBase + 8U * kPageSize4K, kPageSize4K, 3U));
    EXPECT_FALSE(space.protectRegion(userPml4, kUserMmapBase + kPageSize4K, 0U, 3U));

    // CoW pages break into a private writable copy when write access is granted.
    const uint64_t childPml4 = space.cloneUserSpaceCow(userPml4, kernelPml4, 0ULL);
    ASSERT_NE(childPml4, 0ULL);
    ASSERT_TRUE(space.protectRegion(childPml4, kUserMmapBase + kPageSize4K, kPageSize4K, 3U));
    uint64_t childPhys  = 0ULL;
    uint64_t parentPhys = 0ULL;
    uint64_t childFlags = 0ULL;
    ASSERT_TRUE(mapper.translate(childPml4, kUserMmapBase + kPageSize4K, childPhys, childFlags));
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase + kPageSize4K, parentPhys, flags));
    EXPECT_NE(childPhys, parentPhys);
    EXPECT_NE(childFlags & kFlagWritable, 0ULL);
    EXPECT_EQ(childFlags & kFlagCow, 0ULL);

    EXPECT_TRUE(space.destroyUserSpace(childPml4));
    EXPECT_TRUE(space.destroyUserSpace(userPml4));
}

TEST(UserSpaceTest, SharedPagesStaySharedAcrossCowForkAndUnmap)
{
    MockCowUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    UserAddressSpace<MockCowUserPageBackend> space(backend);
    const uint64_t userPml4 = space.create(kernelPml4);
    ASSERT_NE(userPml4, 0ULL);

    // Backing frames for a MAP_SHARED region.
    const uint64_t shmPhys = backend.allocateZeroedFrame();
    ASSERT_NE(shmPhys, 0ULL);
    ASSERT_TRUE(space.mapSharedPhysRegion(userPml4, kUserMmapBase, shmPhys, kPageSize4K));

    PageTableMapper<MockCowUserPageBackend> mapper(backend);
    uint64_t phys  = 0ULL;
    uint64_t flags = 0ULL;
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase, phys, flags));
    EXPECT_EQ(phys, shmPhys);
    EXPECT_NE(flags & kFlagShared, 0ULL);
    EXPECT_NE(flags & kFlagWritable, 0ULL);
    EXPECT_EQ(flags & kFlagCow, 0ULL);

    // fork keeps the shared page identical in the child: same phys, still writable, no CoW.
    const uint64_t childPml4 = space.cloneUserSpaceCow(userPml4, kernelPml4, 0ULL);
    ASSERT_NE(childPml4, 0ULL);
    uint64_t childPhys  = 0ULL;
    uint64_t childFlags = 0ULL;
    ASSERT_TRUE(mapper.translate(childPml4, kUserMmapBase, childPhys, childFlags));
    EXPECT_EQ(childPhys, shmPhys);
    EXPECT_NE(childFlags & kFlagShared, 0ULL);
    EXPECT_NE(childFlags & kFlagWritable, 0ULL);
    EXPECT_EQ(childFlags & kFlagCow, 0ULL);
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase, phys, flags));
    EXPECT_EQ(flags & kFlagCow, 0ULL);

    // munmap unmaps shared pages but does not free the shared frame.
    ASSERT_TRUE(space.unmapAnonymousRegion(childPml4, kUserMmapBase, kPageSize4K));
    EXPECT_FALSE(mapper.translate(childPml4, kUserMmapBase, childPhys, childFlags));
    EXPECT_NE(backend.frameRefCount(shmPhys), 0U);
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase, phys, flags));

    // Invalid shared mappings are rejected.
    EXPECT_FALSE(space.mapSharedPhysRegion(userPml4, kUserCodeBase, shmPhys, kPageSize4K));
    EXPECT_FALSE(space.mapSharedPhysRegion(userPml4, kUserMmapBase + kPageSize4K, 0ULL, kPageSize4K));

    EXPECT_TRUE(space.destroyUserSpace(childPml4));
    EXPECT_TRUE(space.destroyUserSpace(userPml4));
    EXPECT_TRUE(backend.freeFrame(shmPhys));
}

namespace {

// Build a minimal valid ET_DYN image whose single PT_LOAD covers the whole file at vaddr 0x1000.
std::vector<uint8_t> makeBiasElf()
{
    std::vector<uint8_t> image(256U, 0U);
    Elf64Header hdr {};
    hdr.ident[0]  = kElfMagic0;
    hdr.ident[1]  = kElfMagic1;
    hdr.ident[2]  = kElfMagic2;
    hdr.ident[3]  = kElfMagic3;
    hdr.ident[4]  = kElfClass64;
    hdr.ident[5]  = kElfDataLittleEndian;
    hdr.type      = victorios::elf::kObjectTypeDyn;
    hdr.machine   = kElfMachineX86_64;
    hdr.version   = 1U;
    hdr.entry     = 0x1100ULL;
    hdr.phoff     = sizeof(Elf64Header);
    hdr.ehsize    = sizeof(Elf64Header);
    hdr.phentsize = sizeof(Elf64ProgramHeader);
    hdr.phnum     = 1U;
    std::memcpy(image.data(), &hdr, sizeof(hdr));

    Elf64ProgramHeader load {};
    load.type   = kProgramTypeLoad;
    load.flags  = kSegmentFlagRead | kSegmentFlagExec;
    load.offset = 0U;
    load.vaddr  = 0x1000ULL;
    load.paddr  = 0x1000ULL;
    load.filesz = 256U;
    load.memsz  = 256U;
    load.align  = 4096ULL;
    std::memcpy(image.data() + sizeof(Elf64Header), &load, sizeof(load));
    return image;
}

} // namespace

TEST(UserSpaceTest, LoadsElfAtLoadBiasAndReportsBiasedGeometry)
{
    MockUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    ASSERT_NE(kernelPml4, 0ULL);
    UserAddressSpace<MockUserPageBackend> space(backend);
    const uint64_t userPml4 = space.create(kernelPml4);
    ASSERT_NE(userPml4, 0ULL);

    const auto elfImage = makeBiasElf();
    const uint64_t bias = kUserMmapBase;
    ElfLoadInfo info {};
    victorios::elf::UserElfLoader<MockUserPageBackend> elfLoader(backend);
    ASSERT_TRUE(elfLoader.loadElf64WithInfo(
        userPml4, victorios::types::Span<const uint8_t>(elfImage), info, ElfLoadOptions { bias }));
    EXPECT_EQ(info.loadBias, bias);
    EXPECT_EQ(info.entryAddress, 0x1100ULL + bias);
    EXPECT_EQ(info.phdrVaddr, 0x1040ULL + bias);
    EXPECT_EQ(info.spanSize, 0x1000ULL);
    EXPECT_EQ(info.phnum, 1U);

    PageTableMapper<MockUserPageBackend> mapper(backend);
    uint64_t phys  = 0ULL;
    uint64_t flags = 0ULL;
    ASSERT_TRUE(mapper.translate(userPml4, bias + 0x1000ULL, phys, flags));
    const auto* mapped = static_cast<const uint8_t*>(backend.physToVirt(phys));
    EXPECT_EQ(mapped[0], kElfMagic0);
    EXPECT_EQ(mapped[1], kElfMagic1);

    // The unbiased virtual address must stay unmapped.
    EXPECT_FALSE(mapper.translate(userPml4, 0x1000ULL, phys, flags));
}

TEST(UserSpaceTest, RejectsMisalignedAndExcessiveLoadBias)
{
    MockUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    ASSERT_NE(kernelPml4, 0ULL);
    UserAddressSpace<MockUserPageBackend> space(backend);
    const uint64_t userPml4 = space.create(kernelPml4);
    ASSERT_NE(userPml4, 0ULL);

    const auto elfImage = makeBiasElf();
    ElfLoadInfo info {};
    victorios::elf::UserElfLoader<MockUserPageBackend> elfLoader(backend);
    EXPECT_FALSE(elfLoader.loadElf64WithInfo(
        userPml4, victorios::types::Span<const uint8_t>(elfImage), info, ElfLoadOptions { 0x123ULL }));
    EXPECT_FALSE(elfLoader.loadElf64WithInfo(
        userPml4, victorios::types::Span<const uint8_t>(elfImage), info, ElfLoadOptions { kUserCanonicalLimit }));
    EXPECT_FALSE(elfLoader.loadElf64WithInfo(userPml4, victorios::types::Span<const uint8_t>(elfImage), info,
        ElfLoadOptions { kUserCanonicalLimit - 0x1000ULL }));
}

TEST(UserSpaceTest, MapSharedPhysArrayRetainsFramesAcrossDestroy)
{
    MockCowUserPageBackend backend;
    const uint64_t kernelPml4  = backend.allocateZeroedFrame();
    const uint64_t sharedFrame = backend.allocateZeroedFrame();
    ASSERT_NE(kernelPml4, 0ULL);
    ASSERT_NE(sharedFrame, 0ULL);
    EXPECT_EQ(backend.frameRefCount(sharedFrame), 1U);

    UserAddressSpace<MockCowUserPageBackend> space(backend);
    const uint64_t userPml4 = space.create(kernelPml4);
    ASSERT_NE(userPml4, 0ULL);

    const uint64_t physPages[] = { sharedFrame };
    ASSERT_TRUE(space.mapSharedPhysArray(
        userPml4, SharedPhysArraySpec { kUserMmapBase, physPages, 1U, 1U, true, false, true }));
    EXPECT_EQ(backend.frameRefCount(sharedFrame), 2U);

    // Server dropping its reference leaves the client mapping alive.
    EXPECT_TRUE(backend.freeFrame(sharedFrame));
    EXPECT_EQ(backend.frameRefCount(sharedFrame), 1U);

    // Destroying the client address space releases the final reference cleanly.
    EXPECT_TRUE(space.destroyUserSpace(userPml4));
    EXPECT_EQ(backend.frameRefCount(sharedFrame), 0U);
    EXPECT_TRUE(backend.freeFrame(kernelPml4));
    EXPECT_EQ(backend.liveFrames, 0U);
}

TEST(UserSpaceTest, MapSharedPhysArrayUnmapReleasesRefCount)
{
    MockCowUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    const uint64_t shmPhys    = backend.allocateZeroedFrame();
    ASSERT_NE(kernelPml4, 0ULL);
    ASSERT_NE(shmPhys, 0ULL);
    EXPECT_EQ(backend.frameRefCount(shmPhys), 1U);

    UserAddressSpace<MockCowUserPageBackend> space(backend);
    const uint64_t userPml4 = space.create(kernelPml4);
    ASSERT_NE(userPml4, 0ULL);

    const uint64_t physPages[] = { shmPhys };
    for (int i = 0; i < 100; ++i) {
        ASSERT_TRUE(space.mapSharedPhysArray(
            userPml4, SharedPhysArraySpec { kUserMmapBase, physPages, 1U, 1U, true, false, true }));
        EXPECT_EQ(backend.frameRefCount(shmPhys), 2U);
        ASSERT_TRUE(space.unmapAnonymousRegion(userPml4, kUserMmapBase, kPageSize4K));
        EXPECT_EQ(backend.frameRefCount(shmPhys), 1U);
    }

    EXPECT_TRUE(space.destroyUserSpace(userPml4));
    EXPECT_TRUE(backend.freeFrame(shmPhys));
    EXPECT_EQ(backend.frameRefCount(shmPhys), 0U);
    EXPECT_TRUE(backend.freeFrame(kernelPml4));
    EXPECT_EQ(backend.liveFrames, 0U);
}

TEST(UserSpaceTest, SharedRegionTableManagesLifecycleAndMonotonicIds)
{
    MockCowUserPageBackend backend;
    const uint64_t f0 = backend.allocateZeroedFrame();
    const uint64_t f1 = backend.allocateZeroedFrame();
    ASSERT_NE(f0, 0ULL);
    ASSERT_NE(f1, 0ULL);

    SharedRegionTable<2U, 2U> table;
    uint64_t id0                  = 0ULL;
    uint64_t id1                  = 0ULL;
    uint64_t id2                  = 0ULL;
    const uint64_t badUnaligned[] = { f0 + 1U };
    const uint64_t badZero[]      = { 0ULL };
    const uint64_t tooMany[]      = { f0, f1, f0 };
    EXPECT_FALSE(table.createFromPages(nullptr, 1U, id0));
    EXPECT_FALSE(table.createFromPages(badUnaligned, 1U, id0));
    EXPECT_FALSE(table.createFromPages(badZero, 1U, id0));
    EXPECT_FALSE(table.createFromPages(tooMany, 3U, id0));
    EXPECT_EQ(table.find(0ULL), nullptr);
    EXPECT_FALSE(table.destroy(0ULL, backend));

    const uint64_t pages0[] = { f0 };
    const uint64_t pages1[] = { f1 };
    ASSERT_TRUE(backend.retainFrame(f0));
    ASSERT_TRUE(table.createFromPages(pages0, 1U, id0));
    ASSERT_TRUE(backend.retainFrame(f1));
    ASSERT_TRUE(table.createFromPages(pages1, 1U, id1));
    EXPECT_EQ(table.activeCount(), 2U);
    EXPECT_FALSE(table.createFromPages(pages0, 1U, id2));
    EXPECT_NE(table.find(id0), nullptr);
    EXPECT_EQ(table.find(id0)->pages[0], f0);

    // Destroy releases retained ref and invalidates old ID (no ABA reuse).
    ASSERT_TRUE(table.destroy(id0, backend));
    EXPECT_EQ(table.activeCount(), 1U);
    EXPECT_EQ(table.find(id0), nullptr);
    EXPECT_FALSE(table.destroy(id0, backend));
    EXPECT_EQ(backend.frameRefCount(f0), 1U);

    ASSERT_TRUE(backend.retainFrame(f0));
    ASSERT_TRUE(table.createFromPages(pages0, 1U, id2));
    EXPECT_NE(id2, id0);
    EXPECT_NE(id2, id1);

    table.reset(backend);
    EXPECT_EQ(table.activeCount(), 0U);
    EXPECT_TRUE(backend.freeFrame(f0));
    EXPECT_TRUE(backend.freeFrame(f1));
    EXPECT_EQ(backend.liveFrames, 0U);
}

TEST(UserSpaceTest, UnmapShootsDownBeforeFreeAndHandlesPartialAndProtNone)
{
    MockCowUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    UserAddressSpace<MockCowUserPageBackend> space(backend);
    const uint64_t userPml4 = space.create(kernelPml4);
    ASSERT_NE(userPml4, 0ULL);

    // Map 3 pages, leave page 1 unmapped (hole), mark page 2 PROT_NONE.
    ASSERT_TRUE(space.mapAnonymousRegion(userPml4, AnonymousRegionSpec { kUserMmapBase, kPageSize4K, true, false }));
    ASSERT_TRUE(space.mapAnonymousRegion(
        userPml4, AnonymousRegionSpec { kUserMmapBase + 2U * kPageSize4K, kPageSize4K, true, false }));
    ASSERT_TRUE(space.protectRegion(userPml4, kUserMmapBase + 2U * kPageSize4K, kPageSize4K, 0U));

    PageTableMapper<MockCowUserPageBackend> mapper(backend);
    uint64_t p0    = 0ULL;
    uint64_t p2    = 0ULL;
    uint64_t flags = 0ULL;
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase, p0, flags));
    ASSERT_TRUE(mapper.peekLeaf4K(userPml4, kUserMmapBase + 2U * kPageSize4K, p2, flags));

    size_t shootdowns           = 0U;
    bool allLiveDuringShootdown = true;
    const bool ok = space.unmapAnonymousRegion(userPml4, kUserMmapBase, 3U * kPageSize4K, [&](uint64_t virt) noexcept {
        ++shootdowns;
        const uint64_t phys = virt == kUserMmapBase ? p0 : p2;
        if (backend.frameRefCount(phys) == 0U)
            allLiveDuringShootdown = false;
    });
    EXPECT_TRUE(ok);
    EXPECT_EQ(shootdowns, 2U);
    EXPECT_TRUE(allLiveDuringShootdown);
    EXPECT_EQ(backend.frameRefCount(p0), 0U);
    EXPECT_EQ(backend.frameRefCount(p2), 0U);

    // Unmapping an empty range returns false.
    EXPECT_FALSE(space.unmapAnonymousRegion(userPml4, kUserMmapBase, 3U * kPageSize4K));

    // MAP_FIXED overwrite in mapAnonymousRegion shoots down and frees displaced frame.
    ASSERT_TRUE(space.mapAnonymousRegion(userPml4, AnonymousRegionSpec { kUserMmapBase, kPageSize4K, true, false }));
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase, p0, flags));
    size_t overwriteShootdowns = 0U;
    ASSERT_TRUE(space.mapAnonymousRegion(
        userPml4, AnonymousRegionSpec { kUserMmapBase, kPageSize4K, true, false }, [&](uint64_t virt) noexcept {
            EXPECT_EQ(virt, kUserMmapBase);
            EXPECT_EQ(backend.frameRefCount(p0), 1U);
            ++overwriteShootdowns;
        }));
    EXPECT_EQ(overwriteShootdowns, 1U);
    EXPECT_EQ(backend.frameRefCount(p0), 0U);

    EXPECT_TRUE(space.destroyUserSpace(userPml4));
    EXPECT_TRUE(backend.freeFrame(kernelPml4));
    EXPECT_EQ(backend.liveFrames, 0U);
}

TEST(UserSpaceTest, ProtectRegionEnforcesWxAndAtomicityAndSharedBounds)
{
    MockCowUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    UserAddressSpace<MockCowUserPageBackend> space(backend);
    const uint64_t userPml4 = space.create(kernelPml4);
    ASSERT_NE(userPml4, 0ULL);

    ASSERT_TRUE(space.mapAnonymousRegion(userPml4, AnonymousRegionSpec { kUserMmapBase, kPageSize4K, true, false }));
    // W^X and unknown prot bits must fail.
    EXPECT_FALSE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 6U));
    EXPECT_FALSE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 7U));
    EXPECT_FALSE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 8U));

    // Partial range with missing second page must fail without modifying first page.
    EXPECT_FALSE(space.protectRegion(userPml4, kUserMmapBase, 2U * kPageSize4K, 1U));
    PageTableMapper<MockCowUserPageBackend> mapper(backend);
    uint64_t phys  = 0ULL;
    uint64_t flags = 0ULL;
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase, phys, flags));
    EXPECT_NE(flags & kFlagWritable, 0ULL);

    // Valid protectRegion fires shootdown callback.
    size_t shootdowns = 0U;
    ASSERT_TRUE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 1U, [&](uint64_t virt) noexcept {
        EXPECT_EQ(virt, kUserMmapBase);
        ++shootdowns;
    }));
    EXPECT_EQ(shootdowns, 1U);

    // mapSharedPhysArray rejects W^X, handles empty arrayLen, and frees displaced frame.
    const uint64_t shm   = backend.allocateZeroedFrame();
    const uint64_t arr[] = { shm };
    EXPECT_FALSE(space.mapSharedPhysArray(
        userPml4, SharedPhysArraySpec { kUserMmapBase, arr, 1U, 1U, true, true, true }, [](uint64_t) noexcept {}));
    EXPECT_FALSE(space.mapSharedPhysArray(userPml4,
        SharedPhysArraySpec { kUserMmapBase, nullptr, 1U, 1U, false, false, false }, [](uint64_t) noexcept {}));
    EXPECT_TRUE(space.mapSharedPhysArray(userPml4,
        SharedPhysArraySpec { kUserMmapBase, nullptr, 0U, 2U, false, false, false }, [](uint64_t) noexcept {}));

    uint64_t oldPhys = 0ULL;
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase, oldPhys, flags));
    size_t sharedShootdowns = 0U;
    ASSERT_TRUE(space.mapSharedPhysArray(
        userPml4, SharedPhysArraySpec { kUserMmapBase, arr, 1U, 1U, true, false, true }, [&](uint64_t virt) noexcept {
            EXPECT_EQ(virt, kUserMmapBase);
            EXPECT_EQ(backend.frameRefCount(oldPhys), 1U);
            ++sharedShootdowns;
        }));
    EXPECT_EQ(sharedShootdowns, 1U);
    EXPECT_EQ(backend.frameRefCount(oldPhys), 0U);

    // Read-only shared capability (maxWritable = false) cannot upgrade to PROT_WRITE via protectRegion,
    // even across PROT_NONE transitions or CoW fork; writable capability (maxWritable = true) can.
    EXPECT_FALSE(space.mapSharedPhysArray(
        userPml4, SharedPhysArraySpec { kUserMmapBase, arr, 1U, 1U, true, false, false }, [](uint64_t) noexcept {}));
    ASSERT_TRUE(space.mapSharedPhysArray(
        userPml4, SharedPhysArraySpec { kUserMmapBase, arr, 1U, 1U, false, false, false }, [](uint64_t) noexcept {}));
    bool permDenied = false;
    EXPECT_FALSE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 3U, [](uint64_t) noexcept {}, &permDenied));
    EXPECT_TRUE(permDenied);
    ASSERT_TRUE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 0U, [](uint64_t) noexcept {}, &permDenied));
    EXPECT_FALSE(permDenied);
    EXPECT_FALSE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 3U, [](uint64_t) noexcept {}, &permDenied));
    EXPECT_TRUE(permDenied);
    ASSERT_TRUE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 1U, [](uint64_t) noexcept {}, &permDenied));

    const uint64_t childPml4 = space.cloneUserSpaceCow(userPml4, kernelPml4, 0ULL);
    ASSERT_NE(childPml4, 0ULL);
    bool childDenied = false;
    EXPECT_FALSE(
        space.protectRegion(childPml4, kUserMmapBase, kPageSize4K, 3U, [](uint64_t) noexcept {}, &childDenied));
    EXPECT_TRUE(childDenied);
    EXPECT_TRUE(space.destroyUserSpace(childPml4));

    // Mapping initially PROT_READ with maxWritable = true (O_RDWR capability) allows PROT_WRITE upgrade.
    ASSERT_TRUE(space.mapSharedPhysArray(
        userPml4, SharedPhysArraySpec { kUserMmapBase, arr, 1U, 1U, false, false, true }, [](uint64_t) noexcept {}));
    ASSERT_TRUE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 3U, [](uint64_t) noexcept {}, &permDenied));
    EXPECT_FALSE(permDenied);
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase, phys, flags));
    EXPECT_NE(flags & kFlagWritable, 0ULL);

    // Sealing PT_GNU_RELRO via kVmProtSealRelro blocks PROT_WRITE and PROT_EXEC across fork.
    ASSERT_TRUE(
        space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 1U | 8U, [](uint64_t) noexcept {}, &permDenied));
    EXPECT_FALSE(permDenied);
    ASSERT_TRUE(mapper.translate(userPml4, kUserMmapBase, phys, flags));
    EXPECT_NE(flags & kFlagRelroSealed, 0ULL);
    EXPECT_EQ(flags & kFlagWritable, 0ULL);
    EXPECT_FALSE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 3U, [](uint64_t) noexcept {}, &permDenied));
    EXPECT_TRUE(permDenied);
    EXPECT_FALSE(space.protectRegion(userPml4, kUserMmapBase, kPageSize4K, 4U, [](uint64_t) noexcept {}, &permDenied));
    EXPECT_TRUE(permDenied);
    const uint64_t relroChild = space.cloneUserSpaceCow(userPml4, kernelPml4, 0ULL);
    ASSERT_NE(relroChild, 0ULL);
    EXPECT_FALSE(
        space.protectRegion(relroChild, kUserMmapBase, kPageSize4K, 3U, [](uint64_t) noexcept {}, &childDenied));
    EXPECT_TRUE(childDenied);
    EXPECT_TRUE(space.destroyUserSpace(relroChild));

    EXPECT_TRUE(space.destroyUserSpace(userPml4));
    EXPECT_TRUE(backend.freeFrame(shm));
    EXPECT_TRUE(backend.freeFrame(kernelPml4));
    EXPECT_EQ(backend.liveFrames, 0U);
}

namespace {

struct StaticPieOptions {
    bool exactRelroMatch { true };
    bool omitRelro { false };
    bool dynOutOfBounds { false };
    bool dynMissingNull { false };
    uint64_t relaEntrySize { sizeof(victorios::elf::Elf64Rela) };
    uint64_t relaSize { 2U * sizeof(victorios::elf::Elf64Rela) };
    uint64_t relaTab { 0x2100ULL };
    uint32_t relaType { victorios::elf::kRelocRelative };
    uint64_t relaOffset { 0x2200ULL };
    int64_t relaAddend { 0x1234LL };
    uint64_t relroVaddr { 0x2000ULL };
    uint64_t relroMemsz { 0x1000ULL };
};

std::vector<uint8_t> makeStaticPieElf(const StaticPieOptions& opts)
{
    using victorios::elf::Elf64DynamicEntry;
    using victorios::elf::Elf64Rela;
    const size_t dataMemSz = opts.exactRelroMatch ? 0x1000U : 0x2000U;
    std::vector<uint8_t> image(0x2000U, 0U);

    const uint16_t phnum = opts.omitRelro ? 3U : 4U;
    Elf64Header hdr {};
    hdr.ident[0]  = kElfMagic0;
    hdr.ident[1]  = kElfMagic1;
    hdr.ident[2]  = kElfMagic2;
    hdr.ident[3]  = kElfMagic3;
    hdr.ident[4]  = kElfClass64;
    hdr.ident[5]  = kElfDataLittleEndian;
    hdr.ident[6]  = 1U;
    hdr.type      = victorios::elf::kObjectTypeDyn;
    hdr.machine   = kElfMachineX86_64;
    hdr.version   = 1U;
    hdr.entry     = 0x1200ULL;
    hdr.phoff     = sizeof(Elf64Header);
    hdr.ehsize    = sizeof(Elf64Header);
    hdr.phentsize = sizeof(Elf64ProgramHeader);
    hdr.phnum     = phnum;
    std::memcpy(image.data(), &hdr, sizeof(hdr));

    Elf64ProgramHeader phText {};
    phText.type   = kProgramTypeLoad;
    phText.flags  = kSegmentFlagRead | kSegmentFlagExec;
    phText.offset = 0U;
    phText.vaddr  = 0x1000ULL;
    phText.paddr  = 0x1000ULL;
    phText.filesz = 0x1000U;
    phText.memsz  = 0x1000U;
    phText.align  = kPageSize4K;

    Elf64ProgramHeader phData {};
    phData.type   = kProgramTypeLoad;
    phData.flags  = kSegmentFlagRead | kSegmentFlagWrite;
    phData.offset = 0x1000U;
    phData.vaddr  = 0x2000ULL;
    phData.paddr  = 0x2000ULL;
    phData.filesz = 0x1000U;
    phData.memsz  = dataMemSz;
    phData.align  = kPageSize4K;

    Elf64ProgramHeader phDyn {};
    phDyn.type   = victorios::elf::kProgramTypeDynamic;
    phDyn.flags  = kSegmentFlagRead | kSegmentFlagWrite;
    phDyn.offset = opts.dynOutOfBounds ? 0x1FF0U : 0x1000U;
    phDyn.vaddr  = 0x2000ULL;
    phDyn.paddr  = 0x2000ULL;
    phDyn.filesz = opts.dynOutOfBounds ? 0x100U : (4U * sizeof(Elf64DynamicEntry));
    phDyn.memsz  = phDyn.filesz;
    phDyn.align  = 8U;

    std::memcpy(image.data() + sizeof(Elf64Header), &phText, sizeof(phText));
    std::memcpy(image.data() + sizeof(Elf64Header) + sizeof(phText), &phData, sizeof(phData));
    std::memcpy(image.data() + sizeof(Elf64Header) + 2U * sizeof(phText), &phDyn, sizeof(phDyn));

    if (!opts.omitRelro) {
        Elf64ProgramHeader phRelro {};
        phRelro.type   = victorios::elf::kProgramTypeGnuRelro;
        phRelro.flags  = kSegmentFlagRead;
        phRelro.offset = 0x1000U;
        phRelro.vaddr  = opts.relroVaddr;
        phRelro.paddr  = opts.relroVaddr;
        phRelro.filesz = opts.exactRelroMatch ? 0x1000U : 0x1200U;
        phRelro.memsz  = opts.exactRelroMatch ? opts.relroMemsz : 0x1200U;
        phRelro.align  = 1U;
        std::memcpy(image.data() + sizeof(Elf64Header) + 3U * sizeof(phText), &phRelro, sizeof(phRelro));
    }

    const Elf64DynamicEntry dynEntries[4] = { { victorios::elf::kDynRela, opts.relaTab },
        { victorios::elf::kDynRelaSize, opts.relaSize }, { victorios::elf::kDynRelaEntrySize, opts.relaEntrySize },
        { opts.dynMissingNull ? victorios::elf::kDynNeeded : victorios::elf::kDynNull, 0ULL } };
    std::memcpy(image.data() + 0x1000U, dynEntries, sizeof(dynEntries));

    const Elf64Rela relas[2] = { { 0x2200ULL, victorios::elf::kRelocNone, 0LL },
        { opts.relaOffset, static_cast<uint64_t>(opts.relaType), opts.relaAddend } };
    std::memcpy(image.data() + 0x1100U, relas, sizeof(relas));
    return image;
}

} // namespace

TEST(UserSpaceTest, LoadsStaticPieRelocatesRelativeAndSealsRelro)
{
    MockCowUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    UserAddressSpace<MockCowUserPageBackend> space(backend);
    PageTableMapper<MockCowUserPageBackend> mapper(backend);

    const uint64_t bias = 0x200000ULL;
    for (const bool exact : { true, false }) {
        const uint64_t userPml4 = space.create(kernelPml4);
        ASSERT_NE(userPml4, 0ULL);
        StaticPieOptions opts {};
        opts.exactRelroMatch = exact;
        const auto elf       = makeStaticPieElf(opts);
        ElfLoadInfo info {};
        victorios::elf::UserElfLoader<MockCowUserPageBackend> elfLoader(backend);
        ASSERT_TRUE(elfLoader.loadElf64WithInfo(
            userPml4, victorios::types::Span<const uint8_t>(elf), info, ElfLoadOptions { bias }));
        EXPECT_EQ(info.entryAddress, bias + 0x1200ULL);

        uint64_t phys  = 0ULL;
        uint64_t flags = 0ULL;
        ASSERT_TRUE(mapper.translate(userPml4, bias + 0x2000ULL, phys, flags));
        EXPECT_EQ(flags & kFlagWritable, 0ULL);
        EXPECT_NE(flags & kFlagNoExecute, 0ULL);
        EXPECT_NE(flags & kFlagRelroSealed, 0ULL);

        uint64_t relocated    = 0ULL;
        const auto* dataBytes = static_cast<const uint8_t*>(backend.physToVirt(phys));
        std::memcpy(&relocated, dataBytes + 0x200U, sizeof(relocated));
        EXPECT_EQ(relocated, bias + 0x1234ULL);

        if (!exact) {
            ASSERT_TRUE(mapper.translate(userPml4, bias + 0x3000ULL, phys, flags));
            EXPECT_NE(flags & kFlagWritable, 0ULL);
            EXPECT_EQ(flags & kFlagRelroSealed, 0ULL);
        }
        EXPECT_TRUE(space.destroyUserSpace(userPml4));
    }

    EXPECT_TRUE(backend.freeFrame(kernelPml4));
    EXPECT_EQ(backend.liveFrames, 0U);
}

TEST(UserSpaceTest, RejectsInvalidStaticPieDynamicRelaAndRelroBounds)
{
    MockCowUserPageBackend backend;
    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    UserAddressSpace<MockCowUserPageBackend> space(backend);
    const uint64_t bias = 0x200000ULL;

    auto expectRejected = [&](const StaticPieOptions& opts) {
        const uint64_t userPml4 = space.create(kernelPml4);
        ASSERT_NE(userPml4, 0ULL);
        const auto elf = makeStaticPieElf(opts);
        ElfLoadInfo info {};
        victorios::elf::UserElfLoader<MockCowUserPageBackend> elfLoader(backend);
        EXPECT_FALSE(elfLoader.loadElf64WithInfo(
            userPml4, victorios::types::Span<const uint8_t>(elf), info, ElfLoadOptions { bias }));
        EXPECT_TRUE(space.destroyUserSpace(userPml4));
    };

    // PT_DYNAMIC out-of-bounds filesz/offset.
    {
        StaticPieOptions opts {};
        opts.dynOutOfBounds = true;
        expectRejected(opts);
    }
    // Missing DT_NULL fails DynamicSectionParser::parse.
    {
        StaticPieOptions opts {};
        opts.dynMissingNull = true;
        expectRejected(opts);
    }
    // Invalid DT_RELAENT and unaligned DT_RELASZ.
    {
        StaticPieOptions opts {};
        opts.relaEntrySize = 8ULL;
        expectRejected(opts);
    }
    {
        StaticPieOptions opts {};
        opts.relaSize = 16ULL;
        expectRejected(opts);
    }
    // relaTab + loadBias overflow and unmapped relaTab page.
    {
        StaticPieOptions opts {};
        opts.relaTab = UINT64_MAX - 0x100ULL;
        expectRejected(opts);
    }
    {
        StaticPieOptions opts {};
        opts.relaTab = 0x9000ULL;
        expectRejected(opts);
    }
    // Unsupported relocation type (R_X86_64_64).
    {
        StaticPieOptions opts {};
        opts.relaType = victorios::elf::kRelocAbsolute64;
        expectRejected(opts);
    }
    // rela.offset + loadBias overflow, non-writable (RX) target, and unmapped target.
    {
        StaticPieOptions opts {};
        opts.relaOffset = UINT64_MAX - 0x10ULL;
        expectRejected(opts);
    }
    {
        StaticPieOptions opts {};
        opts.relaOffset = 0x1100ULL;
        expectRejected(opts);
    }
    {
        StaticPieOptions opts {};
        opts.relaOffset = 0x9000ULL;
        expectRejected(opts);
    }
    // Invalid PT_GNU_RELRO bounds and unmapped RELRO page.
    {
        StaticPieOptions opts {};
        opts.relroVaddr = UINT64_MAX - 0x100ULL;
        opts.relroMemsz = 0x1000ULL;
        expectRejected(opts);
    }
    {
        StaticPieOptions opts {};
        opts.relroVaddr = 0x9000ULL;
        opts.relroMemsz = 0x1000ULL;
        expectRejected(opts);
    }
    // PT_GNU_RELRO relroEnd + loadBias overflow with zero-size RELRO skipped.
    {
        StaticPieOptions opts {};
        opts.relroVaddr         = 0x2000ULL;
        opts.relroMemsz         = 0x100ULL;
        opts.exactRelroMatch    = true;
        const uint64_t userPml4 = space.create(kernelPml4);
        ASSERT_NE(userPml4, 0ULL);
        auto elf = makeStaticPieElf(opts);
        // Set phRelro.vaddr = UINT64_MAX - 0x2000ULL so relroEnd wraps past loadBias.
        victorios::elf::Elf64ProgramHeader phRelro {};
        std::memcpy(&phRelro, elf.data() + sizeof(Elf64Header) + 3U * sizeof(Elf64ProgramHeader), sizeof(phRelro));
        phRelro.vaddr = 0xFFFFFFFFFFFFE000ULL - bias;
        phRelro.memsz = 0x3000ULL;
        std::memcpy(elf.data() + sizeof(Elf64Header) + 3U * sizeof(Elf64ProgramHeader), &phRelro, sizeof(phRelro));
        ElfLoadInfo info {};
        victorios::elf::UserElfLoader<MockCowUserPageBackend> elfLoader(backend);
        EXPECT_FALSE(elfLoader.loadElf64WithInfo(
            userPml4, victorios::types::Span<const uint8_t>(elf), info, ElfLoadOptions { bias }));
        EXPECT_TRUE(space.destroyUserSpace(userPml4));
    }

    EXPECT_TRUE(backend.freeFrame(kernelPml4));
    EXPECT_EQ(backend.liveFrames, 0U);
}

TEST(UserSpaceTest, CoversProtectSharedAndNonCowOverwriteEdgeCases)
{
    MockCowUserPageBackend cowBackend;
    const uint64_t cowKRoot = cowBackend.allocateZeroedFrame();
    UserAddressSpace<MockCowUserPageBackend> cowSpace(cowBackend);
    const uint64_t cowPml4 = cowSpace.create(cowKRoot);
    ASSERT_NE(cowPml4, 0ULL);

    const uint64_t tooLarge = (kUserMmapLimit - kUserMmapBase) + kPageSize4K;
    EXPECT_FALSE(cowSpace.mapAnonymousRegion(cowPml4, AnonymousRegionSpec { kUserMmapBase, tooLarge, true, false }));
    EXPECT_FALSE(cowSpace.unmapAnonymousRegion(cowPml4, kUserMmapBase, tooLarge));
    EXPECT_FALSE(cowSpace.protectRegion(cowPml4, kUserMmapBase, tooLarge, 1U));
    // Invalid kVmProtSealRelro combinations (must be exactly 1U | 8U).
    EXPECT_FALSE(cowSpace.protectRegion(cowPml4, kUserMmapBase, kPageSize4K, 2U | 8U));
    EXPECT_FALSE(cowSpace.protectRegion(cowPml4, kUserMmapBase, kPageSize4K, 8U));

    // mapSharedPhysRegion with writable = false and invalid-arg rejections.
    const uint64_t shm = cowBackend.allocateZeroedFrame();
    ASSERT_TRUE(cowSpace.mapSharedPhysRegion(cowPml4, kUserMmapBase, shm, kPageSize4K, false));
    EXPECT_FALSE(cowSpace.mapSharedPhysRegion(cowPml4, kUserMmapBase, shm, 0ULL, false));
    EXPECT_FALSE(cowSpace.mapSharedPhysRegion(cowPml4, kUserMmapBase + 1ULL, shm, kPageSize4K, false));
    EXPECT_FALSE(cowSpace.mapSharedPhysRegion(cowPml4, kUserMmapBase, shm + 1ULL, kPageSize4K, false));
    EXPECT_FALSE(cowSpace.mapSharedPhysRegion(cowPml4, kUserMmapBase, shm, tooLarge, false));

    // mapSharedPhysArray rejects misaligned frame addresses and oversized page counts.
    const uint64_t misaligned[] = { shm + 1ULL };
    EXPECT_FALSE(cowSpace.mapSharedPhysArray(
        cowPml4, SharedPhysArraySpec { kUserMmapBase, misaligned, 1U, 1U, false, false, false }));
    EXPECT_FALSE(cowSpace.mapSharedPhysArray(cowPml4,
        SharedPhysArraySpec {
            kUserMmapBase, &shm, 1U, (kUserMmapLimit - kUserMmapBase) / kPageSize4K + 1ULL, false, false, false }));

    EXPECT_TRUE(cowSpace.destroyUserSpace(cowPml4));
    EXPECT_TRUE(cowBackend.freeFrame(shm));
    EXPECT_TRUE(cowBackend.freeFrame(cowKRoot));
    EXPECT_EQ(cowBackend.liveFrames, 0U);

    // Non-CoW backend overwrite paths in mapAnonymousRegion and mapSharedPhysArray.
    MockUserPageBackend nonCow;
    const uint64_t ncKRoot = nonCow.allocateZeroedFrame();
    UserAddressSpace<MockUserPageBackend> ncSpace(nonCow);
    const uint64_t ncPml4 = ncSpace.create(ncKRoot);
    ASSERT_NE(ncPml4, 0ULL);
    ASSERT_TRUE(ncSpace.mapAnonymousRegion(ncPml4, AnonymousRegionSpec { kUserMmapBase, kPageSize4K, true, false }));
    ASSERT_TRUE(ncSpace.mapAnonymousRegion(ncPml4, AnonymousRegionSpec { kUserMmapBase, kPageSize4K, true, false }));
    const uint64_t ncShm = nonCow.allocateZeroedFrame();
    ASSERT_TRUE(
        ncSpace.mapSharedPhysArray(ncPml4, SharedPhysArraySpec { kUserMmapBase, &ncShm, 1U, 1U, true, false, true }));
    EXPECT_TRUE(ncSpace.unmapAnonymousRegion(ncPml4, kUserMmapBase, kPageSize4K));
    EXPECT_TRUE(ncSpace.destroyUserSpace(ncPml4));
    EXPECT_TRUE(nonCow.freeFrame(ncShm));
    EXPECT_TRUE(nonCow.freeFrame(ncKRoot));
    EXPECT_EQ(nonCow.liveFrames, 0U);
}

TEST(UserSpaceTest, BatchesRangeUnmapAndProtectShootdowns)
{
    MockCowUserPageBackend backend;
    const uint64_t kRoot = backend.allocateZeroedFrame();
    UserAddressSpace<MockCowUserPageBackend> space(backend);
    const uint64_t pml4 = space.create(kRoot);
    ASSERT_NE(pml4, 0ULL);

    // Invalid inputs fail closed cleanly.
    uint64_t unmapped = 99ULL;
    size_t shootCalls = 0U;
    EXPECT_FALSE(space.unmapAnonymousRegionRange(
        0ULL, kUserMmapBase, kPageSize4K, [&](uint64_t, uint64_t) noexcept { ++shootCalls; }, &unmapped));
    EXPECT_EQ(unmapped, 0ULL);
    EXPECT_FALSE(space.unmapAnonymousRegionRange(
        pml4, kUserMmapBase + 1ULL, kPageSize4K, [&](uint64_t, uint64_t) noexcept { ++shootCalls; }, &unmapped));
    EXPECT_FALSE(space.unmapAnonymousRegionRange(
        pml4, kUserMmapBase, (kUserMmapLimit - kUserMmapBase) + kPageSize4K,
        [&](uint64_t, uint64_t) noexcept { ++shootCalls; }, &unmapped));
    EXPECT_FALSE(space.unmapAnonymousRegionRange(
        pml4, kUserMmapBase - kPageSize4K, kPageSize4K, [&](uint64_t, uint64_t) noexcept { ++shootCalls; }, &unmapped));
    EXPECT_EQ(shootCalls, 0U);

    // Map 66 pages (forces 2 range-unmap batches: 64 + 2).
    constexpr uint64_t kPageCount = 66ULL;
    ASSERT_TRUE(
        space.mapAnonymousRegion(pml4, AnonymousRegionSpec { kUserMmapBase, kPageCount * kPageSize4K, true, false }));

    // Range protect emits exactly one shootdown for the whole region.
    uint64_t lastVa    = 0ULL;
    uint64_t lastPages = 0ULL;
    bool permDenied    = false;
    ASSERT_TRUE(space.protectRegionRange(
        pml4, kUserMmapBase, kPageCount * kPageSize4K, 1U,
        [&](uint64_t va, uint64_t pages) noexcept {
            ++shootCalls;
            lastVa    = va;
            lastPages = pages;
        },
        &permDenied));
    EXPECT_FALSE(permDenied);
    EXPECT_EQ(shootCalls, 1U);
    EXPECT_EQ(lastVa, kUserMmapBase);
    EXPECT_EQ(lastPages, kPageCount);

    // W^X rejection does not invoke the shootdown callback.
    shootCalls = 0U;
    EXPECT_FALSE(space.protectRegionRange(
        pml4, kUserMmapBase, kPageSize4K, 2U | 4U, [&](uint64_t, uint64_t) noexcept { ++shootCalls; }, &permDenied));
    EXPECT_EQ(shootCalls, 0U);

    // Range unmap of 66 pages emits exactly 2 shootdowns (64 + 2) and frees all pages.
    std::vector<std::pair<uint64_t, uint64_t>> ranges;
    ASSERT_TRUE(space.unmapAnonymousRegionRange(
        pml4, kUserMmapBase, kPageCount * kPageSize4K,
        [&](uint64_t va, uint64_t pages) noexcept { ranges.emplace_back(va, pages); }, &unmapped));
    EXPECT_EQ(unmapped, kPageCount);
    ASSERT_EQ(ranges.size(), 2U);
    EXPECT_EQ(ranges[0].first, kUserMmapBase);
    EXPECT_EQ(ranges[0].second, 64ULL);
    EXPECT_EQ(ranges[1].first, kUserMmapBase + 64ULL * kPageSize4K);
    EXPECT_EQ(ranges[1].second, 2ULL);

    // Sparse unmap skips missing holes cleanly.
    ASSERT_TRUE(space.mapAnonymousRegion(pml4, AnonymousRegionSpec { kUserMmapBase, kPageSize4K, true, false }));
    ASSERT_TRUE(space.mapAnonymousRegion(
        pml4, AnonymousRegionSpec { kUserMmapBase + 3ULL * kPageSize4K, kPageSize4K, true, false }));
    ranges.clear();
    ASSERT_TRUE(space.unmapAnonymousRegionRange(
        pml4, kUserMmapBase, 4ULL * kPageSize4K,
        [&](uint64_t va, uint64_t pages) noexcept { ranges.emplace_back(va, pages); }, &unmapped));
    EXPECT_EQ(unmapped, 2ULL);
    ASSERT_EQ(ranges.size(), 1U);
    EXPECT_EQ(ranges[0].first, kUserMmapBase);
    EXPECT_EQ(ranges[0].second, 4ULL);

    EXPECT_TRUE(space.destroyUserSpace(pml4));
    EXPECT_TRUE(backend.freeFrame(kRoot));
    EXPECT_EQ(backend.liveFrames, 0U);

    // Non-CoW backend range unmap path.
    MockUserPageBackend ncBackend;
    const uint64_t ncRoot = ncBackend.allocateZeroedFrame();
    UserAddressSpace<MockUserPageBackend> ncSpace(ncBackend);
    const uint64_t ncPml4 = ncSpace.create(ncRoot);
    ASSERT_NE(ncPml4, 0ULL);
    ASSERT_TRUE(
        ncSpace.mapAnonymousRegion(ncPml4, AnonymousRegionSpec { kUserMmapBase, 2ULL * kPageSize4K, true, false }));
    size_t ncShoots = 0U;
    EXPECT_TRUE(ncSpace.unmapAnonymousRegionRange(
        ncPml4, kUserMmapBase, 2ULL * kPageSize4K, [&](uint64_t, uint64_t) noexcept { ++ncShoots; }, &unmapped));
    EXPECT_EQ(unmapped, 2ULL);
    EXPECT_EQ(ncShoots, 1U);
    EXPECT_TRUE(ncSpace.destroyUserSpace(ncPml4));
    EXPECT_TRUE(ncBackend.freeFrame(ncRoot));
    EXPECT_EQ(ncBackend.liveFrames, 0U);
}

TEST(UserSpaceTest, SharesCachedReadOnlyFramesAcrossEtDynLoadsAndProtectsWrites)
{
    // Build a minimal ET_DYN image with one RX segment (0x1000) and one RW segment (0x2000).
    std::vector<uint8_t> image(512U, 0U);
    Elf64Header hdr {};
    hdr.ident[0]  = kElfMagic0;
    hdr.ident[1]  = kElfMagic1;
    hdr.ident[2]  = kElfMagic2;
    hdr.ident[3]  = kElfMagic3;
    hdr.ident[4]  = kElfClass64;
    hdr.ident[5]  = kElfDataLittleEndian;
    hdr.type      = victorios::elf::kObjectTypeDyn;
    hdr.machine   = kElfMachineX86_64;
    hdr.version   = 1U;
    hdr.entry     = 0x1100ULL;
    hdr.phoff     = sizeof(Elf64Header);
    hdr.ehsize    = sizeof(Elf64Header);
    hdr.phentsize = sizeof(Elf64ProgramHeader);
    hdr.phnum     = 2U;
    std::memcpy(image.data(), &hdr, sizeof(hdr));

    Elf64ProgramHeader rxSeg {};
    rxSeg.type   = kProgramTypeLoad;
    rxSeg.flags  = kSegmentFlagRead | kSegmentFlagExec;
    rxSeg.offset = 0U;
    rxSeg.vaddr  = 0x1000ULL;
    rxSeg.paddr  = 0x1000ULL;
    rxSeg.filesz = 256U;
    rxSeg.memsz  = 256U;
    rxSeg.align  = 4096ULL;
    std::memcpy(image.data() + sizeof(Elf64Header), &rxSeg, sizeof(rxSeg));

    Elf64ProgramHeader rwSeg {};
    rwSeg.type   = kProgramTypeLoad;
    rwSeg.flags  = kSegmentFlagRead | kSegmentFlagWrite;
    rwSeg.offset = 256U;
    rwSeg.vaddr  = 0x2000ULL;
    rwSeg.paddr  = 0x2000ULL;
    rwSeg.filesz = 64U;
    rwSeg.memsz  = 64U;
    rwSeg.align  = 4096ULL;
    std::memcpy(image.data() + sizeof(Elf64Header) + sizeof(Elf64ProgramHeader), &rwSeg, sizeof(rwSeg));
    image[256U] = 0x5AU;

    MockCowUserPageBackend backend;
    const uint64_t kRoot = backend.allocateZeroedFrame();
    ASSERT_NE(kRoot, 0ULL);
    UserAddressSpace<MockCowUserPageBackend> space(backend);
    ElfRoPageCache roCache {};

    const uint64_t pml4A = space.create(kRoot);
    const uint64_t pml4B = space.create(kRoot);
    ASSERT_NE(pml4A, 0ULL);
    ASSERT_NE(pml4B, 0ULL);

    const uint64_t biasA = kUserMmapBase;
    const uint64_t biasB = kUserMmapBase + 0x100000ULL;
    ElfLoadInfo infoA {};
    ElfLoadInfo infoB {};
    victorios::elf::UserElfLoader<MockCowUserPageBackend> elfLoader(backend);
    ASSERT_TRUE(elfLoader.loadElf64WithInfo(
        pml4A, victorios::types::Span<const uint8_t>(image), infoA, ElfLoadOptions { biasA, &roCache, 0ULL }));
    ASSERT_TRUE(elfLoader.loadElf64WithInfo(
        pml4B, victorios::types::Span<const uint8_t>(image), infoB, ElfLoadOptions { biasB, &roCache, 0ULL }));

    PageTableMapper<MockCowUserPageBackend> mapper(backend);
    uint64_t rxPhysA  = 0ULL;
    uint64_t rxFlagsA = 0ULL;
    uint64_t rxPhysB  = 0ULL;
    uint64_t rxFlagsB = 0ULL;
    ASSERT_TRUE(mapper.translate(pml4A, biasA + 0x1000ULL, rxPhysA, rxFlagsA));
    ASSERT_TRUE(mapper.translate(pml4B, biasB + 0x1000ULL, rxPhysB, rxFlagsB));
    EXPECT_EQ(rxPhysA, rxPhysB);
    EXPECT_NE(rxFlagsA & kFlagShared, 0ULL);
    EXPECT_NE(rxFlagsB & kFlagShared, 0ULL);
    EXPECT_EQ(backend.frameRefCount(rxPhysA), 3U); // cache + pml4A + pml4B

    uint64_t rwPhysA  = 0ULL;
    uint64_t rwFlagsA = 0ULL;
    uint64_t rwPhysB  = 0ULL;
    uint64_t rwFlagsB = 0ULL;
    ASSERT_TRUE(mapper.translate(pml4A, biasA + 0x2000ULL, rwPhysA, rwFlagsA));
    ASSERT_TRUE(mapper.translate(pml4B, biasB + 0x2000ULL, rwPhysB, rwFlagsB));
    EXPECT_NE(rwPhysA, rwPhysB);
    EXPECT_EQ(rwFlagsA & kFlagShared, 0ULL);

    // Cached read-only shared page rejects PROT_WRITE.
    bool permDenied = false;
    EXPECT_FALSE(space.protectRegion(pml4A, biasA + 0x1000ULL, kPageSize4K, 3U, [](uint64_t) noexcept {}, &permDenied));
    EXPECT_TRUE(permDenied);

    EXPECT_TRUE(space.destroyUserSpace(pml4A));
    EXPECT_TRUE(space.destroyUserSpace(pml4B));
    EXPECT_EQ(backend.frameRefCount(rxPhysA), 1U); // retained solely by roCache
    EXPECT_TRUE(backend.freeFrame(rxPhysA));
    EXPECT_TRUE(backend.freeFrame(kRoot));
    EXPECT_EQ(backend.liveFrames, 0U);
}

TEST(UserSpaceTest, LoadsPureZeroBssPagesAsCowZeroPage)
{
    std::vector<uint8_t> image(512U, 0U);
    Elf64Header hdr {};
    hdr.ident[0]  = kElfMagic0;
    hdr.ident[1]  = kElfMagic1;
    hdr.ident[2]  = kElfMagic2;
    hdr.ident[3]  = kElfMagic3;
    hdr.ident[4]  = kElfClass64;
    hdr.ident[5]  = kElfDataLittleEndian;
    hdr.type      = victorios::elf::kObjectTypeDyn;
    hdr.machine   = kElfMachineX86_64;
    hdr.version   = 1U;
    hdr.entry     = 0x1000ULL;
    hdr.phoff     = sizeof(Elf64Header);
    hdr.ehsize    = sizeof(Elf64Header);
    hdr.phentsize = sizeof(Elf64ProgramHeader);
    hdr.phnum     = 2U;
    std::memcpy(image.data(), &hdr, sizeof(hdr));

    Elf64ProgramHeader rxSeg {};
    rxSeg.type   = kProgramTypeLoad;
    rxSeg.flags  = kSegmentFlagRead | kSegmentFlagExec;
    rxSeg.offset = 0U;
    rxSeg.vaddr  = 0x1000ULL;
    rxSeg.paddr  = 0x1000ULL;
    rxSeg.filesz = 128U;
    rxSeg.memsz  = 128U;
    rxSeg.align  = 4096ULL;
    std::memcpy(image.data() + sizeof(Elf64Header), &rxSeg, sizeof(rxSeg));

    Elf64ProgramHeader rwSeg {};
    rwSeg.type   = kProgramTypeLoad;
    rwSeg.flags  = kSegmentFlagRead | kSegmentFlagWrite;
    rwSeg.offset = 256U;
    rwSeg.vaddr  = 0x2000ULL;
    rwSeg.paddr  = 0x2000ULL;
    rwSeg.filesz = 64U;
    rwSeg.memsz  = 3U * kPageSize4K; // page 0 has data, pages 1..2 are pure-zero .bss
    rwSeg.align  = 4096ULL;
    std::memcpy(image.data() + sizeof(Elf64Header) + sizeof(Elf64ProgramHeader), &rwSeg, sizeof(rwSeg));
    image[256U] = 0xA5U;

    MockCowUserPageBackend backend;
    const uint64_t kRoot    = backend.allocateZeroedFrame();
    const uint64_t zeroPage = backend.allocateZeroedFrame();
    ASSERT_NE(kRoot, 0ULL);
    ASSERT_NE(zeroPage, 0ULL);
    EXPECT_EQ(backend.frameRefCount(zeroPage), 1U);

    UserAddressSpace<MockCowUserPageBackend> space(backend);
    const uint64_t pml4 = space.create(kRoot);
    ASSERT_NE(pml4, 0ULL);
    const uint64_t bias = kUserMmapBase;
    ElfLoadInfo info {};
    victorios::elf::UserElfLoader<MockCowUserPageBackend> elfLoader(backend);
    ASSERT_TRUE(elfLoader.loadElf64WithInfo(
        pml4, victorios::types::Span<const uint8_t>(image), info, ElfLoadOptions { bias, nullptr, zeroPage }));

    PageTableMapper<MockCowUserPageBackend> mapper(backend);
    uint64_t p0 = 0ULL;
    uint64_t f0 = 0ULL;
    uint64_t p1 = 0ULL;
    uint64_t f1 = 0ULL;
    uint64_t p2 = 0ULL;
    uint64_t f2 = 0ULL;
    ASSERT_TRUE(mapper.translate(pml4, bias + 0x2000ULL, p0, f0));
    ASSERT_TRUE(mapper.translate(pml4, bias + 0x3000ULL, p1, f1));
    ASSERT_TRUE(mapper.translate(pml4, bias + 0x4000ULL, p2, f2));
    EXPECT_NE(p0, zeroPage);
    EXPECT_NE(f0 & kFlagWritable, 0ULL);
    EXPECT_EQ(p1, zeroPage);
    EXPECT_EQ(p2, zeroPage);
    EXPECT_EQ(f1 & kFlagWritable, 0ULL);
    EXPECT_NE(f1 & kFlagCow, 0ULL);
    EXPECT_EQ(f2 & kFlagWritable, 0ULL);
    EXPECT_NE(f2 & kFlagCow, 0ULL);
    EXPECT_EQ(backend.frameRefCount(zeroPage), 3U);

    // Resolving a CoW write fault breaks only the faulted .bss page into a private frame.
    ASSERT_TRUE(space.resolveCowFault(pml4, bias + 0x3000ULL));
    uint64_t p1After = 0ULL;
    uint64_t f1After = 0ULL;
    ASSERT_TRUE(mapper.translate(pml4, bias + 0x3000ULL, p1After, f1After));
    EXPECT_NE(p1After, zeroPage);
    EXPECT_NE(f1After & kFlagWritable, 0ULL);
    EXPECT_EQ(f1After & kFlagCow, 0ULL);
    EXPECT_EQ(backend.frameRefCount(zeroPage), 2U);

    EXPECT_TRUE(space.destroyUserSpace(pml4));
    EXPECT_EQ(backend.frameRefCount(zeroPage), 1U);
    EXPECT_TRUE(backend.freeFrame(zeroPage));
    EXPECT_TRUE(backend.freeFrame(kRoot));
    EXPECT_EQ(backend.liveFrames, 0U);
}

TEST(UserSpaceTest, CowProtectAndRelroSealPreventCrossProcessBypass)
{
    MockCowUserPageBackend backend;
    const uint64_t kRoot = backend.allocateZeroedFrame();
    UserAddressSpace<MockCowUserPageBackend> space(backend);
    const uint64_t parent = space.create(kRoot);
    ASSERT_NE(parent, 0ULL);

    const uint64_t rwVa = kUserMmapBase;
    const uint64_t rxVa = kUserMmapBase + 0x1000ULL;
    const uint64_t roVa = kUserMmapBase + 0x2000ULL;
    ASSERT_TRUE(space.mapAnonymousRegion(parent, AnonymousRegionSpec { rwVa, 4096ULL, true, false }));
    ASSERT_TRUE(space.mapAnonymousRegion(parent, AnonymousRegionSpec { rxVa, 4096ULL, false, true }));
    ASSERT_TRUE(space.mapAnonymousRegion(parent, AnonymousRegionSpec { roVa, 4096ULL, true, false }));

    PageTableMapper<MockCowUserPageBackend> mapper(backend);
    uint64_t pPhys = 0ULL;
    uint64_t pFlag = 0ULL;
    ASSERT_TRUE(mapper.translate(parent, rwVa, pPhys, pFlag));
    *static_cast<uint64_t*>(backend.physToVirt(pPhys)) = 0x1122334455667788ULL;
    ASSERT_TRUE(mapper.translate(parent, rxVa, pPhys, pFlag));
    *static_cast<uint64_t*>(backend.physToVirt(pPhys)) = 0xAABBCCDDEEFF0011ULL;
    ASSERT_TRUE(
        space.protectRegion(parent, roVa, 4096ULL, 1U | static_cast<uint32_t>(victorios::abi::kVmProtSealRelro)));

    // RELRO-sealed page rejects unmap, fixed anonymous remap, and shared phys remap.
    EXPECT_FALSE(space.unmapAnonymousRegion(parent, roVa, 4096ULL));
    EXPECT_FALSE(space.unmapAnonymousRegionRange(parent, roVa, 4096ULL, [](uint64_t, uint64_t) noexcept {}));
    EXPECT_FALSE(space.mapAnonymousRegion(parent, AnonymousRegionSpec { roVa, 4096ULL, true, false }));
    const uint64_t extFrame = backend.allocateZeroedFrame();
    const SharedPhysArraySpec shSpec { roVa, &extFrame, 1ULL, 1ULL, true, false, true };
    EXPECT_FALSE(space.mapSharedPhysArray(parent, shSpec));
    EXPECT_TRUE(backend.freeFrame(extFrame));

    const uint64_t child = space.cloneUserSpaceCow(parent, kRoot, 0ULL);
    ASSERT_NE(child, 0ULL);

    // Child: RW -> PROT_READ -> PROT_WRITE must break CoW without mutating parent.
    ASSERT_TRUE(space.protectRegion(child, rwVa, 4096ULL, 1U));
    ASSERT_TRUE(space.protectRegion(child, rwVa, 4096ULL, 3U));
    uint64_t cPhys = 0ULL;
    uint64_t cFlag = 0ULL;
    ASSERT_TRUE(mapper.translate(child, rwVa, cPhys, cFlag));
    ASSERT_TRUE(mapper.translate(parent, rwVa, pPhys, pFlag));
    EXPECT_NE(cPhys, pPhys);
    *static_cast<uint64_t*>(backend.physToVirt(cPhys)) = 0xDEADBEEF00000001ULL;
    EXPECT_EQ(*static_cast<uint64_t*>(backend.physToVirt(pPhys)), 0x1122334455667788ULL);

    // Child: RW -> PROT_NONE -> PROT_WRITE must also break CoW cleanly.
    ASSERT_TRUE(space.protectRegion(child, rwVa, 4096ULL, 0U));
    ASSERT_TRUE(space.protectRegion(child, rwVa, 4096ULL, 3U));
    ASSERT_TRUE(mapper.translate(child, rwVa, cPhys, cFlag));
    EXPECT_NE(cPhys, pPhys);

    // Child: private RX -> PROT_WRITE must copy-break instead of writing parent executable frame.
    ASSERT_TRUE(space.protectRegion(child, rxVa, 4096ULL, 3U));
    ASSERT_TRUE(mapper.translate(child, rxVa, cPhys, cFlag));
    ASSERT_TRUE(mapper.translate(parent, rxVa, pPhys, pFlag));
    EXPECT_NE(cPhys, pPhys);
    *static_cast<uint64_t*>(backend.physToVirt(cPhys)) = 0x0102030405060708ULL;
    EXPECT_EQ(*static_cast<uint64_t*>(backend.physToVirt(pPhys)), 0xAABBCCDDEEFF0011ULL);

    // Parent: private RX -> PROT_WRITE while a sibling still shares it must also copy-break.
    const uint64_t child2 = space.cloneUserSpaceCow(parent, kRoot, 0ULL);
    ASSERT_NE(child2, 0ULL);
    ASSERT_TRUE(space.protectRegion(parent, rxVa, 4096ULL, 3U));
    ASSERT_TRUE(mapper.translate(parent, rxVa, pPhys, pFlag));
    ASSERT_TRUE(mapper.translate(child2, rxVa, cPhys, cFlag));
    EXPECT_NE(pPhys, cPhys);
    *static_cast<uint64_t*>(backend.physToVirt(pPhys)) = 0xCAFEBABE11112222ULL;
    EXPECT_EQ(*static_cast<uint64_t*>(backend.physToVirt(cPhys)), 0xAABBCCDDEEFF0011ULL);

    EXPECT_TRUE(space.destroyUserSpace(child2));
    EXPECT_TRUE(space.destroyUserSpace(child));
    EXPECT_TRUE(space.destroyUserSpace(parent));
    EXPECT_TRUE(backend.freeFrame(kRoot));
    EXPECT_EQ(backend.liveFrames, 0U);
}

TEST(UserSpaceTest, SharedRegionRefcountsAndRollsBackPartialMappings)
{
    MockCowUserPageBackend backend;
    SharedRegionTable<4U, 4U> regions;
    const uint64_t f0 = backend.allocateZeroedFrame();
    const uint64_t f1 = backend.allocateZeroedFrame();
    const uint64_t arr[2] { f0, f1 };
    uint64_t objId = 0ULL;
    ASSERT_TRUE(regions.createFromPages(arr, 2U, objId));
    EXPECT_EQ(regions.refCount(objId), 1U);
    ASSERT_TRUE(regions.retain(objId));
    EXPECT_EQ(regions.refCount(objId), 2U);
    EXPECT_FALSE(regions.release(objId, backend));
    EXPECT_EQ(regions.refCount(objId), 1U);
    EXPECT_TRUE(regions.release(objId, backend));
    EXPECT_EQ(regions.refCount(objId), 0U);
    EXPECT_EQ(backend.liveFrames, 0U);

    // Partial failure in mapSharedPhysArray rolls back newly mapped pages.
    const uint64_t kRoot = backend.allocateZeroedFrame();
    UserAddressSpace<MockCowUserPageBackend> space(backend);
    const uint64_t pml4 = space.create(kRoot);
    ASSERT_NE(pml4, 0ULL);
    const uint64_t s0      = backend.allocateZeroedFrame();
    const uint64_t badPhys = 0x5001ULL;
    const uint64_t sArr[2] { s0, badPhys };
    const SharedPhysArraySpec badSpec { kUserMmapBase, sArr, 2U, 2U, true, false, true };
    EXPECT_FALSE(space.mapSharedPhysArray(pml4, badSpec));
    EXPECT_EQ(space.countMappedLeaves(pml4, kUserMmapBase, 2U * kPageSize4K), 0ULL);
    EXPECT_TRUE(backend.freeFrame(s0));
    EXPECT_TRUE(space.destroyUserSpace(pml4));
    EXPECT_TRUE(backend.freeFrame(kRoot));
    EXPECT_EQ(backend.liveFrames, 0U);
}
