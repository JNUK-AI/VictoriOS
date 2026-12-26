#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Page-mapped heap allocator primitives for in-tree `libc`.
namespace victorios::libc {

/// @brief Minimum payload alignment in bytes (`16` bytes for System V `AMD64`).
inline constexpr size_t kHeapAlign = 16U;

/// @brief Default arena mapping size in bytes (`128` kB).
inline constexpr size_t kArenaBytes = 131072U;

/// @brief Threshold above which allocations use direct page mappings (`64` kB).
inline constexpr size_t kLargeThreshold = 65536U;

/// @brief Virtual memory page size in bytes (`4` kB).
inline constexpr size_t kPageBytes = 4096U;

/// @brief Maximum `size_t` sentinel for overflow checks.
inline constexpr size_t kMaxSizeValue = ~static_cast<size_t>(0U);

/// @brief Non-canonical sentinel tagging over-aligned sub-allocations.
inline constexpr uint64_t kAlignedMagic = 0xDEAD5AFE0000A116ULL;

/// @brief Non-canonical tombstone marking a freed over-aligned sub-allocation.
inline constexpr uint64_t kAlignedFreedMagic = 0xDEAD5AFEFFFF0000ULL;

/// @brief Concept defining virtual page mapping and unmapping for `HeapAllocator`.
/// @tparam T Concrete page mapper type.
template <typename T>
concept PageMapper = requires(T mapper, void* ptr, size_t bytes) {
    { mapper.mapPages(bytes) } -> victorios::types::SameAs<void*>;
    { mapper.unmapPages(ptr, bytes) } -> victorios::types::SameAs<void>;
};

/// @brief Segregated boundary-tag coalescing heap allocator backed by a `PageMapper`.
/// @tparam Mapper Page mapper satisfying `PageMapper`.
/// @satisfies POSIX-2024-C17-001-101
template <PageMapper Mapper> class HeapAllocator {
public:
    /// @brief Construct a `HeapAllocator` bound to `mapper`.
    /// @param mapper Reference to underlying page mapping backend.
    explicit HeapAllocator(Mapper& mapper) noexcept
        : mapper_(mapper)
    {
    }

    /// @brief Allocate at least `size` bytes with `16`-byte alignment.
    /// @param size Requested payload byte count.
    /// @return Aligned payload pointer, or `nullptr` on failure.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void* allocate(size_t size) noexcept
    {
        const size_t req = alignUp(size == 0U ? kHeapAlign : size, kHeapAlign);
        if (req < size)
            return nullptr;

        if (req > kLargeThreshold)
            return allocateDirect(req);

        BlockHeader* block = findFreeBlock(req);
        if (block == nullptr) {
            if (!growArena()) {
                // No arena can grow; map exactly what is needed instead.
                return allocateDirect(req);
            }
            block = findFreeBlock(req);
            if (block == nullptr)
                return allocateDirect(req);
        }

        unlinkFree(block);
        splitIfNeeded(block, req);
        setAllocated(block, true);
        return payloadOf(block);
    }

    /// @brief Allocate zero-initialised storage for `nmemb` elements of `size` bytes.
    /// @param nmemb Element count.
    /// @param size Byte size per element.
    /// @return Zeroed payload pointer, or `nullptr` on overflow or failure.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void* allocateZeroed(size_t nmemb, size_t size) noexcept
    {
        if ((nmemb != 0U) && (size > kMaxSizeValue / nmemb))
            return nullptr;
        const size_t total = nmemb * size;
        void* ptr          = allocate(total);
        if (ptr == nullptr)
            return nullptr;
        auto* bytes         = static_cast<uint8_t*>(ptr);
        const size_t actual = usableSize(ptr);
        for (size_t i = 0U; i < actual; ++i)
            bytes[i] = 0U;
        return ptr;
    }

    /// @brief Resize an existing allocation to `newSize` bytes.
    /// @param ptr Existing allocation pointer, or `nullptr`.
    /// @param newSize Requested new payload byte count.
    /// @return Resized payload pointer, or `nullptr` when freed or failed.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void* reallocate(void* ptr, size_t newSize) noexcept
    {
        if (ptr == nullptr)
            return allocate(newSize);
        if (newSize == 0U) {
            deallocate(ptr);
            return nullptr;
        }
        if (findDirectIndex(ptr) < 0) {
            if (!isValidArenaPointer(ptr))
                return nullptr;
            if (isAlignedSubBlock(ptr))
                return reallocateAlignedSubBlock(ptr, newSize);
        }

        BlockHeader* block = headerOf(ptr);
        if (!isAllocated(block))
            return nullptr;
        const size_t oldCap = payloadSize(block);
        const size_t req    = alignUp(newSize, kHeapAlign);
        if (req < newSize)
            return nullptr;
        if (!isDirect(block) && tryResizeInPlace(block, oldCap, req))
            return ptr;

        void* next = allocate(newSize);
        if (next == nullptr)
            return nullptr;
        copyBytesRaw(next, ptr, oldCap < newSize ? oldCap : newSize);
        deallocate(ptr);
        return next;
    }

    /// @brief Release a previously allocated pointer, coalescing adjacent free blocks.
    /// @param ptr Pointer returned by `allocate`, `allocateZeroed`, `reallocate`, or `alignedAllocate`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
            return;
        const int dirIdx = findDirectIndex(ptr);
        if (dirIdx >= 0) {
            deallocateDirect(dirIdx);
            return;
        }
        if (!isValidArenaPointer(ptr))
            return;
        if (isAlignedSubBlock(ptr)) {
            deallocateAlignedSubBlock(ptr);
            return;
        }
        BlockHeader* block = headerOf(ptr);
        if (!isAllocated(block) || isDirect(block))
            return;
        setAllocated(block, false);
        linkFree(coalesceNeighbors(block));
    }

    /// @brief Allocate `size` bytes aligned to `alignment` (power of two `>= sizeof(void*)`).
    /// @param outPtr Output pointer receiving allocated address on success.
    /// @param alignment Required alignment in bytes.
    /// @param size Requested payload byte count.
    /// @return Zero on success, `22` (`EINVAL`) on invalid alignment, or `12` (`ENOMEM`) on failure.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int alignedAllocate(void** outPtr, size_t alignment, size_t size) noexcept
    {
        if (outPtr == nullptr)
            return 22;
        if ((alignment < sizeof(void*)) || ((alignment & (alignment - 1U)) != 0U))
            return 22;
        if (alignment <= kHeapAlign) {
            void* ptr = allocate(size);
            if (ptr == nullptr)
                return 12;
            *outPtr = ptr;
            return 0;
        }
        const size_t extra = alignment + sizeof(AlignedPrefix);
        if (size > kMaxSizeValue - extra)
            return 12;
        void* raw = allocate(size + extra);
        if (raw == nullptr)
            return 12;
        const uintptr_t base        = ptrToAddr(raw) + sizeof(AlignedPrefix);
        const uintptr_t alignedAddr = (base + alignment - 1U) & ~(alignment - 1U);
        auto* prefix                = addrToPtr<AlignedPrefix>(alignedAddr - sizeof(AlignedPrefix));
        prefix->rawPtr              = raw;
        prefix->requestedSize       = size;
        prefix->magic               = kAlignedMagic;
        headerOf(raw)->sizeAndFlags |= kFlagHasAlignedSub;
        *outPtr = addrToPtr<void>(alignedAddr);
        return 0;
    }

    /// @brief Query usable byte capacity of an allocated pointer.
    /// @param ptr Pointer returned by this allocator.
    /// @return Usable payload bytes, or `0` for `nullptr`.
    size_t usableSize(const void* ptr) const noexcept
    {
        if (ptr == nullptr)
            return 0U;
        const int dirIdx = findDirectIndex(ptr);
        if (dirIdx >= 0)
            return payloadSize(directBlocks_[dirIdx].block);
        if (!isValidArenaPointer(ptr))
            return 0U;
        if (isAlignedSubBlock(ptr))
            return alignedPrefixOf(ptr)->requestedSize;
        const BlockHeader* block = headerOf(ptr);
        return isAllocated(block) ? payloadSize(block) : 0U;
    }

private:
    /// @brief Flag bit indicating an allocated block.
    static constexpr size_t kFlagAllocated = 1U << 0U;
    /// @brief Flag bit indicating a direct `mapPages` allocation.
    static constexpr size_t kFlagDirect = 1U << 1U;
    /// @brief Flag bit indicating the final block inside an arena.
    static constexpr size_t kFlagLast = 1U << 2U;
    /// @brief Flag bit indicating this block owns an over-aligned sub-allocation.
    static constexpr size_t kFlagHasAlignedSub = 1U << 3U;
    /// @brief Bitmask clearing low 4 flag bits from `sizeAndFlags`.
    static constexpr size_t kSizeMask = ~static_cast<size_t>(0xFU);

    /// @brief Boundary-tag header preceding every arena or direct block payload.
    /// @satisfies POSIX-2024-C17-001-101
    struct alignas(kHeapAlign) BlockHeader {
        /// @brief Payload size in upper bits and block state flags in low 3 bits.
        size_t sizeAndFlags { 0U };
        /// @brief Total byte size of preceding physical block, or mapped bytes for direct blocks.
        size_t prevPhysSize { 0U };
        /// @brief Previous free-list node when unallocated.
        BlockHeader* prevFree { nullptr };
        /// @brief Next free-list node when unallocated.
        BlockHeader* nextFree { nullptr };
    };

    /// @brief Metadata placed immediately before an over-aligned payload pointer.
    /// @satisfies POSIX-2024-C17-001-101
    struct AlignedPrefix {
        /// @brief Original pointer returned by `allocate`.
        void* rawPtr { nullptr };
        /// @brief Requested payload byte count.
        size_t requestedSize { 0U };
        /// @brief Sentinel magic (`kAlignedMagic`) placed last before user payload.
        uint64_t magic { 0ULL };
    };

    static_assert(sizeof(BlockHeader) == 32U, "BlockHeader must remain 32 bytes");
    static_assert(sizeof(AlignedPrefix) == 24U, "AlignedPrefix must remain 24 bytes");

    /// @brief Align `value` upward to `align`.
    /// @param value Input size.
    /// @param align Power-of-two alignment.
    /// @return Aligned size value.
    static constexpr size_t alignUp(size_t value, size_t align) noexcept
    {
        return (value + align - 1U) & ~(align - 1U);
    }

    /// @brief Convert a pointer to its integer address representation.
    /// @param ptr Input pointer.
    /// @return Integer address value.
    static uintptr_t ptrToAddr(const void* ptr) noexcept
    {
        return __builtin_bit_cast(uintptr_t, ptr);
    }

    /// @brief Convert an integer address back to a typed pointer.
    /// @tparam T Target pointee type.
    /// @param addr Integer address value.
    /// @return Typed pointer to `addr`.
    template <typename T> static T* addrToPtr(uintptr_t addr) noexcept
    {
        return __builtin_bit_cast(T*, addr);
    }

    /// @brief Verify `ptr` lies in a tracked arena and is not a freed aligned sub-block.
    /// @param ptr Candidate user pointer.
    /// @return True when `ptr` points into a valid arena allocation.
    bool isValidArenaPointer(const void* ptr) const noexcept
    {
        if (!arenaOverflow_ && !isInTrackedArena(ptr, sizeof(BlockHeader)))
            return false;
        if (((ptrToAddr(ptr) & (sizeof(void*) - 1U)) == 0U) && (alignedPrefixOf(ptr)->magic == kAlignedFreedMagic))
            return false;
        return true;
    }

    /// @brief Reallocate an over-aligned sub-block into a new allocation.
    /// @param ptr Existing over-aligned payload pointer.
    /// @param newSize Requested new payload byte count.
    /// @return Newly allocated payload pointer, or `nullptr` on failure.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void* reallocateAlignedSubBlock(void* ptr, size_t newSize) noexcept
    {
        const AlignedPrefix* prefix = alignedPrefixOf(ptr);
        const size_t copyBytes      = prefix->requestedSize < newSize ? prefix->requestedSize : newSize;
        void* next                  = allocate(newSize);
        if (next == nullptr)
            return nullptr;
        copyBytesRaw(next, ptr, copyBytes);
        deallocate(ptr);
        return next;
    }

    /// @brief Attempt to shrink or grow `block` in place without moving data.
    /// @param block Allocated arena block header.
    /// @param oldCap Current payload byte capacity.
    /// @param req Aligned requested payload byte count.
    /// @return True when resized in place.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool tryResizeInPlace(BlockHeader* block, size_t oldCap, size_t req) noexcept
    {
        if (req <= oldCap) {
            splitIfNeeded(block, req);
            return true;
        }
        if (isLast(block))
            return false;
        BlockHeader* next = nextPhys(block);
        if (isAllocated(next) || ((oldCap + sizeof(BlockHeader) + payloadSize(next)) < req))
            return false;
        unlinkFree(next);
        const size_t mergedPayload = oldCap + sizeof(BlockHeader) + payloadSize(next);
        const bool nextLast        = isLast(next);
        setSizeAndFlags(block, mergedPayload, true, false, nextLast);
        if (!nextLast)
            nextPhys(block)->prevPhysSize = blockSize(block);
        splitIfNeeded(block, req);
        return true;
    }

    /// @brief Unmap a direct page-mapped allocation at slot `dirIdx`.
    /// @param dirIdx Active index in `directBlocks_`.
    void deallocateDirect(int dirIdx) noexcept
    {
        BlockHeader* block      = directBlocks_[dirIdx].block;
        const size_t totalBytes = directBlocks_[dirIdx].totalBytes;
        directBlocks_[dirIdx]   = DirectEntry {};
        if (directCount_ > 0U)
            --directCount_;
        setAllocated(block, false);
        mapper_.unmapPages(block, totalBytes);
    }

    /// @brief Release an over-aligned sub-block and its backing raw allocation.
    /// @param ptr Over-aligned payload pointer.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void deallocateAlignedSubBlock(void* ptr) noexcept
    {
        AlignedPrefix* prefix = alignedPrefixMutOf(ptr);
        void* raw             = prefix->rawPtr;
        prefix->rawPtr        = nullptr;
        prefix->magic         = kAlignedFreedMagic;
        if (raw != nullptr) {
            BlockHeader* rawHdr = headerOf(raw);
            rawHdr->sizeAndFlags &= ~kFlagHasAlignedSub;
            deallocate(raw);
        }
    }

    /// @brief Merge a newly freed block with adjacent free physical blocks.
    /// @param block Newly freed block header.
    /// @return Resulting coalesced free block header.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    BlockHeader* coalesceNeighbors(BlockHeader* block) noexcept
    {
        if (!isLast(block)) {
            BlockHeader* next = nextPhys(block);
            if (!isAllocated(next)) {
                unlinkFree(next);
                const size_t merged = payloadSize(block) + sizeof(BlockHeader) + payloadSize(next);
                const bool nextLast = isLast(next);
                setSizeAndFlags(block, merged, false, false, nextLast);
                if (!nextLast)
                    nextPhys(block)->prevPhysSize = blockSize(block);
            }
        }
        if (block->prevPhysSize != 0U) {
            BlockHeader* prev = prevPhys(block);
            if (!isAllocated(prev)) {
                unlinkFree(prev);
                const size_t merged = payloadSize(prev) + sizeof(BlockHeader) + payloadSize(block);
                const bool curLast  = isLast(block);
                setSizeAndFlags(prev, merged, false, false, curLast);
                if (!curLast)
                    nextPhys(prev)->prevPhysSize = blockSize(prev);
                block = prev;
            }
        }
        return block;
    }

    /// @brief Recover the `BlockHeader` immediately preceding payload `ptr`.
    /// @param ptr User payload pointer.
    /// @return Preceding `BlockHeader` pointer.
    static BlockHeader* headerOf(const void* ptr) noexcept
    {
        return addrToPtr<BlockHeader>(ptrToAddr(ptr) - sizeof(BlockHeader));
    }

    /// @brief Compute the payload pointer immediately following `block`.
    /// @param block Block header pointer.
    /// @return Payload base pointer.
    static void* payloadOf(BlockHeader* block) noexcept
    {
        return addrToPtr<void>(ptrToAddr(block) + sizeof(BlockHeader));
    }

    /// @brief Test whether `ptr` carries a valid over-aligned `AlignedPrefix` tag.
    /// @param ptr User payload pointer.
    /// @return True when `ptr` belongs to a live over-aligned sub-block.
    static bool isAlignedSubBlock(const void* ptr) noexcept
    {
        const uintptr_t addr = ptrToAddr(ptr);
        if ((addr <= sizeof(AlignedPrefix)) || ((addr & (sizeof(void*) - 1U)) != 0U))
            return false;
        const AlignedPrefix* prefix = alignedPrefixOf(ptr);
        if ((prefix->magic != kAlignedMagic) || (prefix->rawPtr == nullptr))
            return false;
        const uintptr_t rawAddr = ptrToAddr(prefix->rawPtr);
        if ((rawAddr >= addr) || ((rawAddr & (kHeapAlign - 1U)) != 0U) || ((addr - rawAddr) < sizeof(AlignedPrefix))
            || (rawAddr <= sizeof(BlockHeader))) {
            return false;
        }
        const BlockHeader* rawHdr = headerOf(prefix->rawPtr);
        if (!isAllocated(rawHdr) || ((rawHdr->sizeAndFlags & kFlagHasAlignedSub) == 0U))
            return false;
        const size_t cap    = payloadSize(rawHdr);
        const size_t offset = static_cast<size_t>(addr - rawAddr);
        return (offset <= cap) && (prefix->requestedSize <= cap - offset);
    }

    /// @brief Return the `AlignedPrefix` metadata preceding over-aligned `ptr`.
    /// @param ptr Over-aligned payload pointer.
    /// @return Preceding `AlignedPrefix` pointer.
    static const AlignedPrefix* alignedPrefixOf(const void* ptr) noexcept
    {
        return addrToPtr<const AlignedPrefix>(ptrToAddr(ptr) - sizeof(AlignedPrefix));
    }

    /// @brief Return mutable `AlignedPrefix` metadata preceding over-aligned `ptr`.
    /// @param ptr Mutable over-aligned payload pointer.
    /// @return Mutable preceding `AlignedPrefix` pointer.
    static AlignedPrefix* alignedPrefixMutOf(void* ptr) noexcept
    {
        return addrToPtr<AlignedPrefix>(ptrToAddr(ptr) - sizeof(AlignedPrefix));
    }

    /// @brief Extract usable payload byte size from `block`.
    /// @param block Block header pointer.
    /// @return Usable payload bytes.
    static size_t payloadSize(const BlockHeader* block) noexcept
    {
        return block->sizeAndFlags & kSizeMask;
    }

    /// @brief Compute total physical byte size of `block` including header.
    /// @param block Block header pointer.
    /// @return Total block size in bytes.
    static size_t blockSize(const BlockHeader* block) noexcept
    {
        return sizeof(BlockHeader) + payloadSize(block);
    }

    /// @brief Test whether `block` is currently allocated.
    /// @param block Block header pointer.
    /// @return True when allocated.
    static bool isAllocated(const BlockHeader* block) noexcept
    {
        return (block->sizeAndFlags & kFlagAllocated) != 0U;
    }

    /// @brief Test whether `block` uses a direct page mapping.
    /// @param block Block header pointer.
    /// @return True when direct-mapped.
    static bool isDirect(const BlockHeader* block) noexcept
    {
        return (block->sizeAndFlags & kFlagDirect) != 0U;
    }

    /// @brief Test whether `block` is the final physical block in its arena.
    /// @param block Block header pointer.
    /// @return True when last in arena.
    static bool isLast(const BlockHeader* block) noexcept
    {
        return (block->sizeAndFlags & kFlagLast) != 0U;
    }

    /// @brief Update the allocated flag bit on `block`.
    /// @param block Block header pointer.
    /// @param allocated New allocated state.
    static void setAllocated(BlockHeader* block, bool allocated) noexcept
    {
        if (allocated)
            block->sizeAndFlags = block->sizeAndFlags | kFlagAllocated;
        else
            block->sizeAndFlags = block->sizeAndFlags & ~kFlagAllocated;
    }

    /// @brief Encode payload size and state flags into `block`.
    /// @param block Block header pointer.
    /// @param payloadBytes Usable payload byte size.
    /// @param allocated Allocated flag.
    /// @param direct Direct-mapping flag.
    /// @param last Final-block-in-arena flag.
    static void setSizeAndFlags(
        BlockHeader* block, size_t payloadBytes, bool allocated, bool direct, bool last) noexcept
    {
        size_t flags = 0U;
        if (allocated)
            flags |= kFlagAllocated;
        if (direct)
            flags |= kFlagDirect;
        if (last)
            flags |= kFlagLast;
        block->sizeAndFlags = (payloadBytes & kSizeMask) | flags;
    }

    /// @brief Return the next adjacent physical block inside the arena.
    /// @param block Block header pointer.
    /// @return Next physical `BlockHeader` pointer.
    static BlockHeader* nextPhys(BlockHeader* block) noexcept
    {
        return addrToPtr<BlockHeader>(ptrToAddr(block) + blockSize(block));
    }

    /// @brief Return the preceding adjacent physical block inside the arena.
    /// @param block Block header pointer.
    /// @return Preceding physical `BlockHeader` pointer.
    static BlockHeader* prevPhys(BlockHeader* block) noexcept
    {
        return addrToPtr<BlockHeader>(ptrToAddr(block) - block->prevPhysSize);
    }

    /// @brief Copy `count` raw bytes from `src` to `dst`.
    /// @param dst Destination buffer.
    /// @param src Source buffer.
    /// @param count Number of bytes to copy.
    static void copyBytesRaw(void* dst, const void* src, size_t count) noexcept
    {
        if (count > 0U)
            __builtin_memcpy(dst, src, count);
    }

    /// @brief Maximum tracked arena mappings before falling back to unbounded checks.
    static constexpr size_t kMaxTrackedArenas = 256U;
    /// @brief Maximum concurrent direct page-mapped allocations tracked by `HeapAllocator`.
    static constexpr size_t kMaxTrackedDirect = 256U;

    /// @brief Tracking record for one active direct page-mapped allocation.
    /// @satisfies POSIX-2024-C17-001-101
    struct DirectEntry {
        /// @brief Returned payload pointer (`payloadOf(block)`).
        void* payload { nullptr };
        /// @brief Underlying mapped `BlockHeader` base pointer.
        BlockHeader* block { nullptr };
        /// @brief Mapped byte span passed to `unmapPages`.
        size_t totalBytes { 0U };
    };

    /// @brief Check whether `ptr` lies inside a tracked `kArenaBytes` arena after `prefixBytes`.
    /// @param ptr Candidate user pointer.
    /// @param prefixBytes Required preceding bytes inside the arena.
    /// @return True when `ptr` falls inside one mapped arena.
    bool isInTrackedArena(const void* ptr, size_t prefixBytes) const noexcept
    {
        const uintptr_t addr = ptrToAddr(ptr);
        for (size_t i = 0U; i < arenaCount_; ++i) {
            const uintptr_t base = arenaBases_[i];
            if ((addr >= base + prefixBytes) && (addr < base + kArenaBytes))
                return true;
        }
        return false;
    }

    /// @brief Locate the `directBlocks_` slot owning `ptr`.
    /// @param ptr Candidate user payload pointer.
    /// @return Active `directBlocks_` index, or `-1` when absent.
    int findDirectIndex(const void* ptr) const noexcept
    {
        if ((directCount_ == 0U) || (ptr == nullptr))
            return -1;
        for (size_t i = 0U; i < kMaxTrackedDirect; ++i) {
            if (directBlocks_[i].payload == ptr)
                return static_cast<int>(i);
        }
        return -1;
    }

    /// @brief Map dedicated pages for a large allocation exceeding `kLargeThreshold`.
    /// @param reqPayload Aligned payload byte count.
    /// @return Mapped payload pointer, or `nullptr` on failure.
    void* allocateDirect(size_t reqPayload) noexcept
    {
        int freeSlot = -1;
        for (size_t i = 0U; i < kMaxTrackedDirect; ++i) {
            if (directBlocks_[i].payload == nullptr) {
                freeSlot = static_cast<int>(i);
                break;
            }
        }
        if (freeSlot < 0)
            return nullptr;
        const size_t needed = sizeof(BlockHeader) + reqPayload;
        if (needed < reqPayload)
            return nullptr;
        const size_t totalBytes = alignUp(needed, kPageBytes);
        if (totalBytes < needed)
            return nullptr;
        void* mem = mapper_.mapPages(totalBytes);
        if (mem == nullptr)
            return nullptr;
        auto* block = static_cast<BlockHeader*>(mem);
        setSizeAndFlags(block, totalBytes - sizeof(BlockHeader), true, true, true);
        block->prevPhysSize     = totalBytes;
        block->prevFree         = nullptr;
        block->nextFree         = nullptr;
        void* payload           = payloadOf(block);
        directBlocks_[freeSlot] = DirectEntry { payload, block, totalBytes };
        ++directCount_;
        return payload;
    }

    /// @brief Map a new `kArenaBytes` arena and link it into the free list.
    /// @return True when a new arena is mapped.
    bool growArena() noexcept
    {
        void* mem = mapper_.mapPages(kArenaBytes);
        if (mem == nullptr)
            return false;
        if (arenaCount_ < kMaxTrackedArenas)
            arenaBases_[arenaCount_++] = ptrToAddr(mem);
        else
            arenaOverflow_ = true;
        auto* block = static_cast<BlockHeader*>(mem);
        setSizeAndFlags(block, kArenaBytes - sizeof(BlockHeader), false, false, true);
        block->prevPhysSize = 0U;
        linkFree(block);
        return true;
    }

    /// @brief Find the first free block with at least `reqPayload` bytes.
    /// @param reqPayload Aligned payload byte count.
    /// @return Matching free block header, or `nullptr`.
    BlockHeader* findFreeBlock(size_t reqPayload) const noexcept
    {
        for (BlockHeader* cur = freeHead_; cur != nullptr; cur = cur->nextFree) {
            if (payloadSize(cur) >= reqPayload)
                return cur;
        }
        return nullptr;
    }

    /// @brief Insert `block` at the head of the doubly-linked free list.
    /// @param block Free block header pointer.
    void linkFree(BlockHeader* block) noexcept
    {
        block->prevFree = nullptr;
        block->nextFree = freeHead_;
        if (freeHead_ != nullptr)
            freeHead_->prevFree = block;
        freeHead_ = block;
    }

    /// @brief Remove `block` from the doubly-linked free list.
    /// @param block Free block header pointer.
    void unlinkFree(BlockHeader* block) noexcept
    {
        if (block->prevFree != nullptr) {
            if (block->prevFree->nextFree != block)
                return;
            block->prevFree->nextFree = block->nextFree;
        } else {
            if (freeHead_ != block)
                return;
            freeHead_ = block->nextFree;
        }
        if (block->nextFree != nullptr) {
            if (block->nextFree->prevFree != block)
                return;
            block->nextFree->prevFree = block->prevFree;
        }
        block->prevFree = nullptr;
        block->nextFree = nullptr;
    }

    /// @brief Split `block` into `reqPayload` and a trailing free block when large enough.
    /// @param block Candidate block header.
    /// @param reqPayload Aligned payload byte count kept in `block`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void splitIfNeeded(BlockHeader* block, size_t reqPayload) noexcept
    {
        const size_t curPayload = payloadSize(block);
        const size_t minSplit   = reqPayload + sizeof(BlockHeader) + kHeapAlign;
        if (curPayload < minSplit)
            return;

        const bool wasLast      = isLast(block);
        const size_t remPayload = curPayload - reqPayload - sizeof(BlockHeader);
        setSizeAndFlags(block, reqPayload, isAllocated(block), false, false);

        BlockHeader* rem = nextPhys(block);
        setSizeAndFlags(rem, remPayload, false, false, wasLast);
        rem->prevPhysSize = blockSize(block);
        if (!wasLast)
            nextPhys(rem)->prevPhysSize = blockSize(rem);
        linkFree(rem);
    }

    /// @brief Underlying virtual page mapping backend.
    Mapper& mapper_;
    /// @brief Head of the doubly-linked free block list.
    BlockHeader* freeHead_ { nullptr };
    /// @brief Base virtual addresses of active `kArenaBytes` arenas.
    uintptr_t arenaBases_[kMaxTrackedArenas] {};
    /// @brief Count of tracked arena bases in `arenaBases_`.
    size_t arenaCount_ { 0U };
    /// @brief Set when arena count exceeds `kMaxTrackedArenas`.
    bool arenaOverflow_ { false };
    /// @brief Active direct page-mapped allocation registry preventing unmapped double-free faults.
    DirectEntry directBlocks_[kMaxTrackedDirect] {};
    /// @brief Count of occupied slots in `directBlocks_` for constant-time empty lookup.
    size_t directCount_ { 0U };
};

} // namespace victorios::libc
