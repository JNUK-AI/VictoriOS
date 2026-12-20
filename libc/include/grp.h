#ifndef _VICTORIOS_GRP_H
#define _VICTORIOS_GRP_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Group database entry from `/etc/group`.
struct group {
    /// @brief Group name.
    char* gr_name;
    /// @brief Encrypted group password placeholder.
    char* gr_passwd;
    /// @brief Numeric group identifier.
    gid_t gr_gid;
    /// @brief `NULL`-terminated array of member user names.
    char** gr_mem;
};

/// @brief Look up group entry by `name`.
/// @param name Group name string.
/// @return Pointer to static `group` record, or `NULL`.
struct group* getgrnam(const char* name);

/// @brief Look up group entry by numeric `gid`.
/// @param gid Group identifier.
/// @return Pointer to static `group` record, or `NULL`.
struct group* getgrgid(gid_t gid);

/// @brief Reentrant lookup of group entry by `name`.
/// @param name Group name string.
/// @param grp Output `group` structure.
/// @param buf String storage buffer.
/// @param buflen Byte capacity of `buf`.
/// @param result Output pointer receiving `grp` or `NULL`.
/// @return Zero on success, or positive `errno`.
int getgrnam_r(const char* name, struct group* grp, char* buf, size_t buflen, struct group** result);

/// @brief Reentrant lookup of group entry by numeric `gid`.
/// @param gid Group identifier.
/// @param grp Output `group` structure.
/// @param buf String storage buffer.
/// @param buflen Byte capacity of `buf`.
/// @param result Output pointer receiving `grp` or `NULL`.
/// @return Zero on success, or positive `errno`.
int getgrgid_r(gid_t gid, struct group* grp, char* buf, size_t buflen, struct group** result);

/// @brief Rewind `/etc/group` enumeration cursor.
void setgrent(void);

/// @brief Read next entry from `/etc/group`.
/// @return Pointer to static `group` record, or `NULL` at `EOF`.
struct group* getgrent(void);

/// @brief Close `/etc/group` enumeration stream.
void endgrent(void);

#ifdef __cplusplus
}
#endif

#endif
