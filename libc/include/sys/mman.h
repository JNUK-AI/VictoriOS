#ifndef _VICTORIOS_SYS_MMAN_H
#define _VICTORIOS_SYS_MMAN_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Deny all page access.
#define PROT_NONE 0x0
/// @brief Pages can be read.
#define PROT_READ 0x1
/// @brief Pages can be written.
#define PROT_WRITE 0x2
/// @brief Allow instruction execution on pages.
#define PROT_EXEC 0x4

/// @brief Share mapping modifications across processes.
#define MAP_SHARED 0x01
/// @brief Create a private copy-on-write mapping.
#define MAP_PRIVATE 0x02
/// @brief Map at exact requested virtual address.
#define MAP_FIXED 0x10
/// @brief Map anonymous zeroed memory without a backing file.
#define MAP_ANONYMOUS 0x20
/// @brief Alias for `MAP_ANONYMOUS`.
#define MAP_ANON MAP_ANONYMOUS

/// @brief Sentinel pointer returned by `mmap` on error.
#define MAP_FAILED ((void*)-1)

/// @brief Map anonymous or file-backed pages into the caller address space.
/// @param addr Optional address hint.
/// @param length Byte length to map.
/// @param prot Page protection mask (`PROT_*`).
/// @param flags Mapping flags (`MAP_*`).
/// @param fd Backing file descriptor, or `-1` for anonymous mappings.
/// @param offset Byte offset within `fd`.
/// @return Mapped virtual address, or `MAP_FAILED` on error.
void* mmap(void* addr, size_t length, int prot, int flags, int fd, off_t offset);

/// @brief Unmap `length` bytes starting at `addr`.
/// @param addr Base virtual address.
/// @param length Byte length to unmap.
/// @return Zero on success, or `-1`.
int munmap(void* addr, size_t length);

/// @brief Update protection bits on mapped pages starting at `addr`.
/// @param addr Base virtual address.
/// @param length Byte length.
/// @param prot New protection mask (`PROT_*`).
/// @return Zero on success, or `-1`.
int mprotect(void* addr, size_t length, int prot);

/// @brief Synchronously write shared mapping pages back to the backing object.
#define MS_SYNC 0x4
/// @brief Schedule asynchronous write-back of shared mapping pages.
#define MS_ASYNC 0x1
/// @brief `msync` flag: invalidate cached pages.
#define MS_INVALIDATE 0x2

/// @brief Synchronise a shared mapping region with its backing object.
/// @param addr Base virtual address of the mapped region.
/// @param length Byte length of the region.
/// @param flags `MS_SYNC` or `MS_ASYNC`.
/// @return Zero on success, or `-1`.
int msync(void* addr, size_t length, int flags);

/// @brief Create or open a named POSIX shared memory object.
/// @param name Object name starting with `/`.
/// @param oflag Open flags (`O_CREAT`, `O_EXCL`, `O_RDWR`, ...).
/// @param mode Permission bits applied when creating the object.
/// @return New file descriptor, or `-1`.
int shm_open(const char* name, int oflag, mode_t mode);

/// @brief Remove a named POSIX shared memory object from the namespace.
/// @param name Object name starting with `/`.
/// @return Zero on success, or `-1`.
int shm_unlink(const char* name);

/// @brief `mlockall` memory lock flags.
#define MCL_CURRENT 0x1
#define MCL_FUTURE 0x2
#define MCL_ONFAULT 0x4

/// @brief `posix_madvise` advice values (also in `fcntl.h`).
#define POSIX_MADV_NORMAL 0
#define POSIX_MADV_RANDOM 1
#define POSIX_MADV_SEQUENTIAL 2
#define POSIX_MADV_WILLNEED 3
#define POSIX_MADV_DONTNEED 4

/// @brief Lock pages into memory.
/// @param addr Page-aligned start address.
/// @param len Byte length to lock.
/// @return Zero on success, or `-1` with `errno` set.
int mlock(const void* addr, size_t len);
/// @brief Unlock pages previously locked with `mlock`.
/// @param addr Page-aligned start address.
/// @param len Byte length to unlock.
/// @return Zero on success, or `-1` with `errno` set.
int munlock(const void* addr, size_t len);
/// @brief Lock all current and future mappings.
/// @param flags `MCL_CURRENT`, `MCL_FUTURE`, or `MCL_ONFAULT`.
/// @return Zero on success, or `-1` with `errno` set.
int mlockall(int flags);
/// @brief Unlock all locked mappings.
/// @return Zero on success, or `-1` with `errno` set.
int munlockall(void);
/// @brief `madvise` advice: normal paging behaviour.
#define MADV_NORMAL 0
/// @brief `madvise` advice: expect random page access.
#define MADV_RANDOM 1
/// @brief `madvise` advice: expect sequential page access.
#define MADV_SEQUENTIAL 2
/// @brief `madvise` advice: expect access soon.
#define MADV_WILLNEED 3
/// @brief `madvise` advice: pages are not needed soon.
#define MADV_DONTNEED 4

/// @brief Give the kernel advice about a memory range.
/// @param addr Start address.
/// @param len Byte length.
/// @param advice `POSIX_MADV_*` advice value.
/// @return Zero on success, or an `errno` code.
int posix_madvise(void* addr, size_t len, int advice);

/// @brief Validate and accept memory-access advice for a page-aligned range.
/// @param addr Page-aligned starting virtual address.
/// @param len Byte length of the advised region.
/// @param advice `MADV_*` advice constant.
/// @return Zero on success, or `-1` with `errno` set to `EINVAL`.
int madvise(void* addr, size_t len, int advice);
#ifdef __cplusplus
}
#endif

#endif
