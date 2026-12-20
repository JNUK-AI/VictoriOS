#ifndef _VICTORIOS_PWD_H
#define _VICTORIOS_PWD_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief User account database entry from `/etc/passwd`.
struct passwd {
    /// @brief Login user name.
    char* pw_name;
    /// @brief Encrypted password placeholder.
    char* pw_passwd;
    /// @brief Numeric user identifier.
    uid_t pw_uid;
    /// @brief Numeric primary group identifier.
    gid_t pw_gid;
    /// @brief User full name or comment field.
    char* pw_gecos;
    /// @brief Home directory path.
    char* pw_dir;
    /// @brief Default login shell path.
    char* pw_shell;
};

/// @brief Look up user account by login `name`.
/// @param name User login name string.
/// @return Pointer to static `passwd` record, or `NULL`.
struct passwd* getpwnam(const char* name);

/// @brief Look up user account by numeric `uid`.
/// @param uid User identifier.
/// @return Pointer to static `passwd` record, or `NULL`.
struct passwd* getpwuid(uid_t uid);

/// @brief Reentrant lookup of user account by login `name`.
/// @param name User login name string.
/// @param pwd Output `passwd` structure.
/// @param buf String storage buffer.
/// @param buflen Byte capacity of `buf`.
/// @param result Output pointer receiving `pwd` or `NULL`.
/// @return Zero on success, or positive `errno`.
int getpwnam_r(const char* name, struct passwd* pwd, char* buf, size_t buflen, struct passwd** result);

/// @brief Reentrant lookup of user account by numeric `uid`.
/// @param uid User identifier.
/// @param pwd Output `passwd` structure.
/// @param buf String storage buffer.
/// @param buflen Byte capacity of `buf`.
/// @param result Output pointer receiving `pwd` or `NULL`.
/// @return Zero on success, or positive `errno`.
int getpwuid_r(uid_t uid, struct passwd* pwd, char* buf, size_t buflen, struct passwd** result);

/// @brief Rewind `/etc/passwd` enumeration cursor.
void setpwent(void);

/// @brief Read next entry from `/etc/passwd`.
/// @return Pointer to static `passwd` record, or `NULL` at `EOF`.
struct passwd* getpwent(void);

/// @brief Close `/etc/passwd` enumeration stream.
void endpwent(void);

#ifdef __cplusplus
}
#endif

#endif
