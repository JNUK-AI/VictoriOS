#pragma once

#include "victorios/mm/Zeroize.hpp"
#include "victorios/types/Freestanding.hpp"
#include "victorios/types/Ownership.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::mm {

/// @brief Minimum alignment in bytes for every KernelHeap allocation.
inline constexpr size_t kHeapAlignment = 16U;

/// @brief Page size in bytes requested from HeapPageProvider.
inline constexpr size_t kHeapPageSize = 4096U;

/// @brief Concept that maps new virtual 4 kB pages for KernelHeap expansion.
template <typename T>
concept HeapPageProvider = requires(T& provider, uint64_t virtualAddress) {
    { provider.mapHeapPage(virtualAddress) } -> victorios::types::SameAs<bool>;
};

/// @brief Concept-parameterized free-list dynamic allocator for kernel objects.
/// @tparam Provider Page mapper satisfying HeapPageProvider.
/// @satisfies VICTORIOS-SEC-RES-001
template <HeapPageProvider Provider> class KernelHeap {
public:
    /// @brief Construct a KernelHeap bound to a virtual page provider.
    /// @param provider Provider instance that backs heap growth with mapped pages.
    explicit constexpr KernelHeap(Provider& provider) noexcept
        : m_provider(provider)
    {
    }

    /// @brief Initialise the heap virtual address window and map its first 4 kB page.
    /// @param heapBase 4 kB-aligned virtual base address of the heap.
    /// @param maxPages Maximum number of 4 kB pages that the heap can map.
    /// @return True when the initial page maps cleanly, or false on invalid parameters.
    bool initialize(uint64_t heapBase, size_t maxPages) noexcept
    {
        if ((heapBase == 0ULL) || ((heapBase & (kHeapPageSize - 1U)) != 0ULL) || (maxPages == 0U))
            return false;

        m_baseAddress = heapBase;
        m_maxPages    = maxPages;
        m_mappedPages = 0U;
        m_head        = nullptr;
        m_tail        = nullptr;

        return expandByPages(1U);
    }

    /// @brief Deleter functor returning KernelHeap objects to their owning heap.
    /// @tparam T Managed object type or `void`.
    /// @satisfies VICTORIOS-SEC-RES-001
    template <typename T> struct HeapDeleter {
        /// @brief Owning KernelHeap instance that releases the allocation.
        KernelHeap* heap { nullptr };

        /// @brief Destroy non-void objects and deallocate their backing heap block.
        /// @param ptr Pointer allocated from `heap`, or `nullptr`.
        void operator()(T* ptr) const noexcept
        {
            if ((ptr == nullptr) || (heap == nullptr))
                return;
            if constexpr (!victorios::types::IsSame<T, void>::value)
                ptr->~T();
            (void)heap->deallocate(ptr);
        }
    };

    /// @brief Exclusive owning pointer bound to this KernelHeap instance.
    /// @tparam T Managed object type or `void`.
    template <typename T> using OwnedPtr = victorios::types::UniquePtr<T, HeapDeleter<T>>;

    /// @brief Allocate at least bytes of aligned memory wrapped in an owning UniquePtr.
    /// @param bytes Requested payload size in bytes.
    /// @return Owning pointer managing the block, or an empty pointer on failure.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    [[nodiscard]] OwnedPtr<void> allocateOwned(size_t bytes) noexcept
    {
        return OwnedPtr<void>(allocate(bytes), HeapDeleter<void> { this });
    }

    /// @brief Construct one `T` object directly inside heap memory under UniquePtr ownership.
    /// @tparam T Object type with alignment at most kHeapAlignment.
    /// @tparam Args Constructor argument types forwarded to `T`.
    /// @param args Constructor arguments forwarded to `T`.
    /// @return Owning pointer managing the new object, or an empty pointer on failure.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    template <typename T, typename... Args> [[nodiscard]] OwnedPtr<T> createUnique(Args&&... args) noexcept
    {
        static_assert(alignof(T) <= kHeapAlignment, "Type alignment exceeds kHeapAlignment");
        void* raw = allocate(sizeof(T));
        if (raw == nullptr)
            return OwnedPtr<T>(nullptr, HeapDeleter<T> { this });
        T* obj = new (raw, victorios::types::PlacementTag {}) T(victorios::types::forward<Args>(args)...);
        return OwnedPtr<T>(obj, HeapDeleter<T> { this });
    }

    /// @brief Allocate at least bytes of 16-byte aligned memory from the kernel heap.
    /// @param bytes Requested payload size in bytes.
    /// @return Aligned pointer to usable heap memory, or nullptr on exhaustion or zero size.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void* allocate(size_t bytes) noexcept
    {
        if ((m_head == nullptr) || (bytes == 0U) || (bytes > (SIZE_MAX - (kHeapAlignment - 1U))))
            return nullptr;

        const size_t alignedSize = alignUp(bytes);
        if (alignedSize > (SIZE_MAX - sizeof(BlockHeader) - (kHeapPageSize - 1U)))
            return nullptr;
        BlockHeader* block = findFreeBlock(alignedSize);
        if (block == nullptr) {
            const size_t needed      = alignedSize + sizeof(BlockHeader);
            const size_t pagesNeeded = (needed / kHeapPageSize) + ((needed % kHeapPageSize) != 0U ? 1U : 0U);
            if (!expandByPages(pagesNeeded))
                return nullptr;
            block = findFreeBlock(alignedSize);
            if (block == nullptr)
                return nullptr;
        }

        splitBlockIfLarge(block, alignedSize);
        block->isFree = false;
        return static_cast<uint8_t*>(static_cast<void*>(block)) + sizeof(BlockHeader);
    }

    /// @brief Return a previously allocated pointer to the heap and coalesce free neighbours.
    /// @param ptr Pointer previously returned by allocate().
    /// @return True when the block belonged to this heap and was freed, or false otherwise.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates heap blocks and coalesces
    bool deallocate(void* ptr) noexcept // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - raw ptr cast
    {
        if ((m_head == nullptr) || (ptr == nullptr))
            return false;

        const uintptr_t addr  = __builtin_bit_cast(uintptr_t, ptr);
        const uintptr_t start = static_cast<uintptr_t>(m_baseAddress);
        const uintptr_t end   = start + m_mappedPages * kHeapPageSize;
        if ((addr < start + sizeof(BlockHeader)) || (addr >= end))
            return false;

        BlockHeader* target = __builtin_bit_cast(BlockHeader*, static_cast<uintptr_t>(addr - sizeof(BlockHeader)));
        for (BlockHeader* cur = m_head; cur != nullptr; cur = cur->next) {
            if (cur == target) {
                if (cur->isFree)
                    return false;
                zeroizeBytes(static_cast<uint8_t*>(static_cast<void*>(cur)) + sizeof(BlockHeader), cur->payloadSize);
                cur->isFree = true;
                coalesce();
                return true;
            }
        }
        return false;
    }

    /// @brief Return the count of 4 kB pages currently mapped for this heap.
    /// @return Mapped page count.
    size_t mappedPages() const noexcept
    {
        return m_mappedPages;
    }

    /// @brief Return total payload bytes currently held by allocated blocks.
    /// @return Sum of allocated block payload bytes.
    size_t usedBytes() const noexcept
    {
        size_t total = 0U;
        for (const BlockHeader* cur = m_head; cur != nullptr; cur = cur->next) {
            if (!cur->isFree)
                total += cur->payloadSize;
        }
        return total;
    }

private:
    /// @brief Metadata header placed immediately before each heap allocation payload.
    /// @satisfies VICTORIOS-SEC-RES-001
    struct alignas(kHeapAlignment) BlockHeader {
        /// @brief Payload size in bytes excluding this BlockHeader.
        size_t payloadSize;
        /// @brief True when this block is free for allocation.
        bool isFree;
        /// @brief Next contiguous block in the heap linked list.
        BlockHeader* next;
    };

    static_assert(sizeof(BlockHeader) % kHeapAlignment == 0U, "BlockHeader must preserve 16-byte alignment");

    /// @brief Align a byte size upward to a 16-byte boundary.
    /// @param size Input size in bytes.
    /// @return Aligned size greater than or equal to size.
    static constexpr size_t alignUp(size_t size) noexcept
    {
        return (size + kHeapAlignment - 1U) & ~(kHeapAlignment - 1U);
    }

    /// @brief Find the first free block with at least requiredBytes of payload space.
    /// @param requiredBytes Aligned payload size in bytes.
    /// @return Pointer to a suitable BlockHeader, or nullptr when none fits.
    BlockHeader* findFreeBlock(size_t requiredBytes) const noexcept
    {
        for (BlockHeader* cur = m_head; cur != nullptr; cur = cur->next) {
            if (cur->isFree && (cur->payloadSize >= requiredBytes))
                return cur;
        }
        return nullptr;
    }

    /// @brief Split an oversized free block into an allocated prefix and a trailing free block.
    /// @param block Free block large enough for requiredBytes.
    /// @param requiredBytes Aligned payload size needed by the caller.
    void splitBlockIfLarge(BlockHeader* block, size_t requiredBytes) noexcept
    {
        const size_t minSplitRemainder = sizeof(BlockHeader) + kHeapAlignment;
        if (block->payloadSize < requiredBytes + minSplitRemainder)
            return;

        auto* nextBlock = static_cast<BlockHeader*>(
            static_cast<void*>(static_cast<uint8_t*>(static_cast<void*>(block)) + sizeof(BlockHeader) + requiredBytes));
        nextBlock->payloadSize = block->payloadSize - requiredBytes - sizeof(BlockHeader);
        nextBlock->isFree      = true;
        nextBlock->next        = block->next;

        block->payloadSize = requiredBytes;
        block->next        = nextBlock;
        if (m_tail == block)
            m_tail = nextBlock;
    }

    /// @brief Merge adjacent free blocks across the heap list to reduce fragmentation.
    void coalesce() noexcept
    {
        BlockHeader* cur = m_head;
        while ((cur != nullptr) && (cur->next != nullptr)) {
            if (cur->isFree && cur->next->isFree) {
                BlockHeader* absorbed = cur->next;
                cur->payloadSize += sizeof(BlockHeader) + absorbed->payloadSize;
                cur->next = absorbed->next;
                if (m_tail == absorbed)
                    m_tail = cur;
            } else {
                cur = cur->next;
            }
        }
    }

    /// @brief Map additional contiguous 4 kB pages and append them as free heap space.
    /// @param pageCount Number of new 4 kB pages to map.
    /// @return True when all requested pages map cleanly, or false on limit or provider failure.
    bool expandByPages(size_t pageCount) noexcept
    {
        if ((pageCount == 0U) || (m_mappedPages + pageCount > m_maxPages))
            return false;

        const uint64_t newStart = m_baseAddress + static_cast<uint64_t>(m_mappedPages) * kHeapPageSize;
        for (size_t i = 0U; i < pageCount; ++i) {
            const uint64_t pageVirt = newStart + static_cast<uint64_t>(i) * kHeapPageSize;
            if (!m_provider.mapHeapPage(pageVirt)) {
                if constexpr (requires(Provider& p, uint64_t va) { p.unmapHeapPage(va); }) {
                    for (size_t r = 0U; r < i; ++r) {
                        m_provider.unmapHeapPage(newStart + static_cast<uint64_t>(r) * kHeapPageSize);
                    }
                }
                return false;
            }
        }

        const size_t addedBytes = pageCount * kHeapPageSize;
        m_mappedPages += pageCount;

        BlockHeader* freshBlock = __builtin_bit_cast(BlockHeader*, static_cast<uintptr_t>(newStart));
        freshBlock->payloadSize = addedBytes - sizeof(BlockHeader);
        freshBlock->isFree      = true;
        freshBlock->next        = nullptr;

        if (m_head == nullptr) {
            m_head = freshBlock;
            m_tail = freshBlock;
        } else {
            m_tail->next = freshBlock;
            m_tail       = freshBlock;
            coalesce();
        }
        return true;
    }

    /// @brief Page mapper backend that supplies heap backing pages.
    Provider& m_provider;
    /// @brief Virtual base address of the managed heap region.
    uint64_t m_baseAddress { 0ULL };
    /// @brief Maximum allowed page count for this heap.
    size_t m_maxPages { 0U };
    /// @brief Count of currently mapped 4 kB pages.
    size_t m_mappedPages { 0U };
    /// @brief First block header in the heap list.
    BlockHeader* m_head { nullptr };
    /// @brief Last block header in the heap list.
    BlockHeader* m_tail { nullptr };
};

/// @brief Mask or unmask a kernel heap freelist pointer using secret and slot address mixing.
/// @param ptr Raw or masked freelist pointer address.
/// @param secret Per-boot random masking key.
/// @param slotAddr Address of the freelist slot storing `ptr`.
/// @return Involution-masked pointer value.
/// @satisfies VICTORIOS-MM-004-01
constexpr uint64_t maskFreelistPtr(uint64_t ptr, uint64_t secret, uint64_t slotAddr) noexcept
{
    const uint64_t mixed = (secret ^ (slotAddr * 0x9E3779B97F4A7C15ULL));
    return ptr ^ (mixed ^ (mixed >> 32U));
}

/// @brief Bounded capacity of the kernel heap delayed-free quarantine ring.
/// @satisfies VICTORIOS-MM-004-01
inline constexpr size_t kHeapQuarantineCapacity = 16U;

/// @brief Bounded `FIFO` quarantine ring delaying reuse of freed kernel heap blocks.
/// @satisfies VICTORIOS-MM-004-01
struct HeapQuarantineRing {
    /// @brief Queued freed block addresses.
    uint64_t slots[kHeapQuarantineCapacity] {};
    /// @brief Oldest occupied slot index.
    size_t head { 0U };
    /// @brief Next insertion slot index.
    size_t tail { 0U };
    /// @brief Count of currently quarantined entries.
    size_t count { 0U };
};

/// @brief Push a freed block address into `ring`, returning any evicted oldest address.
/// @param ring Mutable kernel heap quarantine ring.
/// @param addr Freed block address (must be non-zero).
/// @param evictedOut Output evicted address when full, or `0`.
/// @return True when queued cleanly.
/// @satisfies VICTORIOS-MM-004-01
constexpr bool quarantinePush(HeapQuarantineRing& ring, uint64_t addr, uint64_t& evictedOut) noexcept
{
    evictedOut = 0ULL;
    if (addr == 0ULL) {
        return false;
    }
    if (ring.count == kHeapQuarantineCapacity) {
        evictedOut            = ring.slots[ring.head];
        ring.slots[ring.head] = 0ULL;
        ring.head             = (ring.head + 1U) % kHeapQuarantineCapacity;
        --ring.count;
    }
    ring.slots[ring.tail] = addr;
    ring.tail             = (ring.tail + 1U) % kHeapQuarantineCapacity;
    ++ring.count;
    return true;
}

/// @brief Pop the oldest quarantined kernel heap address for reclamation.
/// @param ring Mutable kernel heap quarantine ring.
/// @param addrOut Output oldest address, or `0` when empty.
/// @return True when an address was popped.
/// @satisfies VICTORIOS-MM-004-01
constexpr bool quarantineDrain(HeapQuarantineRing& ring, uint64_t& addrOut) noexcept
{
    addrOut = 0ULL;
    if (ring.count == 0U) {
        return false;
    }
    addrOut               = ring.slots[ring.head];
    ring.slots[ring.head] = 0ULL;
    ring.head             = (ring.head + 1U) % kHeapQuarantineCapacity;
    --ring.count;
    return true;
}

/// @brief Select a bounded randomised slot index in `[0, freeCount)`.
/// @param entropy Per-allocation entropy value.
/// @param freeCount Number of available free slots.
/// @return Selected index in `[0, freeCount)`, or `0` when empty.
/// @satisfies VICTORIOS-MM-004-01
constexpr size_t selectRandomSlot(uint64_t entropy, size_t freeCount) noexcept
{
    if (freeCount == 0U) {
        return 0U;
    }
    return static_cast<size_t>(entropy % static_cast<uint64_t>(freeCount));
}

} // namespace victorios::mm
