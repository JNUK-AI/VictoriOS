#ifndef _VICTORIOS_SYS_MSG_H
#define _VICTORIOS_SYS_MSG_H

#include <sys/ipc.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Message queue unsigned count type.
typedef unsigned long msgqnum_t;
/// @brief Message queue byte count type.
typedef unsigned long msglen_t;

/// @brief System V message queue status structure.
struct msqid_ds {
    /// @brief `IPC` permissions.
    struct ipc_perm msg_perm;
    /// @brief Last `msgsnd` time.
    time_t msg_stime;
    /// @brief Last `msgrcv` time.
    time_t msg_rtime;
    /// @brief Last change time.
    time_t msg_ctime;
    /// @brief Current bytes in queue.
    unsigned long __msg_cbytes;
    /// @brief Current message count in queue.
    msgqnum_t msg_qnum;
    /// @brief Maximum bytes allowed in queue.
    msglen_t msg_qbytes;
    /// @brief Last `msgsnd` `PID`.
    pid_t msg_lspid;
    /// @brief Last `msgrcv` `PID`.
    pid_t msg_lrpid;
};

/// @brief Obtain or create a System V message queue identifier.
/// @param key Queue key or `IPC_PRIVATE`.
/// @param msgflg Flags and permission bits.
/// @return Message queue ID, or `-1`.
int msgget(key_t key, int msgflg);

/// @brief Control or query System V message queue `msqid`.
/// @param msqid Queue identifier.
/// @param cmd Control command (`IPC_STAT`, `IPC_SET`, `IPC_RMID`).
/// @param buf Optional status buffer.
/// @return Zero on success, or `-1`.
int msgctl(int msqid, int cmd, struct msqid_ds* buf);

/// @brief Send a message to System V queue `msqid`.
/// @param msqid Queue identifier.
/// @param msgp Pointer to message buffer starting with `long mtype`.
/// @param msgsz Payload byte size excluding `mtype`.
/// @param msgflg Send flags (`IPC_NOWAIT`).
/// @return Zero on success, or `-1`.
int msgsnd(int msqid, const void* msgp, size_t msgsz, int msgflg);

/// @brief Receive a message from System V queue `msqid`.
/// @param msqid Queue identifier.
/// @param msgp Destination message buffer.
/// @param msgsz Maximum payload bytes excluding `mtype`.
/// @param msgtyp Message type selector.
/// @param msgflg Receive flags (`IPC_NOWAIT`).
/// @return Payload bytes received, or `-1`.
ssize_t msgrcv(int msqid, void* msgp, size_t msgsz, long msgtyp, int msgflg);

/// @brief `msgrcv` flag: truncate messages larger than the buffer.
#define MSG_NOERROR 0x10000

#ifdef __cplusplus
}
#endif

#endif
