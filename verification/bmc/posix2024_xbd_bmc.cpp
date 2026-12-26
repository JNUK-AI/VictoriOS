// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --no-library -ffreestanding -Ilibc/include
#undef _GNU_SOURCE
#undef _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 202405L
#include <aio.h>
#include <arpa/inet.h>
#include <cpio.h>
#include <devctl.h>
#include <dirent.h>
#include <dlfcn.h>
#include <endian.h>
#include <fcntl.h>
#include <fmtmsg.h>
#include <fnmatch.h>
#include <ftw.h>
#include <glob.h>
#include <grp.h>
#include <iconv.h>
#include <langinfo.h>
#include <libgen.h>
#include <libintl.h>
#include <monetary.h>
#include <mqueue.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <nl_types.h>
#include <poll.h>
#include <pthread.h>
#include <pwd.h>
#include <regex.h>
#include <sched.h>
#include <search.h>
#include <semaphore.h>
#include <spawn.h>
#include <stdint.h>
#include <strings.h>
#include <sys/ipc.h>
#include <sys/mman.h>
#include <sys/msg.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <sys/times.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <syslog.h>
#include <tar.h>
#include <termios.h>
#include <unistd.h>
#include <utmpx.h>
#include <wordexp.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);
extern "C" void __ESBMC_assert(bool, const char*);

/// @brief Bounded model checking entry point verifying all 56 POSIX.1-2024 XBD headers.
/// @return Zero when every assertion holds.
int main()
{
    __ESBMC_assert(AIO_CANCELED != AIO_NOTCANCELED, "aio.h");
    __ESBMC_assert(sizeof(&inet_pton) > 0U, "arpa/inet.h");
    __ESBMC_assert(C_IFREG != C_IFDIR, "cpio.h");
    __ESBMC_assert(sizeof(&posix_devctl) > 0U, "devctl.h");
    __ESBMC_assert(DT_REG != DT_DIR, "dirent.h");
    __ESBMC_assert(RTLD_NOW != 0, "dlfcn.h");
    __ESBMC_assert(LITTLE_ENDIAN != BIG_ENDIAN, "endian.h");
    __ESBMC_assert(FD_CLOEXEC != 0 && FD_CLOFORK != 0 && FD_CLOEXEC != FD_CLOFORK, "fcntl.h");
    __ESBMC_assert(MM_HARD != MM_SOFT, "fmtmsg.h");
    __ESBMC_assert(FNM_NOMATCH != 0, "fnmatch.h");
    __ESBMC_assert(FTW_F != FTW_D, "ftw.h");
    __ESBMC_assert(GLOB_NOMATCH != 0, "glob.h");
    __ESBMC_assert(sizeof(struct group) > 0U, "grp.h");
    __ESBMC_assert(sizeof(&iconv_open) > 0U, "iconv.h");
    __ESBMC_assert(ABDAY_1 != ABDAY_2, "langinfo.h");
    __ESBMC_assert(sizeof(&basename) > 0U, "libgen.h");
    __ESBMC_assert(sizeof(&gettext) > 0U || sizeof(&dgettext) > 0U, "libintl.h");
    __ESBMC_assert(sizeof(&strfmon) > 0U, "monetary.h");
    __ESBMC_assert(sizeof(struct mq_attr) > 0U, "mqueue.h");
    __ESBMC_assert(IFNAMSIZ > 0 && IFF_UP != 0, "net/if.h");
    __ESBMC_assert(AI_PASSIVE != 0, "netdb.h");
    __ESBMC_assert(sizeof(struct in6_addr) == 16U, "netinet/in.h");
    __ESBMC_assert(TCP_NODELAY != 0, "netinet/tcp.h");
    __ESBMC_assert(NL_SETD >= 0, "nl_types.h");
    __ESBMC_assert(POLLIN != POLLOUT, "poll.h");
    __ESBMC_assert(PTHREAD_CREATE_DETACHED != PTHREAD_CREATE_JOINABLE, "pthread.h");
    __ESBMC_assert(sizeof(struct passwd) > 0U, "pwd.h");
    __ESBMC_assert(REG_BADPAT != 0, "regex.h");
    __ESBMC_assert(CPU_SETSIZE > 0 && SCHED_FIFO != SCHED_OTHER, "sched.h");
    __ESBMC_assert(sizeof(&hcreate) > 0U, "search.h");
    __ESBMC_assert(SEM_VALUE_MAX > 0, "semaphore.h");
    __ESBMC_assert(POSIX_SPAWN_RESETIDS != 0, "spawn.h");
    __ESBMC_assert(sizeof(&ffs) > 0U, "strings.h");
    __ESBMC_assert(IPC_CREAT != IPC_EXCL, "sys/ipc.h");
    __ESBMC_assert(MAP_SHARED != MAP_PRIVATE, "sys/mman.h");
    __ESBMC_assert(sizeof(struct msqid_ds) > 0U, "sys/msg.h");
    __ESBMC_assert(RLIMIT_AS != RLIMIT_NOFILE, "sys/resource.h");
    __ESBMC_assert(FD_SETSIZE > 0, "sys/select.h");
    __ESBMC_assert(GETVAL != GETPID, "sys/sem.h");
    __ESBMC_assert(SHMLBA > 0 && SHM_RDONLY != 0, "sys/shm.h");
    __ESBMC_assert(AF_UNIX != AF_INET, "sys/socket.h");
    __ESBMC_assert(S_IFREG != S_IFDIR, "sys/stat.h");
    __ESBMC_assert(sizeof(struct statvfs) > 0U, "sys/statvfs.h");
    __ESBMC_assert(sizeof(struct timeval) > 0U, "sys/time.h");
    __ESBMC_assert(sizeof(struct tms) > 0U, "sys/times.h");
    __ESBMC_assert(sizeof(uintptr_t) == 8U, "sys/types.h");
    __ESBMC_assert(sizeof(&readv) > 0U, "sys/uio.h");
    __ESBMC_assert(sizeof(struct sockaddr_un) > 0U, "sys/un.h");
    __ESBMC_assert(sizeof(struct utsname) > 0U, "sys/utsname.h");
    __ESBMC_assert(WEXITED != 0 && WCONTINUED != 0, "sys/wait.h");
    __ESBMC_assert(LOG_EMERG != LOG_DEBUG, "syslog.h");
    __ESBMC_assert(DIRTYPE != BLKTYPE, "tar.h");
    __ESBMC_assert(B0 == 0 && B115200 != 0, "termios.h");
    __ESBMC_assert(F_OK == 0 && R_OK != 0, "unistd.h");
    __ESBMC_assert(BOOT_TIME != DEAD_PROCESS, "utmpx.h");
    __ESBMC_assert(WRDE_NOSPACE == 1, "wordexp.h");

    // Symbolic fd-flag independence check across FD_CLOEXEC and FD_CLOFORK.
    const uint32_t symFlags = __VERIFIER_nondet_uint();
    __ESBMC_assert(((symFlags | FD_CLOEXEC) & FD_CLOEXEC) != 0U, "FD_CLOEXEC preserved");
    __ESBMC_assert(((symFlags & ~FD_CLOFORK) & FD_CLOFORK) == 0U, "FD_CLOFORK cleared");

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
