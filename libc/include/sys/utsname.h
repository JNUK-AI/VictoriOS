#ifndef _VICTORIOS_SYS_UTSNAME_H
#define _VICTORIOS_SYS_UTSNAME_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief System identification strings returned by `uname`.
struct utsname {
    /// @brief Operating system name.
    char sysname[65];
    /// @brief Network node hostname.
    char nodename[65];
    /// @brief Operating system release string.
    char release[65];
    /// @brief Operating system version string.
    char version[65];
    /// @brief Hardware architecture identifier.
    char machine[65];
    /// @brief Network domain name.
    char domainname[65];
};

/// @brief Populate `buf` with kernel and host identification strings.
/// @param buf Output `utsname` structure.
/// @return Zero on success, or `-1`.
int uname(struct utsname* buf);

#ifdef __cplusplus
}
#endif

#endif
