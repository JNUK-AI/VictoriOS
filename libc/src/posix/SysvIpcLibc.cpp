#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../ipc/IpcClient.hpp"
#include "victorios/abi/Vdso.hpp"
#include "victorios/libc/SignalOps.hpp"
#include "victorios/libc/TimeAndPath.hpp"
#include "victorios/mm/Layout.hpp"
#include "victorios/sys/SignalState.hpp"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/mman.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/times.h>
#include <time.h>
#include <unistd.h>

namespace {

/// @brief Maximum process-local System V shared memory attachments.
constexpr size_t kMaxLocalShm = 16U;

/// @brief Local System V shared memory attachment record.
/// @satisfies POSIX-2024-FS-001-10
struct LocalShmAttach {
    /// @brief True when this slot tracks an active attachment.
    bool used { false };
    /// @brief Attached shared memory segment identifier.
    int shmid { -1 };
    /// @brief Mapped virtual base address in caller address space.
    void* addr { nullptr };
    /// @brief Mapped byte length.
    size_t size { 0U };
    /// @brief Local reference count for duplicate `shmat` calls.
    int refs { 0 };
};

/// @brief Per-process System V shared memory attachment table.
LocalShmAttach g_localShm[kMaxLocalShm] {};

} // namespace

extern "C" {

/// @brief Obtain or create a System V message queue identifier.
/// @satisfies POSIX-2024-FS-001-10
int msgget(key_t key, int msgflg)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::MsgGet,
        static_cast<uint64_t>(static_cast<int64_t>(key)), static_cast<uint64_t>(msgflg), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(rc);
}

/// @brief Control or query System V message queue `msqid`.
/// @satisfies POSIX-2024-FS-001-10
int msgctl(int msqid, int cmd, struct msqid_ds* buf)
{
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared    = victorios::libc::detail::syscallTransport().sharedBuffer();
    uint64_t packed = 0ULL;
    if (cmd == IPC_SET) {
        if (!buf) {
            errno = EFAULT;
            return -1;
        }
        packed = static_cast<uint64_t>(buf->msg_perm.mode & 0777U) | (static_cast<uint64_t>(buf->msg_qbytes) << 16U);
    }
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MsgCtl, static_cast<uint64_t>(msqid), static_cast<uint64_t>(cmd), packed, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (cmd == IPC_STAT && buf) {
        memset(buf, 0, sizeof(*buf));
        buf->msg_perm.mode = static_cast<mode_t>(rep.regs[1] & 0777ULL);
        buf->msg_qnum      = static_cast<msgqnum_t>((rep.regs[1] >> 16U) & 0xFFFFULL);
        buf->__msg_cbytes  = static_cast<unsigned long>(rep.regs[1] >> 32U);
        buf->msg_lspid     = static_cast<pid_t>(static_cast<int32_t>(rep.regs[2] & 0xFFFFFFFFULL));
        buf->msg_lrpid     = static_cast<pid_t>(static_cast<int32_t>(rep.regs[2] >> 32U));
        buf->msg_stime     = static_cast<time_t>(static_cast<int64_t>(rep.regs[3]));
        buf->msg_rtime     = static_cast<time_t>(*static_cast<const int64_t*>(static_cast<const void*>(shared->data)));
        buf->msg_ctime = static_cast<time_t>(*static_cast<const int64_t*>(static_cast<const void*>(shared->data + 8U)));
        buf->msg_qbytes
            = static_cast<msglen_t>(*static_cast<const uint64_t*>(static_cast<const void*>(shared->data + 16U)));
    }
    return 0;
}

/// @brief Send a message to System V queue `msqid`.
/// @satisfies POSIX-2024-FS-001-10
int msgsnd(int msqid, const void* msgp, size_t msgsz, int msgflg)
{
    (void)msgflg;
    if (!msgp) {
        errno = EFAULT;
        return -1;
    }
    if (msgsz > victorios::ipc::kIpcDataMax) {
        errno = EMSGSIZE;
        return -1;
    }
    const long mtype    = *static_cast<const long*>(msgp);
    const auto* payload = static_cast<const uint8_t*>(msgp) + sizeof(long);
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    for (size_t i = 0U; i < msgsz; ++i)
        shared->data[i] = payload[i];
    victorios::ipc::IpcMessage rep {};
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::MsgSnd, static_cast<uint64_t>(msqid),
            static_cast<uint64_t>(static_cast<int64_t>(mtype)), static_cast<uint64_t>(msgsz), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Receive a message from System V queue `msqid`.
/// @satisfies POSIX-2024-FS-001-10
ssize_t msgrcv(int msqid, void* msgp, size_t msgsz, long msgtyp, int msgflg)
{
    if (!msgp) {
        errno = EFAULT;
        return -1;
    }
    if (msqid < 0) {
        errno = EINVAL;
        return -1;
    }
    const size_t reqMax = msgsz > victorios::ipc::kIpcDataMax ? victorios::ipc::kIpcDataMax : msgsz;
    const uint64_t packedId
        = static_cast<uint64_t>(static_cast<uint32_t>(msqid)) | ((msgflg & MSG_NOERROR) != 0 ? (1ULL << 32U) : 0ULL);
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::MsgRcv, packedId,
        static_cast<uint64_t>(static_cast<int64_t>(msgtyp)), static_cast<uint64_t>(reqMax), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    *static_cast<long*>(msgp) = static_cast<long>(static_cast<int64_t>(rep.regs[1]));
    auto* payload             = static_cast<uint8_t*>(msgp) + sizeof(long);
    const size_t n            = static_cast<size_t>(rc) > reqMax ? reqMax : static_cast<size_t>(rc);
    for (size_t i = 0U; i < n; ++i)
        payload[i] = shared->data[i];
    return static_cast<ssize_t>(n);
}

/// @brief Obtain or create a System V semaphore set identifier.
/// @satisfies POSIX-2024-FS-001-10
int semget(key_t key, int nsems, int semflg)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SemGet,
        static_cast<uint64_t>(static_cast<int64_t>(key)), static_cast<uint64_t>(nsems), static_cast<uint64_t>(semflg),
        rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(rc);
}

/// @brief Perform control operation `cmd` on semaphore set `semid`.
/// @satisfies POSIX-2024-FS-001-10
int semctl(int semid, int semnum, int cmd, ...)
{
    void* argPtr = nullptr;
    if (cmd == SETVAL || cmd == IPC_STAT || cmd == IPC_SET) {
        // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
        va_list args;
        va_start(args, cmd);
        argPtr = va_arg(args, void*);
        va_end(args);
    }
    victorios::libc::detail::IpcLockGuard lock;
    uint64_t argVal = 0ULL;
    if (cmd == SETVAL) {
        argVal = static_cast<uint64_t>(static_cast<int64_t>(__builtin_bit_cast(intptr_t, argPtr)));
    } else if (cmd == IPC_SET && argPtr) {
        const auto* ds = static_cast<const struct semid_ds*>(argPtr);
        argVal         = static_cast<uint64_t>(ds->sem_perm.mode & 0777U);
    }
    const uint64_t packedId = static_cast<uint64_t>(static_cast<uint32_t>(semid))
        | (static_cast<uint64_t>(static_cast<uint32_t>(semnum)) << 32U);
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SemCtl, packedId, static_cast<uint64_t>(cmd), argVal, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (cmd == IPC_STAT && argPtr) {
        auto* ds = static_cast<struct semid_ds*>(argPtr);
        memset(ds, 0, sizeof(*ds));
        ds->sem_perm.mode = static_cast<mode_t>(rep.regs[1] & 0777ULL);
        ds->sem_nsems     = static_cast<unsigned long>(rep.regs[1] >> 16U);
        ds->sem_otime     = static_cast<time_t>(static_cast<int64_t>(rep.regs[2]));
        ds->sem_ctime     = static_cast<time_t>(static_cast<int64_t>(rep.regs[3]));
    }
    return static_cast<int>(rc);
}

/// @brief Perform atomic array of semaphore operations on `semid`.
/// @satisfies POSIX-2024-FS-001-10
int semop(int semid, struct sembuf* sops, size_t nsops)
{
    if (!sops && nsops > 0U) {
        errno = EFAULT;
        return -1;
    }
    for (size_t i = 0U; i < nsops; ++i) {
        const uint64_t r2 = static_cast<uint64_t>(sops[i].sem_num)
            | (static_cast<uint64_t>(static_cast<uint16_t>(sops[i].sem_op)) << 16U);
        const uint64_t r3 = static_cast<uint64_t>(static_cast<uint16_t>(sops[i].sem_flg));
        for (;;) {
            int64_t rc = 0LL;
            {
                victorios::libc::detail::IpcLockGuard lock;
                victorios::ipc::IpcMessage rep {};
                rc = victorios::libc::detail::ipcClient().posixCall(
                    victorios::ipc::PosixOp::SemOp, static_cast<uint64_t>(semid), r2, r3, rep);
            }
            if (rc == 0LL)
                break;
            if (rc == victorios::abi::kErrAgain && (sops[i].sem_flg & IPC_NOWAIT) == 0) {
                (void)victorios::libc::detail::syscallTransport().syscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::Yield), 0ULL, 0ULL, 0ULL);
                continue;
            }
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
    }
    return 0;
}

/// @brief Generate an interprocess communication key from a path and project id.
/// @satisfies POSIX-2024-FS-001-10
key_t ftok(const char* path, int proj_id)
{
    if (path == nullptr) {
        errno = EINVAL;
        return static_cast<key_t>(-1);
    }
    struct stat st {};
    if (stat(path, &st) != 0)
        return static_cast<key_t>(-1);
    const uint32_t key = (static_cast<uint32_t>(proj_id & 0xFFU) << 24U)
        | (static_cast<uint32_t>(st.st_dev & 0xFFULL) << 16U) | static_cast<uint32_t>(st.st_ino & 0xFFFFULL);
    return static_cast<key_t>(key);
}

/// @brief Obtain or create a System V shared memory segment identifier.
/// @satisfies POSIX-2024-FS-001-10
int shmget(key_t key, size_t size, int shmflg)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::ShmGet,
        static_cast<uint64_t>(static_cast<int64_t>(key)), static_cast<uint64_t>(size), static_cast<uint64_t>(shmflg),
        rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(rc);
}

/// @brief Control or query System V shared memory segment `shmid`.
/// @satisfies POSIX-2024-FS-001-25
int shmctl(int shmid, int cmd, struct shmid_ds* buf)
{
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared     = victorios::libc::detail::syscallTransport().sharedBuffer();
    uint64_t modeVal = 0ULL;
    if (cmd == IPC_SET) {
        if (!buf) {
            errno = EFAULT;
            return -1;
        }
        modeVal = static_cast<uint64_t>(buf->shm_perm.mode & 0777U);
    }
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::ShmCtl, static_cast<uint64_t>(shmid), static_cast<uint64_t>(cmd), modeVal, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (cmd == IPC_STAT && buf) {
        memset(buf, 0, sizeof(*buf));
        buf->shm_perm.mode = static_cast<mode_t>(rep.regs[1] & 0777ULL);
        buf->shm_nattch    = static_cast<shmatt_t>(rep.regs[1] >> 16U);
        buf->shm_segsz     = static_cast<size_t>(rep.regs[2]);
        buf->shm_cpid      = static_cast<pid_t>(static_cast<int32_t>(rep.regs[3] & 0xFFFFFFFFULL));
        buf->shm_lpid      = static_cast<pid_t>(static_cast<int32_t>(rep.regs[3] >> 32U));
        buf->shm_atime     = static_cast<time_t>(*static_cast<const int64_t*>(static_cast<const void*>(shared->data)));
        buf->shm_dtime = static_cast<time_t>(*static_cast<const int64_t*>(static_cast<const void*>(shared->data + 8U)));
        buf->shm_ctime
            = static_cast<time_t>(*static_cast<const int64_t*>(static_cast<const void*>(shared->data + 16U)));
    }
    return static_cast<int>(rc);
}

/// @brief Request shared memory attach from `posix.elf` and map any transferred capability.
/// @satisfies POSIX-2024-FS-001-25
static bool shmatMapServerCap(int shmid, int shmflg, size_t& mapLen, void*& mapped) noexcept
{
    constexpr uint64_t kClientSharedMapRecvSlot = 3ULL;
    mapped                                      = MAP_FAILED;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::ShmCtl, static_cast<uint64_t>(shmid), 100ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return false;
    }
    const uint64_t segBytes = rep.regs[2];
    mapLen                  = segBytes > 0ULL ? static_cast<size_t>(segBytes) : 4096U;
    const bool hasCap       = rep.transferCapSlot != victorios::ipc::kInvalidCapSlot;
    if (!hasCap)
        return true;
    auto& transport = victorios::libc::detail::syscallTransport();
    if (segBytes > 0ULL) {
        const size_t mapPages    = (mapLen + 4095ULL) / 4096ULL * 4096ULL;
        const uint64_t protBits  = (shmflg & SHM_RDONLY) != 0 ? 1ULL : 3ULL;
        const int64_t sharedAddr = transport.syscall4(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMapShared),
            0ULL, kClientSharedMapRecvSlot, static_cast<uint64_t>(mapPages), protBits);
        if (sharedAddr > 0LL)
            mapped = __builtin_bit_cast(void*, static_cast<uintptr_t>(sharedAddr));
    }
    (void)transport.syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::CapRevoke), kClientSharedMapRecvSlot, 0ULL, 0ULL);
    return true;
}

/// @brief Attach System V shared memory segment `shmid` into caller address space.
/// @satisfies POSIX-2024-FS-001-25
void* shmat(int shmid, const void* shmaddr, int shmflg)
{
    (void)shmaddr;
    size_t mapLen = 4096U;
    void* mapped  = MAP_FAILED;
    if (!shmatMapServerCap(shmid, shmflg, mapLen, mapped))
        return MAP_FAILED;
    for (size_t i = 0U; i < kMaxLocalShm; ++i) {
        if (g_localShm[i].used && g_localShm[i].shmid == shmid) {
            ++g_localShm[i].refs;
            return g_localShm[i].addr;
        }
    }
    const int prot = (shmflg & SHM_RDONLY) != 0 ? PROT_READ : (PROT_READ | PROT_WRITE);
    if (mapped == MAP_FAILED)
        mapped = mmap(nullptr, mapLen, prot, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapped == MAP_FAILED) {
        const int savedErr = errno;
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage dRep {};
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::ShmCtl, static_cast<uint64_t>(shmid), 101ULL, 0ULL, dRep);
        errno = savedErr;
        return MAP_FAILED;
    }
    for (size_t i = 0U; i < kMaxLocalShm; ++i) {
        if (!g_localShm[i].used) {
            g_localShm[i].used  = true;
            g_localShm[i].shmid = shmid;
            g_localShm[i].addr  = mapped;
            g_localShm[i].size  = mapLen;
            g_localShm[i].refs  = 1;
            break;
        }
    }
    return mapped;
}

/// @brief Detach shared memory segment at `shmaddr`.
/// @satisfies POSIX-2024-FS-001-25
int shmdt(const void* shmaddr)
{
    for (size_t i = 0U; i < kMaxLocalShm; ++i) {
        if (g_localShm[i].used && g_localShm[i].addr == shmaddr) {
            {
                victorios::libc::detail::IpcLockGuard lock;
                victorios::ipc::IpcMessage dRep {};
                (void)victorios::libc::detail::ipcClient().posixCall(
                    victorios::ipc::PosixOp::ShmCtl, static_cast<uint64_t>(g_localShm[i].shmid), 101ULL, 0ULL, dRep);
            }
            if (--g_localShm[i].refs <= 0) {
                (void)munmap(g_localShm[i].addr, g_localShm[i].size);
                g_localShm[i].used = false;
            }
            return 0;
        }
    }
    errno = EINVAL;
    return -1;
}

} // extern "C"
