#pragma once

#include <stddef.h>
#include <stdint.h>

#ifndef VICTORIOS_ALLOW_UNSIGNED_WRAP
#if defined(__clang__)
#define VICTORIOS_ALLOW_UNSIGNED_WRAP [[clang::no_sanitize("unsigned-integer-overflow")]]
#else
#define VICTORIOS_ALLOW_UNSIGNED_WRAP
#endif
#endif

/// @brief Freestanding hash-table, binary-tree, and list search primitives for `search.h`.
namespace victorios::libc {

/// @brief Maximum entries in one fixed search table.
inline constexpr size_t kMaxSearchEntries = 256U;

/// @brief Search-table entry action codes for `twalk`.
/// @satisfies POSIX-2024-STR-001-05
enum class TwalkAction : uint8_t {
    /// @brief Pre-order visit.
    Preorder = 0U,
    /// @brief Post-order visit.
    Postorder = 1U,
    /// @brief End-order visit.
    Endorder = 2U,
    /// @brief Leaf visit.
    Leaf = 3U
};

/// @brief Compare function result: less than zero, zero, or greater than zero.
using SearchCmp = int (*)(const void*, const void*);

/// @brief Walk callback receiving node key, action, and depth.
using TwalkFn = void (*)(const void* key, TwalkAction action, int depth);

/// @brief Fixed-capacity open-addressing hash table with chaining via indices.
/// @satisfies POSIX-2024-STR-001-05
struct SearchHashTable {
    /// @brief Entry keys; nullptr marks an empty slot.
    const void* keys[kMaxSearchEntries] {};
    /// @brief Entry payloads parallel to keys.
    void* data[kMaxSearchEntries] {};
    /// @brief Active entry count.
    size_t count { 0U };
    /// @brief Hash function over a key.
    uint64_t (*hash)(const void*) { nullptr };
    /// @brief Key comparison function.
    SearchCmp cmp { nullptr };
};

/// @brief Fixed-capacity binary search tree node pool.
/// @satisfies POSIX-2024-STR-001-05
struct SearchTree {
    /// @brief Node keys; nullptr marks a free node.
    const void* keys[kMaxSearchEntries] {};
    /// @brief Node payloads.
    void* data[kMaxSearchEntries] {};
    /// @brief Left child index, or -1.
    int32_t left[kMaxSearchEntries] {};
    /// @brief Right child index, or -1.
    int32_t right[kMaxSearchEntries] {};
    /// @brief Parent index, or -1 for the root.
    int32_t parent[kMaxSearchEntries] {};
    /// @brief True when the node slot is allocated.
    bool used[kMaxSearchEntries] {};
    /// @brief Root index, or -1 when empty.
    int32_t root { -1 };
    /// @brief Key comparison function.
    SearchCmp cmp { nullptr };
};

/// @brief Compute a string hash (`FNV`-1a) for `key`.
/// @param key Null-terminated string key.
/// @return 64-bit hash value.
/// @satisfies POSIX-2024-STR-001-05
VICTORIOS_ALLOW_UNSIGNED_WRAP
constexpr uint64_t searchHashStr(const void* key) noexcept
{
    const char* s = static_cast<const char*>(key);
    if (s == nullptr)
        return 0ULL;
    uint64_t h = 1469598103934665603ULL;
    while (*s != '\0') {
        h ^= static_cast<uint64_t>(static_cast<unsigned char>(*s));
        h *= 1099511628211ULL;
        ++s;
    }
    return h;
}

/// @brief Default pointer-identity comparison for keys.
/// @param a First key.
/// @param b Second key.
/// @return Sign of the pointer difference.
/// @satisfies POSIX-2024-STR-001-05
inline int searchCmpPtr(const void* a, const void* b) noexcept
{
    const uintptr_t ua = __builtin_bit_cast(uintptr_t, a);
    const uintptr_t ub = __builtin_bit_cast(uintptr_t, b);
    return ua < ub ? -1 : (ua > ub ? 1 : 0);
}

/// @brief Insert or find an entry in a hash table.
/// @param t Target table.
/// @param key Entry key.
/// @param data Entry payload.
/// @param found Output true when the key already existed.
/// @param updateData True to replace the payload of an existing key (`ENTER` semantics).
/// @return Slot index, or -1 when full.
/// @satisfies POSIX-2024-STR-001-05
inline int32_t searchHashInsert(SearchHashTable& t, const void* key,
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores non-const data handle
    void* data, bool& found, bool updateData = true) noexcept
{
    found = false;
    if ((t.hash == nullptr) || (t.cmp == nullptr))
        return -1;
    const uint64_t h = t.hash(key);
    for (size_t probe = 0U; probe < kMaxSearchEntries; ++probe) {
        const size_t idx = static_cast<size_t>((h + probe) % kMaxSearchEntries);
        if (t.keys[idx] == nullptr) {
            if (t.count >= kMaxSearchEntries)
                return -1;
            t.keys[idx] = key;
            t.data[idx] = data;
            ++t.count;
            return static_cast<int32_t>(idx);
        }
        if (t.cmp(t.keys[idx], key) == 0) {
            found = true;
            if (updateData)
                t.data[idx] = data;
            return static_cast<int32_t>(idx);
        }
    }
    return -1;
}

/// @brief Look up a hash-table entry.
/// @param t Source table.
/// @param key Key to find.
/// @return Payload pointer, or nullptr when missing.
/// @satisfies POSIX-2024-STR-001-05
inline void* searchHashFind(const SearchHashTable& t, const void* key) noexcept
{
    if ((t.hash == nullptr) || (t.cmp == nullptr))
        return nullptr;
    const uint64_t h = t.hash(key);
    for (size_t probe = 0U; probe < kMaxSearchEntries; ++probe) {
        const size_t idx = static_cast<size_t>((h + probe) % kMaxSearchEntries);
        if (t.keys[idx] == nullptr)
            return nullptr;
        if (t.cmp(t.keys[idx], key) == 0)
            return t.data[idx];
    }
    return nullptr;
}

/// @brief Remove a hash-table entry.
/// @param t Target table.
/// @param key Key to remove.
/// @return True when an entry was removed.
/// @satisfies POSIX-2024-STR-001-05
inline bool searchHashDelete(SearchHashTable& t, const void* key) noexcept
{
    if ((t.hash == nullptr) || (t.cmp == nullptr))
        return false;
    const uint64_t h = t.hash(key);
    for (size_t probe = 0U; probe < kMaxSearchEntries; ++probe) {
        const size_t idx = static_cast<size_t>((h + probe) % kMaxSearchEntries);
        if (t.keys[idx] == nullptr)
            return false;
        if (t.cmp(t.keys[idx], key) == 0) {
            // Rehash the rest of the probe cluster so later lookups still hit.
            t.keys[idx] = nullptr;
            t.data[idx] = nullptr;
            --t.count;
            size_t next = (idx + 1U) % kMaxSearchEntries;
            while (t.keys[next] != nullptr) {
                const void* k = t.keys[next];
                void* d       = t.data[next];
                t.keys[next]  = nullptr;
                t.data[next]  = nullptr;
                --t.count;
                bool found = false;
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
                (void)searchHashInsert(t, k, d, found);
                next = (next + 1U) % kMaxSearchEntries;
            }
            return true;
        }
    }
    return false;
}

/// @brief Allocate a tree node from the pool.
/// @param t Target tree.
/// @return Node index, or -1 when full.
/// @satisfies POSIX-2024-STR-001-05
inline int32_t treeAlloc(SearchTree& t) noexcept
{
    for (size_t i = 0U; i < kMaxSearchEntries; ++i) {
        if (!t.used[i]) {
            t.used[i]   = true;
            t.keys[i]   = nullptr;
            t.data[i]   = nullptr;
            t.left[i]   = -1;
            t.right[i]  = -1;
            t.parent[i] = -1;
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

/// @brief Insert a key into a binary search tree, replacing the payload when present.
/// @param t Target tree.
/// @param key Entry key.
/// @param data Entry payload.
/// @return Node index, or -1 when full.
/// @satisfies POSIX-2024-STR-001-05
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores or mutates non-const data handle
inline int32_t treeInsert(SearchTree& t, const void* key, void* data) noexcept
{
    if (t.cmp == nullptr)
        return -1;
    if (t.root < 0) {
        const int32_t n = treeAlloc(t);
        if (n < 0)
            return -1;
        t.root    = n;
        t.keys[n] = key;
        t.data[n] = data;
        return n;
    }
    int32_t cur = t.root;
    for (;;) {
        const int c = t.cmp(key, t.keys[static_cast<size_t>(cur)]);
        if (c == 0) {
            t.data[static_cast<size_t>(cur)] = data;
            return cur;
        }
        const bool goLeft  = c < 0;
        const int32_t next = goLeft ? t.left[static_cast<size_t>(cur)] : t.right[static_cast<size_t>(cur)];
        if (next < 0) {
            const int32_t n = treeAlloc(t);
            if (n < 0)
                return -1;
            t.keys[n]   = key;
            t.data[n]   = data;
            t.parent[n] = cur;
            if (goLeft)
                t.left[static_cast<size_t>(cur)] = n;
            else
                t.right[static_cast<size_t>(cur)] = n;
            return n;
        }
        cur = next;
    }
}

/// @brief Find a key in a binary search tree.
/// @param t Source tree.
/// @param key Key to find.
/// @return Node index, or -1 when missing.
/// @satisfies POSIX-2024-STR-001-40
inline int32_t treeFind(const SearchTree& t, const void* key) noexcept
{
    if (t.cmp == nullptr)
        return -1;
    int32_t cur = t.root;
    while (cur >= 0) {
        const int c = t.cmp(key, t.keys[static_cast<size_t>(cur)]);
        if (c == 0)
            return cur;
        cur = c < 0 ? t.left[static_cast<size_t>(cur)] : t.right[static_cast<size_t>(cur)];
    }
    return -1;
}

/// @brief Walk the whole tree in order without recursion.
/// @param t Source tree.
/// @param fn Walk callback.
/// @satisfies POSIX-2024-STR-001-40
inline void treeWalk(const SearchTree& t, TwalkFn fn) noexcept
{
    if ((t.root < 0) || (fn == nullptr))
        return;
    struct WalkFrame {
        int32_t node;
        int depth;
        bool visitedLeft;
    };
    WalkFrame stack[kMaxSearchEntries] {};
    size_t sp   = 0U;
    int32_t cur = t.root;
    int depth   = 0;
    while ((cur >= 0) || (sp > 0U)) {
        while ((cur >= 0) && (sp < kMaxSearchEntries)) {
            stack[sp++] = WalkFrame { cur, depth, true };
            cur         = t.left[static_cast<size_t>(cur)];
            ++depth;
        }
        if (sp == 0U)
            break;
        const WalkFrame frame = stack[--sp];
        const size_t n        = static_cast<size_t>(frame.node);
        fn(t.keys[n], TwalkAction::Postorder, frame.depth);
        cur   = t.right[n];
        depth = frame.depth + 1;
    }
}

/// @brief Linear search over an array, returning the index of a match.
/// @param base Array base pointer.
/// @param count Element count.
/// @param size Element size in bytes.
/// @param key Key to compare.
/// @param cmp Comparison function.
/// @return Element index, or -1 when missing.
/// @satisfies POSIX-2024-STR-001-40
inline int64_t lsearchIdx(const void* base, size_t count, size_t size, const void* key, SearchCmp cmp) noexcept
{
    if ((base == nullptr) || (cmp == nullptr))
        return -1LL;
    const uint8_t* p = static_cast<const uint8_t*>(base);
    for (size_t i = 0U; i < count; ++i) {
        if (cmp(p + i * size, key) == 0)
            return static_cast<int64_t>(i);
    }
    return -1LL;
}

} // namespace victorios::libc
