#ifndef _VICTORIOS_UTMPX_H
#define _VICTORIOS_UTMPX_H

#include <sys/time.h>
#include <sys/types.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Empty slot marker.
#define EMPTY 0
/// @brief User login process record.
#define USER_PROCESS 7
/// @brief System boot record.
#define BOOT_TIME 2
/// @brief Login name length.
#define UT_LINESIZE 32
/// @brief User name length.
#define UT_NAMESIZE 32
/// @brief Host name length.
#define UT_HOSTSIZE 256

/// @brief Login record mirroring `struct utmpx`.
struct utmpx {
    /// @brief Record type (`EMPTY`, `USER_PROCESS`, `BOOT_TIME`).
    short ut_type;
    /// @brief Process identifier.
    pid_t ut_pid;
    /// @brief Terminal line name.
    char ut_line[UT_LINESIZE];
    /// @brief Device id string.
    char ut_id[4];
    /// @brief User login name.
    char ut_user[UT_NAMESIZE];
    /// @brief Host name.
    char ut_host[UT_HOSTSIZE];
    /// @brief Session entry timestamp.
    struct timeval ut_tv;
    /// @brief Reserved address words.
    int32_t ut_addr_v6[4];
};

/// @brief Rewind the utmpx database cursor.
void setutxent(void);

/// @brief Return the next utmpx entry.
/// @return Pointer to the static next entry, or `NULL` at end.
struct utmpx* getutxent(void);

/// @brief Return the next entry matching `ut` by id.
/// @param ut Template entry.
/// @return Pointer to the static match, or `NULL`.
struct utmpx* getutxid(const struct utmpx* ut);

/// @brief Return the next entry matching `ut` by line.
/// @param ut Template entry.
/// @return Pointer to the static match, or `NULL`.
struct utmpx* getutxline(const struct utmpx* ut);

/// @brief Append an entry to the database.
/// @param ut Entry to write.
/// @return Pointer to the written entry, or `NULL`.
struct utmpx* pututxline(const struct utmpx* ut);

/// @brief Close the utmpx database.
void endutxent(void);

/// @brief Change the database file (no-op for the in-memory database).
/// @param file Ignored path.
/// @return Zero on success.
int utmpxname(const char* file);

/// @brief `utmpx` record type constants.
#define OLD_TIME 4
#define NEW_TIME 3
#define RUN_LVL 1
#define INIT_PROCESS 5
#define LOGIN_PROCESS 6
#define DEAD_PROCESS 8

#ifdef __cplusplus
}
#endif

#endif
