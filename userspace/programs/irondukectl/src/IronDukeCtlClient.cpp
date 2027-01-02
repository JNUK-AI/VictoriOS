#include "irondukectl/IronDukeCtlClient.hpp"

#include <fcntl.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

/// @brief VictoriOS operator command-line utility for live and offline Iron Duke volumes.
namespace irondukectl {

namespace {

/// @brief Minimal `FILE*`-backed block transport and formatting helpers for offline commands.
/// @satisfies VICTORIOS-IRONDUKE-005-02
struct OfflineFileBackend {
    /// @brief Open binary image handle.
    FILE* fp { nullptr };
    /// @brief Total logical `512 B` sectors exposed by the image file.
    uint64_t totalSectors { 0ULL };

    /// @brief Copy a short ASCII message into a `DiagnosticRecord`.
    /// @param diag Destination diagnostic record.
    /// @param code Exit code assigned to `diag`.
    /// @param msg Null-terminated ASCII message text.
    static void setDiagMessage(
        ironduke::cli::DiagnosticRecord& diag, ironduke::cli::IronDukeExitCode code, const char* msg) noexcept
    {
        diag.code        = code;
        diag.bytesMetric = 0ULL;
        size_t i         = 0U;
        while ((msg != nullptr) && (msg[i] != '\0') && (i < ironduke::cli::kMaxDiagMessageBytes)) {
            diag.message[i] = msg[i];
            ++i;
        }
        diag.message[i] = '\0';
        diag.messageLen = i;
    }

    /// @brief Check whether `path` begins with `prefix`.
    /// @param path Candidate null-terminated path string.
    /// @param prefix Required null-terminated prefix string.
    /// @return True when `path` starts with `prefix`.
    static bool startsWith(const char* path, const char* prefix) noexcept
    {
        if ((path == nullptr) || (prefix == nullptr)) {
            return false;
        }
        size_t i = 0U;
        while (prefix[i] != '\0') {
            if (path[i] != prefix[i]) {
                return false;
            }
            ++i;
        }
        return true;
    }

    /// @brief Read `count` `512 B` sectors from an `OfflineFileBackend`.
    /// @param ctx Opaque `OfflineFileBackend*` context pointer.
    /// @param lba Starting logical sector index.
    /// @param count Number of `512 B` sectors to read.
    /// @param dst Destination byte buffer.
    /// @param len Capacity of `dst` in bytes.
    /// @return Count of sectors read, or zero on error.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - matches BlkIpcAdapter non-const callback signature
    static uint32_t readSectors(void* ctx, uint64_t lba, uint32_t count, uint8_t* dst, size_t len) noexcept
    {
        const OfflineFileBackend* const be = static_cast<const OfflineFileBackend*>(ctx);
        const size_t need = static_cast<size_t>(count) * static_cast<size_t>(ironduke::disk::kSectorBytes);
        if ((be == nullptr) || (be->fp == nullptr) || (dst == nullptr) || (len < need)) {
            return 0U;
        }
        const long off = static_cast<long>(lba * static_cast<uint64_t>(ironduke::disk::kSectorBytes));
        if (fseek(be->fp, off, SEEK_SET) != 0) {
            return 0U;
        }
        return (fread(dst, 1U, need, be->fp) == need) ? count : 0U;
    }

    /// @brief Write `count` `512 B` sectors into an `OfflineFileBackend`.
    /// @param ctx Opaque `OfflineFileBackend*` context pointer.
    /// @param lba Starting logical sector index.
    /// @param count Number of `512 B` sectors to write.
    /// @param src Source byte buffer.
    /// @param len Byte length of `src`.
    /// @return Count of sectors written, or zero on error.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - matches BlkIpcAdapter non-const callback signature
    static uint32_t writeSectors(void* ctx, uint64_t lba, uint32_t count, const uint8_t* src, size_t len) noexcept
    {
        const OfflineFileBackend* const be = static_cast<const OfflineFileBackend*>(ctx);
        const size_t need = static_cast<size_t>(count) * static_cast<size_t>(ironduke::disk::kSectorBytes);
        if ((be == nullptr) || (be->fp == nullptr) || (src == nullptr) || (len < need)) {
            return 0U;
        }
        const long off = static_cast<long>(lba * static_cast<uint64_t>(ironduke::disk::kSectorBytes));
        if (fseek(be->fp, off, SEEK_SET) != 0) {
            return 0U;
        }
        return (fwrite(src, 1U, need, be->fp) == need) ? count : 0U;
    }

    /// @brief Flush pending buffered writes on an `OfflineFileBackend`.
    /// @param ctx Opaque `OfflineFileBackend*` context pointer.
    /// @return True when `fflush` succeeded.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - matches BlkIpcAdapter non-const callback signature
    static bool flush(void* ctx) noexcept
    {
        const OfflineFileBackend* const be = static_cast<const OfflineFileBackend*>(ctx);
        return (be != nullptr) && (be->fp != nullptr) && (fflush(be->fp) == 0);
    }

    /// @brief Open or create an offline image file and bind it into `adapter`.
    /// @param args Parsed operator command-line descriptor.
    /// @param backend Output `OfflineFileBackend` holding the open file handle.
    /// @param adapter Output `BlkIpcAdapter` wired to `backend`.
    /// @return True when the target image opened and meets minimum size bounds.
    static bool open(const ironduke::cli::ParsedArgs& args, OfflineFileBackend& backend,
        ironduke::ipc::BlkIpcAdapter& adapter) noexcept
    {
        if (args.targetPath == nullptr) {
            return false;
        }
        const bool createNew = (args.command == ironduke::cli::CliCommand::Mkfs);
        backend.fp           = fopen(args.targetPath, createNew ? "w+b" : "r+b");
        if (backend.fp == nullptr) {
            return false;
        }
        if (createNew) {
            const uint64_t imageBytes = args.totalBlocks * static_cast<uint64_t>(ironduke::disk::kBlockBytes);
            const uint8_t zero        = 0U;
            if ((fseek(backend.fp, static_cast<long>(imageBytes - 1ULL), SEEK_SET) != 0)
                || (fwrite(&zero, 1U, 1U, backend.fp) != 1U) || (fflush(backend.fp) != 0)) {
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort image close on init error
                (void)fclose(backend.fp);
                backend.fp = nullptr;
                return false;
            }
            backend.totalSectors = args.totalBlocks * ironduke::disk::kSectorsPerBlockU64;
        } else if (fseek(backend.fp, 0L, SEEK_END) == 0) {
            const long sz        = ftell(backend.fp);
            backend.totalSectors = (sz > 0L) ? (static_cast<uint64_t>(sz) / ironduke::disk::kSectorBytes) : 0ULL;
        } else {
            backend.totalSectors = 0ULL;
        }
        adapter.ctx          = &backend;
        adapter.totalSectors = backend.totalSectors;
        adapter.readFn       = &readSectors;
        adapter.writeFn      = &writeSectors;
        adapter.flushFn      = &flush;
        adapter.connected    = (backend.totalSectors >= ironduke::disk::kMinDeviceSectors);
        return adapter.connected;
    }

    /// @brief Return a concise British English diagnostic message for an exit code.
    /// @param code Classified exit code (`0..4`).
    /// @return Static null-terminated diagnostic text.
    static const char* messageForExitCode(ironduke::cli::IronDukeExitCode code) noexcept
    {
        switch (code) {
        case ironduke::cli::IronDukeExitCode::Ok:
            return "live command completed";
        case ironduke::cli::IronDukeExitCode::UsageError:
            return "invalid command or target path";
        case ironduke::cli::IronDukeExitCode::IntegrityError:
            return "volume integrity verification failed";
        case ironduke::cli::IronDukeExitCode::ConflictError:
            return "permission or state conflict on /dev/ironduke";
        default:
            return "storage device I/O failed";
        }
    }
};

} // namespace

/// @brief Select `InfoOnly`, `LiveDevice`, or `OfflineImage` mode for parsed arguments.
CtlTransportMode selectTransportMode(const ironduke::cli::ParsedArgs& args) noexcept
{
    if (args.parseError || (args.command == ironduke::cli::CliCommand::Unknown)
        || (args.command == ironduke::cli::CliCommand::Help) || (args.command == ironduke::cli::CliCommand::Version)) {
        return CtlTransportMode::InfoOnly;
    }
    if ((args.command == ironduke::cli::CliCommand::Mkfs) || (args.command == ironduke::cli::CliCommand::Conformance)) {
        return CtlTransportMode::OfflineImage;
    }
    if ((args.targetPath == nullptr) || OfflineFileBackend::startsWith(args.targetPath, "/dev/ironduke")
        || OfflineFileBackend::startsWith(args.targetPath, "/mnt/ironduke")) {
        return CtlTransportMode::LiveDevice;
    }
    return CtlTransportMode::OfflineImage;
}

/// @brief Derive the minimal `pledge` and `unveil` confinement policy for parsed arguments.
CtlSandboxPolicy buildSandboxPolicy(const ironduke::cli::ParsedArgs& args) noexcept
{
    const CtlTransportMode mode = selectTransportMode(args);
    if (mode == CtlTransportMode::InfoOnly) {
        return CtlSandboxPolicy { mode, nullptr, "", "stdio", false };
    }
    if (mode == CtlTransportMode::LiveDevice) {
        return CtlSandboxPolicy { mode, "/dev/ironduke", "rw", "stdio rpath wpath", false };
    }
    if (args.command == ironduke::cli::CliCommand::Conformance) {
        return CtlSandboxPolicy { mode, nullptr, "", "stdio", false };
    }
    const bool isMkfs = (args.command == ironduke::cli::CliCommand::Mkfs);
    return CtlSandboxPolicy { mode, args.targetPath, isMkfs ? "rwc" : "rw", "stdio rpath wpath cpath", false };
}

/// @brief Map a kernel or `ioctl` status code into `IronDukeExitCode` (`0..4`).
ironduke::cli::IronDukeExitCode classifyExitCode(int64_t rc) noexcept
{
    if (rc == 0LL) {
        return ironduke::cli::IronDukeExitCode::Ok;
    }
    if ((rc == -1LL) || (rc == -13LL) || (rc == -16LL) || (rc == -17LL)) {
        return ironduke::cli::IronDukeExitCode::ConflictError;
    }
    if ((rc == -22LL) || (rc == -2LL)) {
        return ironduke::cli::IronDukeExitCode::UsageError;
    }
    if ((rc == -74LL) || (rc == -84LL)) {
        return ironduke::cli::IronDukeExitCode::IntegrityError;
    }
    return ironduke::cli::IronDukeExitCode::StorageFault;
}

/// @brief Translate a live `irondukectl` subcommand into its native `IronDukeOp` opcode.
bool mapCliCommandToLiveOp(ironduke::cli::CliCommand cmd, ironduke::ipc::IronDukeOp& outOp) noexcept
{
    switch (cmd) {
    case ironduke::cli::CliCommand::Subvol:
        outOp = ironduke::ipc::IronDukeOp::CreateSubvolume;
        return true;
    case ironduke::cli::CliCommand::Snapshot:
        outOp = ironduke::ipc::IronDukeOp::CaptureSnapshot;
        return true;
    case ironduke::cli::CliCommand::Scrub:
        outOp = ironduke::ipc::IronDukeOp::ScrubBatch;
        return true;
    case ironduke::cli::CliCommand::Workspace:
        outOp = ironduke::ipc::IronDukeOp::RollbackSubvolume;
        return true;
    case ironduke::cli::CliCommand::Provenance:
        outOp = ironduke::ipc::IronDukeOp::AppendProvenance;
        return true;
    case ironduke::cli::CliCommand::Vector:
        outOp = ironduke::ipc::IronDukeOp::QueryVectorTopK;
        return true;
    case ironduke::cli::CliCommand::Bootenv:
        outOp = ironduke::ipc::IronDukeOp::StatNode;
        return true;
    default:
        return false;
    }
}

/// @brief Execute one live `/dev/ironduke` command via hooks or `open`/`ioctl`/`close`.
ironduke::cli::IronDukeExitCode executeLiveCommand(const ironduke::cli::ParsedArgs& args, const LiveDeviceHooks* hooks,
    ironduke::cli::DiagnosticRecord& outDiag) noexcept
{
    outDiag = ironduke::cli::DiagnosticRecord {};
    ironduke::ipc::IronDukeOp op {};
    if (!mapCliCommandToLiveOp(args.command, op)) {
        OfflineFileBackend::setDiagMessage(
            outDiag, ironduke::cli::IronDukeExitCode::UsageError, "command unsupported in live mode");
        return outDiag.code;
    }
    int64_t rc = -5LL;
    if ((hooks != nullptr) && (hooks->ioctlFn != nullptr)) {
        const char* const target = (args.targetPath != nullptr) ? args.targetPath : "/dev/ironduke";
        rc                       = hooks->ioctlFn(hooks->ctx, static_cast<uint64_t>(op), target, nullptr, 0U);
    } else {
        const int fd = open("/dev/ironduke", O_RDWR);
        if (fd < 0) {
            OfflineFileBackend::setDiagMessage(
                outDiag, ironduke::cli::IronDukeExitCode::StorageFault, "failed to open /dev/ironduke device");
            return outDiag.code;
        }
        rc = static_cast<int64_t>(ioctl(fd, static_cast<unsigned long>(op), 0UL));
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort device descriptor close
        (void)close(fd);
    }
    const ironduke::cli::IronDukeExitCode code = classifyExitCode(rc);
    OfflineFileBackend::setDiagMessage(outDiag, code, OfflineFileBackend::messageForExitCode(code));
    return code;
}

/// @brief Execute an offline `mkfs`, image-inspection, or `conformance` command.
ironduke::cli::IronDukeExitCode executeOfflineCommand(
    const ironduke::cli::ParsedArgs& args, ironduke::cli::DiagnosticRecord& outDiag) noexcept
{
    if (args.command == ironduke::cli::CliCommand::Conformance) {
        return ironduke::cli::executeCommand(args, nullptr, outDiag);
    }
    OfflineFileBackend backend {};
    ironduke::ipc::BlkIpcAdapter adapter {};
    if (!OfflineFileBackend::open(args, backend, adapter)) {
        if (backend.fp != nullptr) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort image close on open error
            (void)fclose(backend.fp);
        }
        OfflineFileBackend::setDiagMessage(
            outDiag, ironduke::cli::IronDukeExitCode::UsageError, "failed to open target image file");
        return outDiag.code;
    }
    const ironduke::cli::IronDukeExitCode code = ironduke::cli::executeCommand(args, &adapter, outDiag);
    if (fclose(backend.fp) != 0) {
        OfflineFileBackend::setDiagMessage(
            outDiag, ironduke::cli::IronDukeExitCode::StorageFault, "failed to flush target image file");
        return outDiag.code;
    }
    return code;
}

/// @brief Route one parsed `irondukectl` command across info, live, or offline handlers.
ironduke::cli::IronDukeExitCode routeCommand(const ironduke::cli::ParsedArgs& args, const LiveDeviceHooks* liveHooks,
    ironduke::cli::DiagnosticRecord& outDiag) noexcept
{
    const CtlTransportMode mode = selectTransportMode(args);
    if (mode == CtlTransportMode::InfoOnly) {
        return ironduke::cli::dispatchCommand(args, outDiag);
    }
    if (mode == CtlTransportMode::LiveDevice) {
        return executeLiveCommand(args, liveHooks, outDiag);
    }
    return executeOfflineCommand(args, outDiag);
}

} // namespace irondukectl
