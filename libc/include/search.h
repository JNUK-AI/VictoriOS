#ifndef _VICTORIOS_SEARCH_H
#define _VICTORIOS_SEARCH_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief `hsearch`/`tsearch` entry action for `ACTION`.
typedef enum {
    /// @brief Find an existing entry.
    FIND = 0,
    /// @brief Insert a new entry.
    ENTER = 1
} ACTION;

/// @brief `tsearch` walk action.
typedef enum {
    /// @brief Visit before children.
    preorder = 0,
    /// @brief Visit after children.
    postorder = 1,
    /// @brief Visit after all children of the subtree.
    endorder = 2,
    /// @brief Visit leaf nodes only.
    leaf = 3
} VISIT;

/// @brief Search-table entry returned by `hsearch`/`tsearch`.
typedef struct entry {
    /// @brief Null-terminated key string.
    char* key;
    /// @brief Associated payload pointer.
    void* data;
} ENTRY;

/// @brief Callback for `twalk`.
typedef void (*twalk_fn)(const void* nodep, VISIT which, int depth);

/// @brief Compare two keys for `tsearch` and friends.
typedef int (*tcmp_fn)(const void* a, const void* b);

/// @brief Create a hash table with `nel` entries.
/// @param nel Expected entry count.
/// @return Zero on success, or `-1` (with `errno = ENOMEM`).
int hcreate(size_t nel);

/// @brief Destroy the hash table.
void hdestroy(void);

/// @brief Search or insert an entry in the hash table.
/// @param item Entry with `key` set.
/// @param action `FIND` or `ENTER`.
/// @return Entry pointer on success, or `NULL` on failure.
ENTRY* hsearch(ENTRY item, ACTION action);

/// @brief Insert or find a key in the binary search tree.
/// @param key Key pointer.
/// @param datap Payload pointer.
/// @param compar Comparison function.
/// @return Node pointer on success, or `NULL` on failure.
void* tsearch(const void* key, void** rootp, tcmp_fn compar);

/// @brief Find a key in the binary search tree.
/// @param key Key pointer.
/// @param rootp Root pointer.
/// @param compar Comparison function.
/// @return Node pointer, or `NULL` when missing.
void* tfind(const void* key, void* const* rootp, tcmp_fn compar);

/// @brief Delete a key from the binary search tree.
/// @param key Key pointer.
/// @param rootp Root pointer.
/// @param compar Comparison function.
/// @return Zero on success, or `-1` when missing.
/// @brief Remove a node from a binary search tree.
/// @param key Key to remove.
/// @param rootp Root pointer (ignored; the global tree is used).
/// @param compar Comparison function.
/// @return The removed node payload, or `NULL` when missing.
void* tdelete(const void* key, void** rootp, tcmp_fn compar);

/// @brief Walk the binary search tree in order.
/// @param root Root pointer.
/// @param action Callback.
void twalk(const void* root, twalk_fn action);

/// @brief Destroy all tree nodes (payloads freed by caller).
/// @param root Root pointer.
/// @param freef Function applied to each node payload.
void tdestroy(void* root, void (*freef)(void* datap));

/// @brief Linear search for `key` in an array, appending when missing.
/// @param key Key pointer.
/// @param base Array base.
/// @param nelp Pointer to element count (updated on append).
/// @param size Element size in bytes.
/// @param compar Comparison function.
/// @return Pointer to the found or appended element.
void* lsearch(const void* key, void* base, size_t* nelp, size_t size,
    tcmp_fn compar);

/// @brief Linear search for `key` in an array without appending.
/// @param key Key pointer.
/// @param base Array base.
/// @param nelp Pointer to element count.
/// @param size Element size in bytes.
/// @param compar Comparison function.
/// @return Pointer to the element, or `NULL` when missing.
void* lfind(const void* key, const void* base, size_t* nelp, size_t size,
    tcmp_fn compar);

/// @brief Queue element for `insque`/`remque`.
struct qelem {
    /// @brief Forward link.
    struct qelem* q_forw;
    /// @brief Backward link.
    struct qelem* q_back;
    /// @brief Element payload.
    char q_data[1];
};

/// @brief Insert `elem` after `prev` in a queue.
/// @param elem Element to insert.
/// @param prev Predecessor element.
void insque(void* elem, void* prev);

/// @brief Remove `elem` from its queue.
/// @param elem Element to remove.
void remque(void* elem);

#ifdef __cplusplus
}
#endif

#endif
