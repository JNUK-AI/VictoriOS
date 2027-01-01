#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../ipc/IpcClient.hpp"
#include "victorios/ipc/SvcProtocol.hpp"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/svc.h>

static_assert(SVC_CTL_MAX_PAYLOAD == victorios::ipc::kIpcPayloadMax,
    "SVC_CTL_MAX_PAYLOAD must match victorios::ipc::kIpcPayloadMax");

/// @brief Execute one service manager control operation through `PosixOp::SvcCtl`.
/// @param op Target `SVC_OP_*` operation code.
/// @param args Optional pointer to `struct SvcCtlArgs` payload and register arguments.
/// @return Non-negative return code on success, or `-1` with `errno` set.
/// @satisfies VICTORIOS-SVC-004-03
extern "C" int svc_ctl(uint64_t op, struct SvcCtlArgs* args)
{
    victorios::libc::detail::IpcLockGuard lock;
    auto& client                             = victorios::libc::detail::ipcClient();
    auto& transport                          = victorios::libc::detail::syscallTransport();
    victorios::ipc::SharedIpcBuffer* const b = transport.sharedBuffer();
    if (b == nullptr) {
        errno = ENOSYS;
        return -1;
    }
    const uint64_t arg0 = (args != nullptr) ? args->arg0 : 0ULL;
    const uint64_t arg1 = (args != nullptr) ? args->arg1 : 0ULL;
    if ((op == SVC_OP_COMMIT_GENERATION)
        && ((args == nullptr) || (args->in_len == 0U) || (args->arg1 != static_cast<uint64_t>(args->in_len)))) {
        errno = EINVAL;
        return -1;
    }
    if ((args != nullptr) && (args->in_len > 0U)) {
        if ((args->in_buf == nullptr) || (args->in_len > victorios::ipc::kIpcPayloadMax)) {
            errno = EINVAL;
            return -1;
        }
        __builtin_memcpy(b->data, args->in_buf, args->in_len);
    }
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = client.posixCall(victorios::ipc::PosixOp::SvcCtl, op, arg0, arg1, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if ((args != nullptr) && (args->out_buf != nullptr) && (args->out_cap > 0U)) {
        const size_t avail
            = (op == SVC_OP_QUERY_STATUS) ? sizeof(victorios::ipc::SvcTelemetrySnapshot) : static_cast<size_t>(rc);
        size_t take = (avail < args->out_cap) ? avail : args->out_cap;
        if (take > victorios::ipc::kIpcPayloadMax) {
            take = victorios::ipc::kIpcPayloadMax;
        }
        if (take > 0U) {
            __builtin_memcpy(args->out_buf, b->data, take);
        }
        if (args->out_len != nullptr) {
            *args->out_len = take;
        }
    }
    return static_cast<int>(rc);
}

/// @brief Commit an immutable multi-service generation bundle atomically.
/// @param gen_id Fallback generation identifier (`>= 1`).
/// @param bundle Pointer to generation bundle or v2 JSON manifest bytes.
/// @param len Byte length of `bundle` (`1..SVC_CTL_MAX_PAYLOAD`).
/// @return Zero on success, or `-1` with `errno` set.
/// @satisfies VICTORIOS-SVC-004-03
extern "C" int svc_commit_generation(uint32_t gen_id, const void* bundle, size_t len)
{
    if ((bundle == nullptr) || (len == 0U) || (len > SVC_CTL_MAX_PAYLOAD)) {
        errno = EINVAL;
        return -1;
    }
    struct SvcCtlArgs args {};
    args.arg0   = static_cast<uint64_t>(gen_id);
    args.arg1   = static_cast<uint64_t>(len);
    args.in_buf = bundle;
    args.in_len = len;
    return svc_ctl(SVC_OP_COMMIT_GENERATION, &args);
}

/// @brief Roll back `svc.elf` to the most recent prior committed generation.
/// @return Zero on success, or `-1` with `errno` set.
/// @satisfies VICTORIOS-SVC-004-03
extern "C" int svc_rollback_generation(void)
{
    return svc_ctl(SVC_OP_ROLLBACK_GENERATION, nullptr);
}

/// @brief Read chronological bytes from a supervised service's `4 kB` log ring.
/// @param service_idx Zero-based service index in the active generation.
/// @param out_buf Destination byte buffer.
/// @param out_cap Capacity of `out_buf` in bytes.
/// @param out_len Optional pointer receiving actual byte count read.
/// @return Zero on success, or `-1` with `errno` set.
/// @satisfies VICTORIOS-SVC-004-03
extern "C" int svc_read_log(uint32_t service_idx, void* out_buf, size_t out_cap, size_t* out_len)
{
    if ((out_buf == nullptr) || (out_cap == 0U)) {
        errno = EINVAL;
        return -1;
    }
    const size_t capped = (out_cap <= SVC_CTL_MAX_PAYLOAD) ? out_cap : SVC_CTL_MAX_PAYLOAD;
    struct SvcCtlArgs args {};
    args.arg0    = static_cast<uint64_t>(service_idx);
    args.arg1    = static_cast<uint64_t>(capped);
    args.out_buf = out_buf;
    args.out_cap = capped;
    args.out_len = out_len;
    const int rc = svc_ctl(SVC_OP_READ_LOG, &args);
    return (rc >= 0) ? 0 : -1;
}

/// @brief Execute a start, stop, or restart lifecycle action on one service index.
/// @param op Target lifecycle opcode (`SVC_OP_START_SERVICE`, `STOP`, or `RESTART`).
/// @param service_idx Zero-based service index in the active generation.
/// @param arg1 Optional argument such as assigned process identifier.
/// @return Zero on success, or `-1` with `errno` set.
/// @satisfies VICTORIOS-SVC-004-03
extern "C" int svc_service_action(uint64_t op, uint32_t service_idx, uint64_t arg1)
{
    struct SvcCtlArgs args {};
    args.arg0 = static_cast<uint64_t>(service_idx);
    args.arg1 = arg1;
    return svc_ctl(op, &args);
}
