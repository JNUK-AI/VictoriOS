#include "ironduke/boot/GptPartitionLocator.hpp"
#include "ironduke/cow/BTreeNodeWire.hpp"
#include "ironduke/disk/DiskGeometry.hpp"
#include "ironduke/disk/SuperblockRing.hpp"
#include "ironduke/disk/SuperblockWire.hpp"

#include <cstdio>
#include <cstring>
#include <stdint.h>
#include <string>
#include <vector>

namespace {

constexpr uint64_t kPartFirstLba  = 64ULL;
constexpr uint64_t kPartBlocks    = 1024ULL;
constexpr uint64_t kTotalLbas     = kPartFirstLba + (kPartBlocks * 8ULL) + 64ULL;
constexpr uint64_t kSubvolTreeBlk = 20ULL;
constexpr uint64_t kRootBlk9      = 21ULL;
constexpr uint64_t kRootBlk10     = 22ULL;
constexpr uint64_t kRootBlk11     = 23ULL;

void writeBlock(std::vector<uint8_t>& img, uint64_t fsBlockIdx, const ironduke::disk::BlockBuffer& blk)
{
    const size_t off = static_cast<size_t>((kPartFirstLba + (fsBlockIdx * 8ULL)) * 512ULL);
    std::memcpy(img.data() + off, blk.bytes, sizeof(blk.bytes));
}

bool makeLeafNode(uint64_t subvolId, uint64_t gen, uint64_t blockIdx, ironduke::disk::BlockBuffer& outBlk,
    ironduke::security::Digest256& outDigest)
{
    ironduke::cow::BTreeNode node {};
    node.header.magic        = ironduke::cow::kBTreeMagic;
    node.header.version      = ironduke::cow::kBTreeNodeVersion;
    node.header.level        = ironduke::cow::kBTreeLeafLevel;
    node.header.entryCount   = 0U;
    node.header.subvolumeId  = subvolId;
    node.header.generation   = gen;
    node.header.nodeBlockIdx = blockIdx;
    return ironduke::cow::encodeNode(node, outBlk, &outDigest);
}

bool populateSubvolTree(std::vector<uint8_t>& img, const std::string& mode)
{
    ironduke::disk::BlockBuffer root9 {}, root10 {}, root11 {}, treeBlk {};
    ironduke::security::Digest256 dig9 {}, dig10 {}, dig11 {}, treeDig {};
    if (!makeLeafNode(9ULL, 4ULL, kRootBlk9, root9, dig9) || !makeLeafNode(10ULL, 5ULL, kRootBlk10, root10, dig10)
        || !makeLeafNode(11ULL, 6ULL, kRootBlk11, root11, dig11)) {
        return false;
    }
    ironduke::cow::BTreeNode tree {};
    tree.header.magic        = ironduke::cow::kBTreeMagic;
    tree.header.version      = ironduke::cow::kBTreeNodeVersion;
    tree.header.level        = ironduke::cow::kBTreeLeafLevel;
    tree.header.entryCount   = 3U;
    tree.header.subvolumeId  = 0ULL;
    tree.header.generation   = 6ULL;
    tree.header.nodeBlockIdx = kSubvolTreeBlk;
    tree.entries[0]          = { { 0ULL, 9ULL }, { kRootBlk9, 4ULL, dig9 } };
    tree.entries[1]          = { { 0ULL, 10ULL }, { kRootBlk10, 5ULL, dig10 } };
    tree.entries[2]          = { { 0ULL, 11ULL }, { kRootBlk11, 6ULL, dig11 } };
    if (!ironduke::cow::encodeNode(tree, treeBlk, &treeDig)) {
        return false;
    }
    if ((mode == "corrupt-trial") || (mode == "corrupt-all")) {
        root11.bytes[0] ^= 0xFFU;
    }
    if (mode == "corrupt-all") {
        root10.bytes[0] ^= 0xFFU;
        root9.bytes[0] ^= 0xFFU;
    }
    writeBlock(img, kSubvolTreeBlk, treeBlk);
    writeBlock(img, kRootBlk9, root9);
    writeBlock(img, kRootBlk10, root10);
    writeBlock(img, kRootBlk11, root11);

    ironduke::disk::SuperblockRingSlots slots {};
    if (!ironduke::disk::computeRingSlots(ironduke::disk::VolumeGeometry { kPartBlocks }, slots)) {
        return false;
    }
    ironduke::disk::SuperblockHeader sb {};
    sb.generation         = 6ULL;
    sb.totalBlocks        = kPartBlocks;
    sb.subvolumeTreeRoot  = kSubvolTreeBlk;
    sb.activeBootSubvolId = 10ULL;
    std::memcpy(sb.subvolumeTreeRootDigest, treeDig.bytes, sizeof(treeDig.bytes));
    ironduke::disk::BlockBuffer sbBlk {};
    if (!ironduke::disk::encodeSuperblock(sb, sbBlk)) {
        return false;
    }
    for (uint32_t s = 0U; s < ironduke::disk::kRingSlotCount; ++s) {
        writeBlock(img, slots.slots[s], sbBlk);
    }
    return true;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 3) {
        std::fprintf(stderr, "Usage: %s <healthy|corrupt-trial|corrupt-all> <output.img>\n", argv[0]);
        return 2;
    }
    const std::string mode(argv[1]);
    const char* const outPath = argv[2];
    std::vector<uint8_t> img(static_cast<size_t>(kTotalLbas * 512ULL), 0U);

    ironduke::boot::GptPartitionSpan span {};
    span.typeGuid   = ironduke::boot::ironDukeTypeGuid();
    span.uniqueGuid = { { 0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U, 0x77U, 0x88U, 0x99U, 0xAAU, 0xBBU, 0xCCU, 0xDDU,
        0xEEU, 0xFFU, 0x01U } };
    span.firstLba   = kPartFirstLba;
    span.lastLba    = kPartFirstLba + (kPartBlocks * 8ULL) - 1ULL;

    uint8_t gptHeader[ironduke::boot::kGptSectorBytes] {};
    uint8_t gptEntries[ironduke::boot::kMaxGptEntries * ironduke::boot::kGptEntryBytes] {};
    ironduke::boot::buildGptTableWire(&span, 1U, kTotalLbas - 34ULL, gptHeader, gptEntries);
    std::memcpy(img.data() + 512U, gptHeader, sizeof(gptHeader));
    std::memcpy(img.data() + 1024U, gptEntries, sizeof(gptEntries));

    if (!populateSubvolTree(img, mode)) {
        std::fprintf(stderr, "Failed to encode Iron Duke GPT boot image\n");
        return 1;
    }
    std::FILE* fp = std::fopen(outPath, "wb");
    if ((fp == nullptr) || (std::fwrite(img.data(), 1U, img.size(), fp) != img.size()) || (std::fclose(fp) != 0)) {
        std::fprintf(stderr, "Failed to write %s\n", outPath);
        return 1;
    }
    return 0;
}
