#ifndef _VICTORIOS_AIO_H
#define _VICTORIOS_AIO_H

#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <sys/types.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief All requested asynchronous I/O operations were cancelled.
#define AIO_CANCELED 0
/// @brief At least one asynchronous I/O operation remains active.
#define AIO_NOTCANCELED 1
/// @brief All requested asynchronous I/O operations had already finished.
#define AIO_ALLDONE 2

/// @brief Wait until all `lio_listio` operations finish.
#define LIO_WAIT 0
/// @brief Return immediately from `lio_listio` after queueing operations.
#define LIO_NOWAIT 1

/// @brief `lio_listio` no-operation entry opcode.
#define LIO_NOP 0
/// @brief `lio_listio` asynchronous read opcode.
#define LIO_READ 1
/// @brief `lio_listio` asynchronous write opcode.
#define LIO_WRITE 2

/// @brief Asynchronous I/O control block describing a single queued transfer.
struct aiocb {
    /// @brief Target file descriptor.
    int aio_fildes;
    /// @brief `lio_listio` operation opcode (`LIO_READ`, `LIO_WRITE`, `LIO_NOP`).
    int aio_lio_opcode;
    /// @brief Request scheduling priority offset.
    int aio_reqprio;
    /// @brief User buffer address for transfer.
    volatile void* aio_buf;
    /// @brief Requested transfer length in bytes.
    size_t aio_nbytes;
    /// @brief Notification delivery specification.
    struct sigevent aio_sigevent;
    /// @brief File byte offset for the transfer.
    off_t aio_offset;
    /// @brief Internal error status (`EINPROGRESS` while running, `0` on success, or positive `errno`).
    int __error_code;
    /// @brief Internal transfer return value (`-1` on failure or byte count).
    ssize_t __return_value;
    /// @brief Internal futex word flipped to `1` on completion.
    int __done;
    /// @brief Internal cancellation flag set by `aio_cancel`.
    int __cancelled;
    /// @brief Internal flag set once `aio_return` collected the result.
    int __collected;
};

/// @brief Queue an asynchronous read operation for `aiocbp`.
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Zero on queue success, or `-1` on error.
int aio_read(struct aiocb* aiocbp);

/// @brief Queue an asynchronous write operation for `aiocbp`.
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Zero on queue success, or `-1` on error.
int aio_write(struct aiocb* aiocbp);

/// @brief Query completion error status of `aiocbp`.
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Zero on success, `EINPROGRESS` while pending, or positive `errno`.
int aio_error(const struct aiocb* aiocbp);

/// @brief Collect return value of completed asynchronous operation `aiocbp`.
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Byte count on success, or `-1` on error.
ssize_t aio_return(struct aiocb* aiocbp);

/// @brief Block until at least one entry in `list` finishes or `timeout` expires.
/// @param list Array of `aiocb` pointers.
/// @param nent Number of elements in `list`.
/// @param timeout Optional relative timeout, or `NULL`.
/// @return Zero on completion, or `-1` with `errno = EAGAIN` on timeout.
int aio_suspend(const struct aiocb* const list[], int nent, const struct timespec* timeout);

/// @brief Attempt to cancel pending asynchronous operations on `fildes`.
/// @param fildes Target file descriptor.
/// @param aiocbp Specific control block to cancel, or `NULL`.
/// @return `AIO_CANCELED`, `AIO_NOTCANCELED`, `AIO_ALLDONE`, or `-1`.
int aio_cancel(int fildes, struct aiocb* aiocbp);

/// @brief Queue an asynchronous file synchronisation on `aiocbp->aio_fildes`.
/// @param op Sync mode (`O_SYNC` or `O_DSYNC`).
/// @param aiocbp Asynchronous I/O control block pointer.
/// @return Zero on queue success, or `-1` on error.
int aio_fsync(int op, struct aiocb* aiocbp);

/// @brief Submit a batch of asynchronous I/O requests.
/// @param mode `LIO_WAIT` or `LIO_NOWAIT`.
/// @param list Array of `aiocb` pointers.
/// @param nent Number of entries in `list`.
/// @param sig Optional batch completion signal event.
/// @return Zero on success, or `-1` on error.
int lio_listio(int mode, struct aiocb* const __restrict list[], int nent,
    struct sigevent* __restrict sig);

#ifdef __cplusplus
}
#endif

#endif
