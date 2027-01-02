#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/IronDukeBridgeOps.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

#if defined(VICTORIOS_ENABLE_IRONDUKE)
#include "ironduke/boot/RootfsHandoffWire.hpp"
#include "ironduke/ipc/IronDukeProtocol.hpp"
#include "ironduke/ipc/SharedBufferCodec.hpp"

/// @brief CNode capability slot holding the `ironduke.elf` send endpoint inside `vfs.elf`.
/// @satisfies VICTORIOS-IRONDUKE-003-05
inline constexpr uint32_t kVfsIronDukeEpSlot = 10U;

/// @brief CNode capability slot holding the `vfs <-> ironduke` `8192 B` shared frame.
/// @satisfies VICTORIOS-IRONDUKE-003-05
inline constexpr uint32_t kVfsIronDukeBufSlot = 11U;

/// @brief CNode capability slot holding the optional read-only `4096 B` `ironduke.boot` frame.
/// @satisfies VICTORIOS-IRONDUKE-003-05
inline constexpr uint32_t kVfsIronDukeBootSlot = 12U;

/// @brief Process-wide static `.bss` state for `vfs.elf` Iron Duke delegation.
/// @satisfies VICTORIOS-IRONDUKE-003-05
struct VfsIronDukeState {
    /// @brief Active mount delegation mode (`Disabled`, `Secondary`, or `Rootfs`).
    victorios::fs::IronDukeMountMode mode { victorios::fs::IronDukeMountMode::Disabled };
    /// @brief True while `ironduke.elf` remains reachable across slot `10U`.
    bool connected { false };
    /// @brief True when `ironduke.elf` recovered a valid formatted volume.
    bool mounted { false };
    /// @brief Mapped `kVfsIronDukeBufAddr` shared buffer pointer.
    victorios::ipc::SharedIpcBuffer* ipcBuf { nullptr };
    /// @brief Open file, directory, and `/dev/ironduke` handles routed to `ironduke.elf`.
    victorios::fs::IronDukeHandleTable handles {};
    /// @brief Reusable `8192 B` frame staging buffer avoiding stack allocation.
    ironduke::ipc::SharedIpcFrame txFrame {};
    /// @brief Reusable `4096 B` boot-handoff wire buffer.
    ironduke::boot::BootModuleWire bootWire {};
    /// @brief Per-boot `32 B` session key authenticating frames sent to `ironduke.elf`.
    ironduke::security::Digest256 authKey {};

    /// @brief Select `Rootfs` or `Secondary` mode after session handshake succeeds.
    /// @return True when Iron Duke mounted in `Rootfs` or `Secondary` mode.
    bool activateMountMode() noexcept
    {
        if ((victorios::user::sysQueryFrameSize(kVfsIronDukeBootSlot)
                >= static_cast<int64_t>(ironduke::boot::kBootModuleBytes))
            && (victorios::user::sysMapFrame(kVfsIronDukeBootSlot, victorios::ipc::kIronDukeBootInfoAddr, false)
                == 0LL)) {
            const void* const mapped
                = __builtin_bit_cast(const void*, static_cast<uintptr_t>(victorios::ipc::kIronDukeBootInfoAddr));
            __builtin_memcpy(bootWire.bytes, mapped, ironduke::boot::kBootModuleBytes);
            ironduke::boot::RootfsHandoffDescriptor desc {};
            if ((ironduke::boot::decodeHandoff(bootWire, desc) == ironduke::boot::HandoffStatus::Ok) && mounted) {
                mode                         = victorios::fs::IronDukeMountMode::Rootfs;
                static const char kRootMsg[] = "[VICTORIOS] VFS IronDuke /: OK\n";
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort boot status banner
                (void)victorios::user::sysWriteDebug(kRootMsg, sizeof(kRootMsg) - 1U);
                return true;
            }
        }
        if (mounted) {
            mode                        = victorios::fs::IronDukeMountMode::Secondary;
            static const char kSecMsg[] = "[VICTORIOS] VFS IronDuke /mnt/ironduke: OK\n";
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort boot status banner
            (void)victorios::user::sysWriteDebug(kSecMsg, sizeof(kSecMsg) - 1U);
            return true;
        }
        return false;
    }

    /// @brief Forward one `Read` or `Write` request using the cached handle path and payload buffer.
    /// @param nodePath Cached mount-relative path slice.
    /// @param isWrite True for `WriteBytes`, false for `ReadBytes`.
    /// @param req Incoming `VFS` `IPC` request message.
    /// @param posixBuf Shared `IPC` buffer between `posix.elf` and `vfs.elf`.
    /// @return Positive byte count, zero, or negative kernel errno.
    int64_t transferHandleIo(victorios::types::StringView nodePath, bool isWrite, const victorios::ipc::IpcMessage& req,
        victorios::ipc::SharedIpcBuffer* posixBuf) noexcept;

    /// @brief Return a bounded `StringView` for a cached null-terminated handle path.
    /// @param path Fixed `256 B` handle path buffer.
    /// @return Slice covering the active path prefix, or `"/"` when empty.
    static victorios::types::StringView pathViewOf(const char (&path)[256]) noexcept
    {
        size_t len = 0U;
        while ((len < 255U) && (path[len] != '\0')) {
            ++len;
        }
        return (len > 0U) ? victorios::types::StringView(path, len) : victorios::types::StringView("/", 1U);
    }
};

/// @brief Return the singleton `VfsIronDukeState` instance inside `vfs.elf`.
/// @return Mutable reference to static `.bss` state.
/// @satisfies VICTORIOS-IRONDUKE-003-05
static VfsIronDukeState& ironDukeVfsState() noexcept
{
    static VfsIronDukeState state {};
    return state;
}

/// @brief Read one little-endian `64`-bit word from `src`.
/// @param src Source `8 B` byte slice.
/// @return Decoded `64`-bit word.
/// @satisfies VICTORIOS-IRONDUKE-003-05
static uint64_t loadKeyWordLe64(const uint8_t* src) noexcept
{
    uint64_t value = 0ULL;
    for (size_t b = 0U; b < 8U; ++b) {
        value |= static_cast<uint64_t>(src[b]) << (b * 8U);
    }
    return value;
}

/// @brief Check whether `path` exactly matches `"/dev/ironduke"`.
/// @param path Normalised path string slice.
/// @return True when matching the control device path.
/// @satisfies VICTORIOS-IRONDUKE-003-05
static bool isIronDukeControlPath(victorios::types::StringView path) noexcept
{
    constexpr char kCtl[] = "/dev/ironduke";
    if (path.size() != (sizeof(kCtl) - 1U)) {
        return false;
    }
    for (size_t i = 0U; i < path.size(); ++i) {
        if (path[i] != kCtl[i]) {
            return false;
        }
    }
    return true;
}

/// @brief Mark `ironduke.elf` disconnected and invalidate every open Iron Duke handle.
/// @param state Process-wide `VfsIronDukeState` instance.
/// @satisfies VICTORIOS-IRONDUKE-003-05
static void disconnectIronDukeBridge(VfsIronDukeState& state) noexcept
{
    state.connected = false;
    state.mounted   = false;
    state.handles.markAllDisconnected();
}

/// @brief Encode and transmit one authenticated `IronDukeOp` frame to `ironduke.elf`.
/// @param state Process-wide `VfsIronDukeState` instance.
/// @param req Decoded request header and path metadata.
/// @param payload Optional payload pointer matching `req.payloadLength`.
/// @param outRep Reply message populated on completion.
/// @return Zero on transport success, or negative errno on error/disconnect.
/// @satisfies VICTORIOS-IRONDUKE-003-05
static int64_t sendIronDukeFrame(VfsIronDukeState& state, const ironduke::ipc::DecodedIpcRequest& req,
    const uint8_t* payload, victorios::ipc::IpcMessage& outRep) noexcept
{
    if (!state.connected || (state.ipcBuf == nullptr)) {
        return victorios::abi::kErrIo;
    }
    if (ironduke::ipc::encodeFrame(state.authKey, req, payload, state.txFrame) != ironduke::ipc::FrameStatus::Ok) {
        return victorios::abi::kErrInvalidArg;
    }
    __builtin_memcpy(state.ipcBuf, state.txFrame.bytes, sizeof(state.txFrame.bytes));
    victorios::ipc::IpcMessage msg {};
    msg.label        = static_cast<uint64_t>(req.opcode);
    outRep           = victorios::ipc::IpcMessage {};
    const int64_t rc = victorios::user::sysIpcCallFast(kVfsIronDukeEpSlot, &msg, &outRep);
    if (rc < 0LL) {
        disconnectIronDukeBridge(state);
        return victorios::abi::kErrIo;
    }
    return static_cast<int64_t>(outRep.regs[0]);
}

/// @brief Build a `DecodedIpcRequest` from a normalised path and `IronDukeOp` opcode.
/// @param op Target `IronDukeOp` opcode.
/// @param path Null-terminated mount-relative path slice.
/// @param payLen Active byte length in the `7848 B` payload region.
/// @return Populated `DecodedIpcRequest` descriptor.
/// @satisfies VICTORIOS-IRONDUKE-003-05
static ironduke::ipc::DecodedIpcRequest buildIronDukeReq(
    ironduke::ipc::IronDukeOp op, victorios::types::StringView path, uint32_t payLen) noexcept
{
    ironduke::ipc::DecodedIpcRequest req {};
    req.opcode             = op;
    req.payloadLength      = payLen;
    req.tail.opcode        = static_cast<uint64_t>(op);
    req.tail.payloadLength = payLen;

    const size_t n = (path.size() < (ironduke::ipc::kPathBytes - 1U)) ? path.size() : (ironduke::ipc::kPathBytes - 1U);
    req.pathLen    = n;
    for (size_t i = 0U; i < n; ++i) {
        req.path[i] = path[i];
    }
    req.path[n] = '\0';
    return req;
}

/// @brief Handle `VfsOp::IronDukeCtl` control requests forwarded via `/dev/ironduke`.
/// @param state Process-wide `VfsIronDukeState` instance.
/// @param req Incoming `VFS` `IPC` request message.
/// @param rep Outgoing `VFS` `IPC` reply message.
/// @param posixBuf Shared `IPC` buffer between `posix.elf` and `vfs.elf`.
/// @satisfies VICTORIOS-IRONDUKE-003-05
static void handleIronDukeCtlOp(VfsIronDukeState& state, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep, victorios::ipc::SharedIpcBuffer* posixBuf) noexcept
{
    const uint64_t rawOp   = req.regs[0];
    const size_t payloadSz = static_cast<size_t>(req.regs[1]);
    if (!victorios::fs::isValidIronDukeCtlOp(rawOp, payloadSz)) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const auto op       = static_cast<ironduke::ipc::IronDukeOp>(rawOp);
    const auto path     = victorios::ipc::readPathFromBuffer(*posixBuf, victorios::ipc::kIpcPathMax);
    const auto frameReq = buildIronDukeReq(op, path, static_cast<uint32_t>(payloadSz));
    victorios::ipc::IpcMessage idRep {};
    const uint8_t* const payPtr = (payloadSz > 0U) ? posixBuf->data : nullptr;
    const int64_t rc            = sendIronDukeFrame(state, frameReq, payPtr, idRep);
    rep.regs[0]                 = static_cast<uint64_t>(rc);
    rep.regs[1]                 = idRep.regs[1];
    rep.regs[2]                 = idRep.regs[2];
}

/// @brief Return true when Iron Duke handles an active secondary or rootfs mount.
/// @return True when `mode` is `Secondary` or `Rootfs` and the server is connected.
/// @satisfies VICTORIOS-IRONDUKE-003-05
bool hasActiveIronDukeMount() noexcept
{
    const VfsIronDukeState& state = ironDukeVfsState();
    return state.connected && (state.mode != victorios::fs::IronDukeMountMode::Disabled);
}

/// @brief Probe `ironduke.elf`, exchange the session key, and select mount mode.
/// @return True when `Secondary` (`/mnt/ironduke`) or `Rootfs` (`/`) mode activated.
/// @satisfies VICTORIOS-IRONDUKE-003-05
bool initIronDukeVfsBridge() noexcept
{
    VfsIronDukeState& state = ironDukeVfsState();
    state.mode              = victorios::fs::IronDukeMountMode::Disabled;
    state.connected         = false;
    state.mounted           = false;
    state.handles.reset();

    if ((victorios::user::sysQueryFrameSize(kVfsIronDukeBufSlot)
            < static_cast<int64_t>(sizeof(victorios::ipc::SharedIpcBuffer)))
        || (victorios::user::sysMapFrame(kVfsIronDukeBufSlot, victorios::ipc::kVfsIronDukeBufAddr, true) != 0LL)) {
        return false;
    }
    state.ipcBuf = __builtin_bit_cast(
        victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kVfsIronDukeBufAddr));
    if (victorios::user::sysGetEntropy(state.authKey.bytes, sizeof(state.authKey.bytes)) < 0LL) {
        return false;
    }
    victorios::ipc::IpcMessage hsReq {};
    victorios::ipc::IpcMessage hsRep {};
    hsReq.label   = static_cast<uint64_t>(ironduke::ipc::IronDukeOp::MountVolume);
    hsReq.regs[0] = loadKeyWordLe64(&state.authKey.bytes[0]);
    hsReq.regs[1] = loadKeyWordLe64(&state.authKey.bytes[8]);
    hsReq.regs[2] = loadKeyWordLe64(&state.authKey.bytes[16]);
    hsReq.regs[3] = loadKeyWordLe64(&state.authKey.bytes[24]);
    if (victorios::user::sysIpcCallFast(kVfsIronDukeEpSlot, &hsReq, &hsRep) != 0LL) {
        return false;
    }
    state.connected = true;
    state.mounted   = (static_cast<int64_t>(hsRep.regs[0]) == 0LL);
    return state.activateMountMode();
}

/// @brief Forward one `Read` or `Write` request using the cached handle path and payload buffer.
int64_t VfsIronDukeState::transferHandleIo(victorios::types::StringView nodePath, bool isWrite,
    const victorios::ipc::IpcMessage& req, victorios::ipc::SharedIpcBuffer* posixBuf) noexcept
{
    const auto idOp     = isWrite ? ironduke::ipc::IronDukeOp::WriteBytes : ironduke::ipc::IronDukeOp::ReadBytes;
    const size_t rawSz  = static_cast<size_t>(req.regs[1]);
    const size_t maxSz  = victorios::ipc::kIpcDataMax;
    const size_t paySz  = (isWrite && (posixBuf != nullptr)) ? ((rawSz < maxSz) ? rawSz : maxSz) : 0U;
    const auto frameReq = buildIronDukeReq(idOp, nodePath, static_cast<uint32_t>(paySz));
    victorios::ipc::IpcMessage idRep {};
    const uint8_t* const payPtr = (paySz > 0U) ? posixBuf->data : nullptr;
    const int64_t rc            = sendIronDukeFrame(*this, frameReq, payPtr, idRep);
    if (!isWrite && (rc > 0LL) && (posixBuf != nullptr) && (ipcBuf != nullptr)) {
        const size_t n = (static_cast<size_t>(rc) < maxSz) ? static_cast<size_t>(rc) : maxSz;
        __builtin_memcpy(posixBuf->data, ipcBuf->data, n);
    }
    return rc;
}

/// @brief Dispatch open-handle Iron Duke operations (`Read`, `Write`, `Close`, `AddRef`).
/// @param state Process-wide `VfsIronDukeState` instance.
/// @param op Incoming `VfsOp` opcode.
/// @param req Incoming request message.
/// @param rep Outgoing reply message.
/// @param posixBuf Shared `IPC` buffer between `posix.elf` and `vfs.elf`.
/// @return True when handled as an Iron Duke handle operation.
/// @satisfies VICTORIOS-IRONDUKE-003-05
static bool dispatchIronDukeHandleOp(VfsIronDukeState& state, victorios::ipc::VfsOp op,
    const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep,
    victorios::ipc::SharedIpcBuffer* posixBuf) noexcept
{
    const int32_t nodeIdx                           = static_cast<int32_t>(req.regs[0]);
    victorios::fs::IronDukeOpenHandle* const handle = state.handles.lookup(nodeIdx);
    if (handle == nullptr) {
        return false;
    }
    if (op == victorios::ipc::VfsOp::AddRef) {
        rep.regs[0] = static_cast<uint64_t>(state.handles.addRef(nodeIdx));
        return true;
    }
    const victorios::types::StringView nodePath = VfsIronDukeState::pathViewOf(handle->path);
    if (op == victorios::ipc::VfsOp::Close) {
        bool freed  = false;
        rep.regs[0] = static_cast<uint64_t>(state.handles.release(nodeIdx, freed));
        if (freed && state.connected && !handle->isControlDevice) {
            const auto closeReq = buildIronDukeReq(ironduke::ipc::IronDukeOp::CloseNode, nodePath, 0U);
            victorios::ipc::IpcMessage idRep {};
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort remote close
            (void)sendIronDukeFrame(state, closeReq, nullptr, idRep);
        }
        return true;
    }
    if (!state.connected || handle->disconnected) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        return true;
    }
    if ((op == victorios::ipc::VfsOp::Read) || (op == victorios::ipc::VfsOp::Write)) {
        const int64_t rc = state.transferHandleIo(nodePath, op == victorios::ipc::VfsOp::Write, req, posixBuf);
        rep.regs[0]      = static_cast<uint64_t>(rc);
        return true;
    }
    return false;
}

/// @brief Dispatch `VfsOp::Open` for `/dev/ironduke` and mounted Iron Duke paths.
/// @param state Process-wide `VfsIronDukeState` instance.
/// @param req Incoming request message.
/// @param rep Outgoing reply message.
/// @param posixBuf Shared `IPC` buffer between `posix.elf` and `vfs.elf`.
/// @return True when handled by the Iron Duke bridge.
/// @satisfies VICTORIOS-IRONDUKE-003-05
static bool dispatchIronDukeOpenOp(VfsIronDukeState& state, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep, victorios::ipc::SharedIpcBuffer* posixBuf) noexcept
{
    const victorios::types::StringView path
        = victorios::ipc::readPathFromBuffer(*posixBuf, static_cast<size_t>(req.regs[0]));
    if (isIronDukeControlPath(path)) {
        const int32_t ctlHandle = state.handles.allocate(0ULL, 1U, true, path);
        rep.regs[0]             = (ctlHandle >= 0) ? 0ULL : static_cast<uint64_t>(ctlHandle);
        rep.regs[1]             = static_cast<uint64_t>(static_cast<int64_t>(ctlHandle));
        return true;
    }
    victorios::types::StringView relPath {};
    if (!victorios::fs::matchIronDukeMount(path, state.mode, relPath)) {
        return false;
    }
    if (!state.connected) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        rep.regs[1] = static_cast<uint64_t>(-1LL);
        return true;
    }
    const auto openReq = buildIronDukeReq(ironduke::ipc::IronDukeOp::OpenNode, relPath, 0U);
    victorios::ipc::IpcMessage idRep {};
    const int64_t rc = sendIronDukeFrame(state, openReq, nullptr, idRep);
    if (rc < 0LL) {
        rep.regs[0] = static_cast<uint64_t>(rc);
        rep.regs[1] = static_cast<uint64_t>(-1LL);
        return true;
    }
    const int32_t handle = state.handles.allocate(1ULL, 1U, false, path);
    rep.regs[0]          = (handle >= 0) ? 0ULL : static_cast<uint64_t>(handle);
    rep.regs[1]          = static_cast<uint64_t>(static_cast<int64_t>(handle));
    return true;
}

/// @brief Dispatch Iron Duke control, path, handle, sync, and shutdown requests inside `vfs.elf`.
/// @param op Incoming `VfsOp` opcode.
/// @param req Incoming request message.
/// @param rep Outgoing reply message.
/// @param posixBuf Shared `IPC` buffer between `posix.elf` and `vfs.elf`.
/// @return True when handled by the Iron Duke bridge.
/// @satisfies VICTORIOS-IRONDUKE-003-05
bool dispatchIronDukeVfsOp(victorios::ipc::VfsOp op, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep, victorios::ipc::SharedIpcBuffer* posixBuf) noexcept
{
    VfsIronDukeState& state = ironDukeVfsState();
    if (op == victorios::ipc::VfsOp::IronDukeCtl) {
        handleIronDukeCtlOp(state, req, rep, posixBuf);
        return true;
    }
    if (op == victorios::ipc::VfsOp::Shutdown) {
        if (state.connected) {
            const auto sdReq = buildIronDukeReq(ironduke::ipc::IronDukeOp::Shutdown, "/", 0U);
            victorios::ipc::IpcMessage idRep {};
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - shutdown continues to core servers
            (void)sendIronDukeFrame(state, sdReq, nullptr, idRep);
            disconnectIronDukeBridge(state);
        }
        return false;
    }
    if ((op == victorios::ipc::VfsOp::Read) || (op == victorios::ipc::VfsOp::Write)
        || (op == victorios::ipc::VfsOp::Close) || (op == victorios::ipc::VfsOp::AddRef)) {
        return dispatchIronDukeHandleOp(state, op, req, rep, posixBuf);
    }
    if (op != victorios::ipc::VfsOp::Open) {
        return false;
    }
    return dispatchIronDukeOpenOp(state, req, rep, posixBuf);
}

#else

/// @brief Stub returning false when Iron Duke integration is disabled at build time.
/// @return Always false.
/// @satisfies VICTORIOS-IRONDUKE-003-05
bool hasActiveIronDukeMount() noexcept
{
    return false;
}

/// @brief Stub skipping Iron Duke initialisation when disabled at build time.
/// @return Always false.
/// @satisfies VICTORIOS-IRONDUKE-003-05
bool initIronDukeVfsBridge() noexcept
{
    return false;
}

/// @brief Stub declining Iron Duke `VFS` requests when disabled at build time.
/// @param op Incoming `VfsOp` opcode.
/// @param req Incoming request message.
/// @param rep Outgoing reply message.
/// @param posixBuf Shared `IPC` buffer between `posix.elf` and `vfs.elf`.
/// @return Always false.
/// @satisfies VICTORIOS-IRONDUKE-003-05
bool dispatchIronDukeVfsOp(victorios::ipc::VfsOp op, const victorios::ipc::IpcMessage& req,
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stub matches enabled overload signature
    victorios::ipc::IpcMessage& rep, victorios::ipc::SharedIpcBuffer* posixBuf) noexcept
{
    (void)op;
    (void)req;
    (void)rep;
    (void)posixBuf;
    return false;
}

#endif
