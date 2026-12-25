#ifndef _VICTORIOS_MQUEUE_H
#define _VICTORIOS_MQUEUE_H

#include <fcntl.h>
#include <signal.h>
#include <stddef.h>
#include <sys/types.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Opaque POSIX message-queue descriptor.
typedef int mqd_t;

/// @brief Message-queue attributes mirroring `struct mq_attr`.
struct mq_attr {
    /// @brief Queue flags (`O_NONBLOCK` bit).
    long mq_flags;
    /// @brief Maximum queued message count.
    long mq_maxmsg;
    /// @brief Maximum message payload bytes.
    long mq_msgsize;
    /// @brief Current queued message count (read-only).
    long mq_curmsgs;
};

/// @brief Open a POSIX message queue.
/// @param name Queue name beginning with '/'.
/// @param oflag Open flags (`O_RDONLY`, `O_WRONLY`, `O_RDWR`, `O_CREAT`, `O_EXCL`, `O_NONBLOCK`).
/// @param mode Creation permission bits (used with `O_CREAT`).
/// @param attr Optional initial attributes (used with `O_CREAT`).
/// @return Queue descriptor, or `-1` on error.
mqd_t mq_open(const char* name, int oflag, ...);

/// @brief Close a POSIX message queue descriptor.
/// @param mqdes Queue descriptor from `mq_open`.
/// @return Zero on success, or `-1`.
int mq_close(mqd_t mqdes);

/// @brief Remove a POSIX message queue name.
/// @param name Queue name.
/// @return Zero on success, or `-1`.
int mq_unlink(const char* name);

/// @brief Send a message to a queue.
/// @param mqdes Queue descriptor opened for writing.
/// @param msg_ptr Payload bytes.
/// @param msg_len Payload length (must not exceed `mq_msgsize`).
/// @param msg_prio Message priority (higher delivered first).
/// @return Zero on success, or `-1`.
int mq_send(mqd_t mqdes, const char* msg_ptr, size_t msg_len, unsigned msg_prio);

/// @brief Receive the highest-priority message from a queue.
/// @param mqdes Queue descriptor opened for reading.
/// @param msg_ptr Destination buffer.
/// @param msg_len Buffer capacity (must be at least `mq_msgsize`).
/// @param msg_prio Output received priority, or `NULL`.
/// @return Payload length on success, or `-1`.
ssize_t mq_receive(mqd_t mqdes, char* msg_ptr, size_t msg_len, unsigned* msg_prio);

/// @brief Query queue attributes.
/// @param mqdes Queue descriptor.
/// @param attr Output attributes.
/// @return Zero on success, or `-1`.
int mq_getattr(mqd_t mqdes, struct mq_attr* attr);

/// @brief Set queue attributes; only `mq_flags` changes.
/// @param mqdes Queue descriptor.
/// @param newattr New attributes.
/// @param oldattr Optional previous attributes output, or `NULL`.
/// @return Zero on success, or `-1`.
int mq_setattr(mqd_t mqdes, const struct mq_attr* newattr, struct mq_attr* oldattr);

/// @brief Send a message with a relative timeout (non-blocking server retry).
/// @param mqdes Queue descriptor.
/// @param msg_ptr Payload bytes.
/// @param msg_len Payload length.
/// @param msg_prio Message priority.
/// @param abs_timeout Absolute `CLOCK_REALTIME` deadline, or `NULL`.
/// @return Zero on success, or `-1` with `errno = ETIMEDOUT`.
int mq_timedsend(
    mqd_t mqdes, const char* msg_ptr, size_t msg_len, unsigned msg_prio, const struct timespec* abs_timeout);

/// @brief Receive a message with a relative timeout (non-blocking server retry).
/// @param mqdes Queue descriptor.
/// @param msg_ptr Destination buffer.
/// @param msg_len Buffer capacity.
/// @param msg_prio Output received priority, or `NULL`.
/// @param abs_timeout Absolute `CLOCK_REALTIME` deadline, or `NULL`.
/// @return Payload length on success, or `-1` with `errno = ETIMEDOUT`.
ssize_t mq_timedreceive(
    mqd_t mqdes, char* msg_ptr, size_t msg_len, unsigned* msg_prio, const struct timespec* abs_timeout);

/// @brief Send a message before `abs_timeout` measured on `clock_id`.
/// @param mqdes Queue descriptor.
/// @param msg_ptr Payload bytes.
/// @param msg_len Payload length.
/// @param msg_prio Message priority.
/// @param clock_id Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abs_timeout Absolute deadline, or `NULL`.
/// @return Zero on success, or `-1` with `errno` set.
int mq_clocksend(mqd_t mqdes, const char* msg_ptr, size_t msg_len, unsigned msg_prio, clockid_t clock_id,
    const struct timespec* abs_timeout);

/// @brief Receive a message before `abs_timeout` measured on `clock_id`.
/// @param mqdes Queue descriptor.
/// @param msg_ptr Destination buffer.
/// @param msg_len Buffer capacity.
/// @param msg_prio Output received priority, or `NULL`.
/// @param clock_id Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abs_timeout Absolute deadline, or `NULL`.
/// @return Payload length on success, or `-1` with `errno` set.
ssize_t mq_clockreceive(mqd_t mqdes, char* msg_ptr, size_t msg_len, unsigned* msg_prio, clockid_t clock_id,
    const struct timespec* abs_timeout);

/// @brief Register for asynchronous notification when a message arrives on an empty queue.
/// @param mqdes Queue descriptor.
/// @param sevp Notification request (`SIGEV_SIGNAL`), or `NULL` to deregister.
/// @return Zero on success, or `-1` with `errno = EBUSY` when already registered.
int mq_notify(mqd_t mqdes, const struct sigevent* sevp);

#ifdef __cplusplus
}
#endif

#endif
