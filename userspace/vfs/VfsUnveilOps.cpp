#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/UnveilTable.hpp"
#include "victorios/fs/VfsCore.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::vfs {

namespace {

/// @brief Maximum distinct caller badges tracked by the `VFS` `unveil` table.
constexpr size_t kMaxUnveilCallers = 32U;

/// @brief Per-caller `unveil` subtree capability table entry inside `vfs.elf`.
/// @satisfies VICTORIOS-MAC-002-02
struct CallerUnveilSlot {
    /// @brief Immutable caller key (`callerPid` when non-zero, else IPC badge).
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
/// @param badge Immutable caller key.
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

/// @brief Read a bounded path slice from `posixBuf.data`.
/// @param buf Shared IPC transfer buffer.
/// @param len Requested byte length.
/// @return Bounded `StringView` slice.
/// @satisfies VICTORIOS-MAC-002-02
victorios::types::StringView readAuxPath(const victorios::ipc::SharedIpcBuffer& buf, uint64_t len) noexcept
{
    const size_t cap = victorios::ipc::kIpcPathMax - 1U;
    const size_t lim = (len < cap) ? static_cast<size_t>(len) : cap;
    size_t n         = 0U;
    while ((n < lim) && (buf.data[n] != 0U)) {
        ++n;
    }
    return victorios::types::StringView(static_cast<const char*>(static_cast<const void*>(buf.data)), n);
}

} // namespace

/// @brief Handle `VfsOp::Unveil` adding one subtree rule or locking `badge`'s table when `rights == 0`.
/// @param badge Immutable caller key.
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
/// @param badge Immutable caller key.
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

/// @brief Clear all `unveil` state belonging to a terminated caller key.
/// @param badge Immutable caller key.
/// @satisfies VICTORIOS-MAC-002-02
void clearCallerUnveilState(uint64_t badge) noexcept
{
    CallerUnveilSlot* slot = findUnveilSlot(badge, false);
    if (slot != nullptr) {
        slot->badge = 0ULL;
        slot->table = victorios::fs::UnveilTable {};
    }
}

/// @brief Clone an active parent `unveil` table onto a newly forked child caller key.
/// @param parentKey Parent caller key.
/// @param childKey Child caller key.
/// @return Zero on success or when parent has no active table, or `kErrNoMem` when full.
/// @satisfies VICTORIOS-MAC-002-02
int64_t cloneCallerUnveilState(uint64_t parentKey, uint64_t childKey) noexcept
{
    const CallerUnveilSlot* parent = findUnveilSlot(parentKey, false);
    if (parent == nullptr) {
        return 0LL;
    }
    CallerUnveilSlot* child = findUnveilSlot(childKey, true);
    if (child == nullptr) {
        return victorios::abi::kErrNoMem;
    }
    child->table = parent->table;
    return 0LL;
}

/// @brief Enforce active `unveil` rules for `VfsOp::Open` requests before resolution.
/// @param callerKey Effective caller key.
/// @param req Incoming IPC request message.
/// @param posixBuf Shared IPC transfer buffer carrying the path argument.
/// @return Zero when permitted, or `kErrPerm` when denied.
/// @satisfies VICTORIOS-MAC-002-02
int64_t enforceOpenUnveil(
    uint64_t callerKey, const victorios::abi::IpcMessage& req, const victorios::ipc::SharedIpcBuffer& posixBuf) noexcept
{
    using victorios::fs::UnveilRights;
    const unsigned int rBit = static_cast<unsigned int>(UnveilRights::Read);
    const unsigned int wBit = static_cast<unsigned int>(UnveilRights::Write);
    const unsigned int cBit = static_cast<unsigned int>(UnveilRights::Create);
    const uint32_t flags    = static_cast<uint32_t>(req.regs[1]);
    const uint32_t acc      = flags & 3U;
    unsigned int need       = (acc != victorios::fs::kOpenWriteOnly) ? rBit : 0U;
    if ((acc != victorios::fs::kOpenReadOnly) || ((flags & victorios::fs::kOpenTrunc) != 0U)) {
        need |= wBit;
    }
    if ((flags & victorios::fs::kOpenCreate) != 0U) {
        need |= cBit;
    }
    const victorios::types::StringView p0
        = victorios::ipc::readPathFromBuffer(posixBuf, static_cast<size_t>(req.regs[0]));
    return checkCallerUnveilPath(callerKey, p0, static_cast<uint8_t>(need), 0U);
}

/// @brief Enforce active `unveil` rules for two-path `VfsOp` requests (`Symlink`, `Rename`, `Link`).
/// @param callerKey Effective caller key.
/// @param op Two-path VFS opcode.
/// @param req Incoming IPC request message.
/// @param posixBuf Shared IPC transfer buffer carrying both path arguments.
/// @return Zero when permitted, or `kErrPerm` when denied.
/// @satisfies VICTORIOS-MAC-002-05
int64_t enforceTwoPathUnveil(uint64_t callerKey, victorios::ipc::VfsOp op, const victorios::abi::IpcMessage& req,
    const victorios::ipc::SharedIpcBuffer& posixBuf) noexcept
{
    using victorios::fs::UnveilRights;
    using victorios::ipc::VfsOp;
    const unsigned int rBit = static_cast<unsigned int>(UnveilRights::Read);
    const unsigned int wBit = static_cast<unsigned int>(UnveilRights::Write);
    const unsigned int cBit = static_cast<unsigned int>(UnveilRights::Create);
    const uint8_t rwcBits   = static_cast<uint8_t>(rBit | wBit | cBit);
    const uint8_t p0Need    = (op == VfsOp::Rename) ? rwcBits : static_cast<uint8_t>(rBit);
    const victorios::types::StringView p0
        = victorios::ipc::readPathFromBuffer(posixBuf, static_cast<size_t>(req.regs[0]));
    const bool checkP0 = (op != VfsOp::Symlink) || (!p0.empty() && (p0[0] == '/'));
    if (checkP0 && (checkCallerUnveilPath(callerKey, p0, p0Need, 0U) != 0LL)) {
        return victorios::abi::kErrPerm;
    }
    return checkCallerUnveilPath(callerKey, readAuxPath(posixBuf, req.regs[1]), rwcBits, 0U);
}

/// @brief Return required `UnveilRights` bitmask for single-path `VfsOp` requests, or zero when unlisted.
/// @param op Incoming VFS opcode.
/// @return Required rights mask, or zero when `op` uses custom handling.
/// @satisfies VICTORIOS-MAC-002-05
uint8_t lookupSimpleUnveilRights(victorios::ipc::VfsOp op) noexcept
{
    using victorios::fs::UnveilRights;
    using victorios::ipc::VfsOp;
    const uint8_t rBit = static_cast<uint8_t>(UnveilRights::Read);
    const uint8_t wBit = static_cast<uint8_t>(UnveilRights::Write);
    const uint8_t wcBit
        = static_cast<uint8_t>(static_cast<unsigned int>(wBit) | static_cast<unsigned int>(UnveilRights::Create));
    const struct SimpleOpRule {
        VfsOp op;
        uint8_t need;
    } kSimpleOps[] = {
        { VfsOp::Stat, rBit },
        { VfsOp::Lstat, rBit },
        { VfsOp::Readlink, rBit },
        { VfsOp::SetChroot, rBit },
        { VfsOp::Mkdir, wcBit },
        { VfsOp::Mkfifo, wcBit },
        { VfsOp::Unlink, wcBit },
        { VfsOp::Rmdir, wcBit },
        { VfsOp::Chmod, wBit },
        { VfsOp::Chown, wBit },
        { VfsOp::Utimens, wBit },
    };
    for (const SimpleOpRule& entry : kSimpleOps) {
        if (entry.op == op) {
            return entry.need;
        }
    }
    return 0U;
}

/// @brief Enforce active `unveil` rules for path-bearing `VfsOp` requests before resolution.
/// @param callerKey Effective caller key (`callerPid` when non-zero, else IPC badge).
/// @param op Incoming VFS opcode.
/// @param req Incoming IPC request message.
/// @param posixBuf Shared IPC transfer buffer carrying request path arguments.
/// @return Zero when permitted, or `kErrPerm` when denied.
/// @satisfies VICTORIOS-MAC-002-02
int64_t enforceVfsRequestUnveil(uint64_t callerKey, victorios::ipc::VfsOp op, const victorios::abi::IpcMessage& req,
    const victorios::ipc::SharedIpcBuffer& posixBuf) noexcept
{
    using victorios::fs::UnveilRights;
    using victorios::ipc::VfsOp;
    const CallerUnveilSlot* slot = findUnveilSlot(callerKey, false);
    if ((slot == nullptr) || !slot->table.locked) {
        return 0LL;
    }
    if (op == VfsOp::Open) {
        return enforceOpenUnveil(callerKey, req, posixBuf);
    }
    if ((op == VfsOp::Symlink) || (op == VfsOp::Rename) || (op == VfsOp::Link)) {
        return enforceTwoPathUnveil(callerKey, op, req, posixBuf);
    }
    if (op == VfsOp::StatFs) {
        return (req.regs[0] != 0ULL)
            ? checkCallerUnveilPath(callerKey,
                  victorios::ipc::readPathFromBuffer(posixBuf, static_cast<size_t>(req.regs[1])),
                  static_cast<uint8_t>(UnveilRights::Read), 0U)
            : 0LL;
    }
    const uint8_t simpleNeed = lookupSimpleUnveilRights(op);
    if (simpleNeed == 0U) {
        return 0LL;
    }
    const victorios::types::StringView p0
        = victorios::ipc::readPathFromBuffer(posixBuf, static_cast<size_t>(req.regs[0]));
    return checkCallerUnveilPath(callerKey, p0, simpleNeed, 0U);
}

} // namespace victorios::vfs
