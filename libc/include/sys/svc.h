#ifndef VICTORIOS_SYS_SVC_H
#define VICTORIOS_SYS_SVC_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Maximum payload byte count accepted by `svc_ctl` (`kIpcPayloadMax`).
#define SVC_CTL_MAX_PAYLOAD 7848U

/// @brief Service control opcode committing a generation bundle (`SvcOp::CommitGeneration`).
#define SVC_OP_COMMIT_GENERATION 0x601ULL
/// @brief Service control opcode rolling back to the prior generation (`SvcOp::RollbackGeneration`).
#define SVC_OP_ROLLBACK_GENERATION 0x602ULL
/// @brief Service control opcode starting one service (`SvcOp::StartService`).
#define SVC_OP_START_SERVICE 0x603ULL
/// @brief Service control opcode draining one service (`SvcOp::StopService`).
#define SVC_OP_STOP_SERVICE 0x604ULL
/// @brief Service control opcode restarting one service (`SvcOp::RestartService`).
#define SVC_OP_RESTART_SERVICE 0x605ULL
/// @brief Service control opcode querying telemetry snapshot (`SvcOp::QueryStatus`).
#define SVC_OP_QUERY_STATUS 0x606ULL
/// @brief Service control opcode reading one `4 kB` service log ring (`SvcOp::ReadLog`).
#define SVC_OP_READ_LOG 0x607ULL

/// @brief Parameter block passed to `svc_ctl` for bounded `IPC` control calls.
/// @satisfies VICTORIOS-SVC-004-02
struct SvcCtlArgs {
    /// @brief First numeric opcode argument (`generationId` or `serviceIdx`).
    uint64_t arg0;
    /// @brief Second numeric opcode argument (`byteLen`, `pid`, or `maxBytes`).
    uint64_t arg1;
    /// @brief Optional input payload buffer copied before the request.
    const void* in_buf;
    /// @brief Byte length of `in_buf` (`<= SVC_CTL_MAX_PAYLOAD`).
    size_t in_len;
    /// @brief Optional output payload buffer receiving reply bytes.
    void* out_buf;
    /// @brief Capacity of `out_buf` in bytes.
    size_t out_cap;
    /// @brief Optional pointer receiving actual reply byte count.
    size_t* out_len;
};

/// @brief Execute one service manager control operation through `PosixOp::SvcCtl`.
/// @param op Target `SVC_OP_*` operation code.
/// @param args Optional pointer to `struct SvcCtlArgs` payload and register arguments.
/// @return Non-negative return code on success, or `-1` with `errno` set.
/// @satisfies VICTORIOS-SVC-004-02
int svc_ctl(uint64_t op, struct SvcCtlArgs* args);

/// @brief Commit an immutable multi-service generation bundle atomically.
/// @param gen_id Fallback generation identifier (`>= 1`).
/// @param bundle Pointer to generation bundle or v2 JSON manifest bytes.
/// @param len Byte length of `bundle` (`1..SVC_CTL_MAX_PAYLOAD`).
/// @return Zero on success, or `-1` with `errno` set.
/// @satisfies VICTORIOS-SVC-004-02
int svc_commit_generation(uint32_t gen_id, const void* bundle, size_t len);

/// @brief Roll back `svc.elf` to the most recent prior committed generation.
/// @return Zero on success, or `-1` with `errno` set.
/// @satisfies VICTORIOS-SVC-004-02
int svc_rollback_generation(void);

/// @brief Read chronological bytes from a supervised service's `4 kB` log ring.
/// @param service_idx Zero-based service index in the active generation.
/// @param out_buf Destination byte buffer.
/// @param out_cap Capacity of `out_buf` in bytes.
/// @param out_len Optional pointer receiving actual byte count read.
/// @return Zero on success, or `-1` with `errno` set.
/// @satisfies VICTORIOS-SVC-004-02
int svc_read_log(uint32_t service_idx, void* out_buf, size_t out_cap, size_t* out_len);

/// @brief Execute a start, stop, or restart lifecycle action on one service index.
/// @param op Target lifecycle opcode (`SVC_OP_START_SERVICE`, `STOP`, or `RESTART`).
/// @param service_idx Zero-based service index in the active generation.
/// @param arg1 Optional argument such as assigned process identifier.
/// @return Zero on success, or `-1` with `errno` set.
/// @satisfies VICTORIOS-SVC-004-02
int svc_service_action(uint64_t op, uint32_t service_idx, uint64_t arg1);

#ifdef __cplusplus
}
#endif

#endif
