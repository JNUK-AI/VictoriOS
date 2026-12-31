#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/UnveilTable.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::vfs {

namespace {

/// @brief Maximum distinct caller badges tracked by the `VFS` `unveil` table.
constexpr size_t kMaxUnveilCallers = 32U;

/// @brief Per-caller `unveil` subtree capability table entry inside `vfs.elf`.
/// @satisfies VICTORIOS-MAC-002-02
struct CallerUnveilSlot {
    /// @brief Immutable caller capability badge (`0` means unused slot).
    uint64_t badge { 0ULL };
    /// @brief Bounded subtree capability rules for this caller.
    victorios::fs::UnveilTable table {};
};

/// @brief Return the singleton caller `unveil` slot array owned by `vfs.elf`.
/// @return Pointer to static caller slot array.
/// @satisfies VICTORIOS-MAC-002-02
CallerUnveilSlot* unveilSlots() noexcept
{
    static CallerUnveilSlot slots[kMaxUnveilCallers] {};
    return slots;
}

/// @brief Find or allocate an `unveil` slot for `badge`.
/// @param badge Immutable caller badge.
/// @param create True to claim an empty slot when absent.
/// @return Slot pointer, or `nullptr` when absent or full.
/// @satisfies VICTORIOS-MAC-002-02
CallerUnveilSlot* findUnveilSlot(uint64_t badge, bool create) noexcept
{
    CallerUnveilSlot* const slots = unveilSlots();
    CallerUnveilSlot* freeSlot    = nullptr;
    for (size_t i = 0U; i < kMaxUnveilCallers; ++i) {
        if (slots[i].badge == badge) {
            return &slots[i];
        }
        if ((freeSlot == nullptr) && (slots[i].badge == 0ULL)) {
            freeSlot = &slots[i];
        }
    }
    if (create && (freeSlot != nullptr)) {
        freeSlot->badge = badge;
        freeSlot->table = victorios::fs::UnveilTable {};
        return freeSlot;
    }
    return nullptr;
}

} // namespace

/// @brief Handle `VfsOp::Unveil` adding one subtree rule or locking `badge`'s table when `rights == 0`.
/// @param badge Immutable caller capability badge.
/// @param path Path prefix string view (empty locks the table).
/// @param rights Requested `UnveilRights` bitmask (`0` with empty path locks).
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-MAC-002-02
int64_t handleVfsUnveil(uint64_t badge, victorios::types::StringView path, uint8_t rights) noexcept
{
    if (badge == 0ULL) {
        return victorios::abi::kErrInvalidArg;
    }
    CallerUnveilSlot* slot = findUnveilSlot(badge, true);
    if (slot == nullptr) {
        return victorios::abi::kErrNoMem;
    }
    if (path.empty() && (rights == 0U)) {
        victorios::fs::lockUnveilTable(slot->table);
        return 0LL;
    }
    return victorios::fs::addUnveilRule(slot->table, path, rights) ? 0LL : victorios::abi::kErrPerm;
}

/// @brief Check caller `unveil` subtree permissions before resolving `path`.
/// @param badge Immutable caller capability badge.
/// @param path Candidate absolute path.
/// @param reqRights Required `UnveilRights` bitmask.
/// @param symlinkDepth Current symlink hop count.
/// @return Zero when permitted, or `kErrPerm` when denied by locked `unveil` rules.
/// @satisfies VICTORIOS-MAC-002-02
int64_t checkCallerUnveilPath(
    uint64_t badge, victorios::types::StringView path, uint8_t reqRights, uint32_t symlinkDepth) noexcept
{
    const CallerUnveilSlot* slot = findUnveilSlot(badge, false);
    if (slot == nullptr) {
        return 0LL;
    }
    return victorios::fs::checkUnveilAccess(slot->table, path, reqRights, symlinkDepth) ? 0LL
                                                                                        : victorios::abi::kErrPerm;
}

/// @brief Clear all `unveil` state belonging to a terminated caller badge.
/// @param badge Immutable caller capability badge.
/// @satisfies VICTORIOS-MAC-002-02
void clearCallerUnveilState(uint64_t badge) noexcept
{
    CallerUnveilSlot* slot = findUnveilSlot(badge, false);
    if (slot != nullptr) {
        slot->badge = 0ULL;
        slot->table = victorios::fs::UnveilTable {};
    }
}

} // namespace victorios::vfs
