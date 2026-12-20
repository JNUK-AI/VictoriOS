#ifndef _VICTORIOS_SYS_SYSINFO_H
#define _VICTORIOS_SYS_SYSINFO_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief System uptime, load, and memory statistics returned by `sysinfo`.
struct sysinfo {
    /// @brief Seconds elapsed since boot.
    long uptime;
    /// @brief Fixed-point 1, 5, and 15 minute load averages.
    unsigned long loads[3];
    /// @brief Total usable physical memory.
    unsigned long totalram;
    /// @brief Available physical memory.
    unsigned long freeram;
    /// @brief Shared memory size.
    unsigned long sharedram;
    /// @brief Buffer memory size.
    unsigned long bufferram;
    /// @brief Total swap space size.
    unsigned long totalswap;
    /// @brief Free swap space size.
    unsigned long freeswap;
    /// @brief Current active process count.
    unsigned short procs;
    /// @brief Padding alignment bytes.
    unsigned short pad;
    /// @brief Total high memory size.
    unsigned long totalhigh;
    /// @brief Free high memory size.
    unsigned long freehigh;
    /// @brief Memory unit size in bytes.
    unsigned int mem_unit;
};

/// @brief Populate `info` with system uptime and memory statistics.
/// @param info Output `sysinfo` structure.
/// @return Zero on success, or `-1`.
int sysinfo(struct sysinfo* info);

#ifdef __cplusplus
}
#endif

#endif
