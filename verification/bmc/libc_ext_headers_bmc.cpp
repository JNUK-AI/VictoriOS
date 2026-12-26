// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --no-library -ffreestanding -Ilibc/include
#define _DEFAULT_SOURCE 1
#include <alloca.h>
#include <byteswap.h>
#include <features.h>
#include <getopt.h>
#include <malloc.h>
#include <mntent.h>
#include <netinet/ip.h>
#include <netinet/ip_icmp.h>
#include <paths.h>
#include <pty.h>
#include <resolv.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <sys/param.h>
#include <sys/poll.h>
#include <sys/statfs.h>
#include <sys/syscall.h>
#include <sys/sysinfo.h>
#include <sys/sysmacros.h>
#include <sys/ttydefaults.h>
#include <sys/vfs.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);
extern "C" void __ESBMC_assert(bool, const char*);

/// @brief Bounded model checking entry point verifying all 20 extension libc headers.
/// @return Zero when every assertion holds.
int main()
{
    __ESBMC_assert(sizeof(alloca(4U)) > 0U, "alloca.h");
    const uint32_t symVal = __VERIFIER_nondet_uint();
    __ESBMC_assert(bswap_32(bswap_32(symVal)) == symVal, "byteswap.h involution");
    __ESBMC_assert(no_argument == 0 && required_argument == 1, "getopt.h");
    __ESBMC_assert(sizeof(struct mntent) > 0U, "mntent.h");
    __ESBMC_assert(IPVERSION == 4 && sizeof(struct iphdr) >= 20U, "netinet/ip.h");
    __ESBMC_assert(ICMP_ECHO != ICMP_ECHOREPLY, "netinet/ip_icmp.h");
    __ESBMC_assert(sizeof(&openpty) > 0U, "pty.h");
    __ESBMC_assert(sizeof(&dn_expand) > 0U, "resolv.h");
    __ESBMC_assert(TCGETS != TCSETS, "sys/ioctl.h");
    __ESBMC_assert(MAXPATHLEN > 0 && NBBY == 8, "sys/param.h");
    __ESBMC_assert(sizeof(struct statfs) > 0U, "sys/statfs.h");
    __ESBMC_assert(sizeof(&syscall) > 0U && SYS_read >= 0, "sys/syscall.h");
    __ESBMC_assert(sizeof(struct sysinfo) > 0U, "sys/sysinfo.h");
    const unsigned int maj = symVal & 0xFFU;
    const unsigned int min = (symVal >> 8U) & 0xFFU;
    const dev_t dev = makedev(maj, min);
    __ESBMC_assert(major(dev) == maj && minor(dev) == min, "sys/sysmacros.h roundtrip");
    __ESBMC_assert(CEOF != CEOL && CERASE != CKILL, "sys/ttydefaults.h");

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
