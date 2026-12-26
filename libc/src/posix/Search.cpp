#include "victorios/libc/SearchOps.hpp"
#include "victorios/libc/StringOps.hpp"

#include <errno.h>
#include <search.h>
#include <string.h>

namespace {

/// @brief Global hash table backing `hsearch`/`hcreate`/`hdestroy`.
victorios::libc::SearchHashTable g_hash {};

/// @brief Global binary search tree root backing `tsearch` and friends.
victorios::libc::SearchTree g_tree {};

/// @brief String comparison for search keys.
/// @param a First key string.
/// @param b Second key string.
/// @return Sign of the lexicographic difference.
/// @satisfies POSIX-2024-STR-001-13
int strCmpWrap(const void* a, const void* b) noexcept
{
    return victorios::libc::strCmp(static_cast<const char*>(a), static_cast<const char*>(b));
}

/// @brief String hash adapter matching `SearchOps::searchHashStr`.
/// @param key Key string.
/// @return 64-bit hash.
/// @satisfies POSIX-2024-STR-001-13
uint64_t strHashWrap(const void* key) noexcept
{
    return victorios::libc::searchHashStr(key);
}

} // namespace

extern "C" {

/// @brief Create a hash table with `nel` expected entries.
/// @param nel Expected entry count.
/// @return Non-zero on success, or `0` with `errno = ENOMEM`.
/// @satisfies POSIX-2024-STR-001-13
int hcreate(size_t nel)
{
    if (nel > victorios::libc::kMaxSearchEntries) {
        errno = ENOMEM;
        return 0;
    }
    g_hash      = victorios::libc::SearchHashTable {};
    g_hash.hash = &strHashWrap;
    g_hash.cmp  = &strCmpWrap;
    return 1;
}

/// @brief Destroy the hash table.
/// @satisfies POSIX-2024-STR-001-13
void hdestroy(void)
{
    g_hash = victorios::libc::SearchHashTable {};
}

/// @brief Search or insert an entry in the global hash table.
/// @param item Entry with `key` set (`data` used on `ENTER`).
/// @param action `FIND` or `ENTER`.
/// @return Entry pointer on success, or `NULL` on failure.
/// @satisfies POSIX-2024-STR-001-13
ENTRY* hsearch(ENTRY item, ACTION action)
{
    if (item.key == nullptr || g_hash.hash == nullptr) {
        errno = EINVAL;
        return nullptr;
    }
    static ENTRY s_entry {};
    bool found = false;
    // POSIX `ENTER` on an existing key keeps the original data.
    const int32_t idx
        = victorios::libc::searchHashInsert(g_hash, item.key, action == ENTER ? item.data : nullptr, found, false);
    if (idx < 0) {
        errno = ENOMEM;
        return nullptr;
    }
    if (action == FIND && !found) {
        errno = ENOENT;
        return nullptr;
    }
    s_entry.key  = victorios::libc::unconstChar(static_cast<const char*>(g_hash.keys[static_cast<size_t>(idx)]));
    s_entry.data = g_hash.data[static_cast<size_t>(idx)];
    return &s_entry;
}

/// @brief Insert or find a key in the global binary search tree.
/// @param key Key string.
/// @param rootp Root pointer (ignored; the global tree is used).
/// @param compar Comparison function.
/// @return Node payload pointer, or `NULL` on failure.
/// @satisfies POSIX-2024-STR-001-13
void* tsearch(const void* key, void** rootp, tcmp_fn compar)
{
    (void)rootp;
    if (key == nullptr || compar == nullptr) {
        errno = EINVAL;
        return nullptr;
    }
    g_tree.cmp = compar;
    const int32_t n
        = victorios::libc::treeInsert(g_tree, key, victorios::libc::unconstByte(static_cast<const uint8_t*>(key)));
    if (n < 0) {
        errno = ENOMEM;
        return nullptr;
    }
    if (rootp != nullptr)
        *rootp = g_tree.root >= 0 ? victorios::libc::unconstByte(static_cast<const uint8_t*>(
                                        static_cast<const void*>(&g_tree.keys[static_cast<size_t>(g_tree.root)])))
                                  : nullptr;
    // POSIX: return the address of the stored key slot.
    return victorios::libc::unconstByte(
        static_cast<const uint8_t*>(static_cast<const void*>(&g_tree.keys[static_cast<size_t>(n)])));
}

/// @brief Find a key in the global binary search tree.
/// @param key Key string.
/// @param rootp Root pointer (ignored).
/// @param compar Comparison function.
/// @return Node payload pointer, or `NULL` when missing.
/// @satisfies POSIX-2024-STR-001-13
void* tfind(const void* key, void* const* rootp, tcmp_fn compar)
{
    (void)rootp;
    if (key == nullptr || compar == nullptr) {
        errno = EINVAL;
        return nullptr;
    }
    g_tree.cmp      = compar;
    const int32_t n = victorios::libc::treeFind(g_tree, key);
    return n < 0 ? nullptr
                 : victorios::libc::unconstByte(
                       static_cast<const uint8_t*>(static_cast<const void*>(&g_tree.keys[static_cast<size_t>(n)])));
}

/// @brief Unlink a tree node that has at most one child, transplanting the child.
/// @param t Search tree being edited.
/// @param n Node index to remove.
/// @return Index of the node that took `n`'s tree position (for parent lookup).
/// @satisfies POSIX-2024-STR-001-13
static int32_t treeUnlink(victorios::libc::SearchTree& t, int32_t n) noexcept
{
    const size_t idx    = static_cast<size_t>(n);
    const int32_t l     = t.left[idx];
    const int32_t r     = t.right[idx];
    const int32_t p     = t.parent[idx];
    const int32_t child = l >= 0 ? l : r;
    if (p >= 0) {
        if (t.left[static_cast<size_t>(p)] == n)
            t.left[static_cast<size_t>(p)] = child;
        else
            t.right[static_cast<size_t>(p)] = child;
    } else {
        t.root = child;
    }
    if (child >= 0)
        t.parent[static_cast<size_t>(child)] = p;
    t.used[idx]   = false;
    t.keys[idx]   = nullptr;
    t.data[idx]   = nullptr;
    t.left[idx]   = -1;
    t.right[idx]  = -1;
    t.parent[idx] = -1;
    return p;
}

/// @brief Delete a key from the global binary search tree.
/// @param key Key string.
/// @param rootp Root pointer; updated to the root key-slot address.
/// @param compar Comparison function.
/// @return Key-slot address of the removed node's parent, or `NULL` when missing.
/// @satisfies POSIX-2024-STR-001-13
void* tdelete(const void* key, void** rootp, tcmp_fn compar)
{
    if (key == nullptr || compar == nullptr) {
        errno = EINVAL;
        return nullptr;
    }
    g_tree.cmp      = compar;
    const int32_t n = victorios::libc::treeFind(g_tree, key);
    if (n < 0)
        return nullptr;
    const size_t idx = static_cast<size_t>(n);
    const int32_t l  = g_tree.left[idx];
    const int32_t r  = g_tree.right[idx];
    const int32_t p  = g_tree.parent[idx];
    int32_t retIdx   = p;
    if (l >= 0 && r >= 0) {
        // Two children: copy the in-order successor payload into this slot,
        // then unlink the successor (which has at most one child).
        int32_t s = r;
        while (g_tree.left[static_cast<size_t>(s)] >= 0)
            s = g_tree.left[static_cast<size_t>(s)];
        g_tree.keys[idx] = g_tree.keys[static_cast<size_t>(s)];
        g_tree.data[idx] = g_tree.data[static_cast<size_t>(s)];
        (void)treeUnlink(g_tree, s);
    } else {
        (void)treeUnlink(g_tree, n);
    }
    if (retIdx < 0)
        retIdx = g_tree.root >= 0 ? g_tree.root : n;
    if (rootp != nullptr)
        *rootp = g_tree.root >= 0 ? victorios::libc::unconstByte(static_cast<const uint8_t*>(
                                        static_cast<const void*>(&g_tree.keys[static_cast<size_t>(g_tree.root)])))
                                  : nullptr;
    // POSIX: return the address of the removed node's parent key slot.
    return victorios::libc::unconstByte(
        static_cast<const uint8_t*>(static_cast<const void*>(&g_tree.keys[static_cast<size_t>(retIdx)])));
}

/// @brief Walk adapter bridging `twalk_fn` onto `treeWalk`.
/// @satisfies POSIX-2024-STR-001-13
struct WalkBridge {
    /// @brief User callback.
    twalk_fn fn { nullptr };
};

/// @brief Static bridge instance for the current walk.
WalkBridge g_walkBridge {};

/// @brief Recursive full-order walk passing the address of each key slot.
/// @param node Current node index.
/// @param depth Current depth.
/// @satisfies POSIX-2024-STR-001-63
void walkFullRec(int32_t node, int depth) noexcept
{
    if (node < 0 || g_walkBridge.fn == nullptr)
        return;
    const size_t n      = static_cast<size_t>(node);
    const int32_t l     = g_tree.left[n];
    const int32_t r     = g_tree.right[n];
    const void* keySlot = &g_tree.keys[n];
    if (l < 0 && r < 0) {
        g_walkBridge.fn(keySlot, leaf, depth);
        return;
    }
    g_walkBridge.fn(keySlot, preorder, depth);
    walkFullRec(l, depth + 1);
    g_walkBridge.fn(keySlot, postorder, depth);
    walkFullRec(r, depth + 1);
    g_walkBridge.fn(keySlot, endorder, depth);
}

/// @brief Walk the global binary search tree in order.
/// @param root Root pointer (ignored).
/// @param action Callback.
/// @satisfies POSIX-2024-STR-001-63
void twalk(const void* root, twalk_fn action)
{
    (void)root;
    if (action == nullptr)
        return;
    g_walkBridge.fn = action;
    walkFullRec(g_tree.root, 0);
    g_walkBridge.fn = nullptr;
}

/// @brief Destroy all tree nodes.
/// @param root Root pointer (ignored).
/// @param freef Function applied to each payload.
/// @satisfies POSIX-2024-STR-001-63
void tdestroy(void* root, void (*freef)(void* datap))
{
    (void)root;
    if (freef != nullptr) {
        for (size_t i = 0U; i < victorios::libc::kMaxSearchEntries; ++i) {
            if (g_tree.used[i] && g_tree.data[i] != nullptr)
                freef(g_tree.data[i]);
        }
    }
    g_tree = victorios::libc::SearchTree {};
}

/// @brief Linear search with append (`lsearch`).
/// @param key Key to find.
/// @param base Array base.
/// @param nelp Element count pointer.
/// @param size Element size.
/// @param compar Comparison function.
/// @return Pointer to the element.
/// @satisfies POSIX-2024-STR-001-63
void* lsearch(const void* key, void* base, size_t* nelp, size_t size, tcmp_fn compar)
{
    if (key == nullptr || base == nullptr || nelp == nullptr || compar == nullptr || size == 0U) {
        errno = EINVAL;
        return nullptr;
    }
    const int64_t found = victorios::libc::lsearchIdx(base, *nelp, size, key, compar);
    uint8_t* p          = static_cast<uint8_t*>(base);
    if (found >= 0)
        return p + static_cast<size_t>(found) * size;
    void* elem = p + (*nelp) * size;
    (void)memmove(elem, key, size);
    ++(*nelp);
    return elem;
}

/// @brief Linear search without append (`lfind`).
/// @param key Key to find.
/// @param base Array base.
/// @param nelp Element count pointer.
/// @param size Element size.
/// @param compar Comparison function.
/// @return Pointer to the element, or `NULL`.
/// @satisfies POSIX-2024-STR-001-63
void* lfind(const void* key, const void* base, size_t* nelp, size_t size, tcmp_fn compar)
{
    if (key == nullptr || base == nullptr || nelp == nullptr || compar == nullptr || size == 0U) {
        errno = EINVAL;
        return nullptr;
    }
    const int64_t found = victorios::libc::lsearchIdx(base, *nelp, size, key, compar);
    if (found < 0)
        return nullptr;
    return victorios::libc::unconstByte(static_cast<const uint8_t*>(base)) + static_cast<size_t>(found) * size;
}

/// @brief Insert `elem` after `prev` in a queue.
/// @param elem Element to insert.
/// @param prev Predecessor element.
/// @satisfies POSIX-2024-STR-001-63
void insque(void* elem, void* prev)
{
    auto* e = static_cast<qelem*>(elem);
    auto* p = static_cast<qelem*>(prev);
    if (e == nullptr)
        return;
    if (p == nullptr) {
        e->q_forw = nullptr;
        e->q_back = nullptr;
        return;
    }
    auto* next = p->q_forw;
    e->q_forw  = next;
    e->q_back  = p;
    p->q_forw  = e;
    if (next != nullptr)
        next->q_back = e;
}

/// @brief Remove `elem` from its queue.
/// @param elem Element to remove.
/// @satisfies POSIX-2024-STR-001-63
void remque(void* elem)
{
    auto* e = static_cast<qelem*>(elem);
    if (e == nullptr)
        return;
    if (e->q_forw != nullptr)
        e->q_forw->q_back = e->q_back;
    if (e->q_back != nullptr)
        e->q_back->q_forw = e->q_forw;
    e->q_forw = nullptr;
    e->q_back = nullptr;
}

} // namespace
