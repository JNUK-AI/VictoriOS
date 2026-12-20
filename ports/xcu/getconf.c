/* First-party POSIX.1-2024 getconf utility backed by sysconf, confstr, and pathconf. */
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int querySysconf(const char* var)
{
    int name = -1;
    if (strcmp(var, "_SC_PAGESIZE") == 0 || strcmp(var, "_SC_PAGE_SIZE") == 0
        || strcmp(var, "PAGESIZE") == 0 || strcmp(var, "PAGE_SIZE") == 0)
        name = _SC_PAGESIZE;
    else if (strcmp(var, "_SC_NPROCESSORS_CONF") == 0 || strcmp(var, "_NPROCESSORS_CONF") == 0)
        name = _SC_NPROCESSORS_CONF;
    else if (strcmp(var, "_SC_NPROCESSORS_ONLN") == 0 || strcmp(var, "_NPROCESSORS_ONLN") == 0)
        name = _SC_NPROCESSORS_ONLN;
    else if (strcmp(var, "_SC_OPEN_MAX") == 0 || strcmp(var, "OPEN_MAX") == 0)
        name = _SC_OPEN_MAX;
    else if (strcmp(var, "_SC_CLK_TCK") == 0 || strcmp(var, "CLK_TCK") == 0)
        name = _SC_CLK_TCK;
    else if (strcmp(var, "_SC_ARG_MAX") == 0 || strcmp(var, "ARG_MAX") == 0)
        name = _SC_ARG_MAX;
    else if (strcmp(var, "_SC_LINE_MAX") == 0 || strcmp(var, "LINE_MAX") == 0)
        name = _SC_LINE_MAX;
    else if (strcmp(var, "_SC_CHILD_MAX") == 0 || strcmp(var, "CHILD_MAX") == 0)
        name = _SC_CHILD_MAX;
    else if (strcmp(var, "_SC_NGROUPS_MAX") == 0 || strcmp(var, "NGROUPS_MAX") == 0)
        name = _SC_NGROUPS_MAX;
    else if (strcmp(var, "_SC_VERSION") == 0 || strcmp(var, "_POSIX_VERSION") == 0)
        name = _SC_VERSION;
    else if (strcmp(var, "_SC_XOPEN_VERSION") == 0 || strcmp(var, "_XOPEN_VERSION") == 0)
        name = _SC_XOPEN_VERSION;
    else if (strcmp(var, "_SC_2_VERSION") == 0 || strcmp(var, "_POSIX2_VERSION") == 0)
        name = _SC_2_VERSION;
    else if (strcmp(var, "_SC_2_UPE") == 0 || strcmp(var, "_POSIX2_UPE") == 0)
        name = _SC_2_UPE;
    else if (strcmp(var, "_SC_2_C_DEV") == 0 || strcmp(var, "_POSIX2_C_DEV") == 0)
        name = _SC_2_C_DEV;
    else if (strcmp(var, "_SC_2_SW_DEV") == 0 || strcmp(var, "_POSIX2_SW_DEV") == 0)
        name = _SC_2_SW_DEV;
    else if (strcmp(var, "_SC_LOGIN_NAME_MAX") == 0 || strcmp(var, "LOGIN_NAME_MAX") == 0)
        name = _SC_LOGIN_NAME_MAX;
    else if (strcmp(var, "_SC_SIGQUEUE_MAX") == 0 || strcmp(var, "SIGQUEUE_MAX") == 0)
        name = _SC_SIGQUEUE_MAX;
    else
        return -1;

    errno = 0;
    const long v = sysconf(name);
    if (v == -1L && errno != 0) {
        fprintf(stderr, "getconf: %s: %s\n", var, strerror(errno));
        return 1;
    }
    if (v == -1L)
        printf("undefined\n");
    else
        printf("%ld\n", v);
    return 0;
}

static int queryConfstr(const char* var)
{
    int name = -1;
    if (strcmp(var, "PATH") == 0 || strcmp(var, "_CS_PATH") == 0)
        name = _CS_PATH;
    else if (strcmp(var, "_CS_POSIX_VERSION") == 0)
        name = _CS_POSIX_VERSION;
    else if (strcmp(var, "_CS_V7_VERSION") == 0)
        name = _CS_V7_VERSION;
    else if (strcmp(var, "POSIX_V8_WIDTH_RESTRICTED_ENVS") == 0
        || strcmp(var, "POSIX_V8_ILP32_OFF32_CFLAGS") == 0
        || strcmp(var, "POSIX_V8_LP64_OFF64_CFLAGS") == 0) {
        printf("\n");
        return 0;
    } else
        return -1;

    char buf[256];
    const size_t n = confstr(name, buf, sizeof(buf));
    if (n == 0U) {
        fprintf(stderr, "getconf: %s unavailable\n", var);
        return 1;
    }
    printf("%s\n", buf);
    return 0;
}

static int queryPathconf(const char* var, const char* path)
{
    int name = -1;
    if (strcmp(var, "PATH_MAX") == 0 || strcmp(var, "_PC_PATH_MAX") == 0)
        name = _PC_PATH_MAX;
    else if (strcmp(var, "NAME_MAX") == 0 || strcmp(var, "_PC_NAME_MAX") == 0)
        name = _PC_NAME_MAX;
    else if (strcmp(var, "LINK_MAX") == 0 || strcmp(var, "_PC_LINK_MAX") == 0)
        name = _PC_LINK_MAX;
    else if (strcmp(var, "PIPE_BUF") == 0 || strcmp(var, "_PC_PIPE_BUF") == 0)
        name = _PC_PIPE_BUF;
    else
        return -1;

    errno = 0;
    const long v = pathconf(path, name);
    if (v == -1L && errno != 0) {
        fprintf(stderr, "getconf: %s (%s): %s\n", var, path, strerror(errno));
        return 1;
    }
    if (v == -1L)
        printf("undefined\n");
    else
        printf("%ld\n", v);
    return 0;
}

int main(int argc, char** argv)
{
    int idx = 1;
    if (idx < argc && strcmp(argv[idx], "-v") == 0) {
        idx += 2;
        if (idx > argc) {
            fprintf(stderr, "usage: getconf [-v specification] system_var | path_var pathname\n");
            return 1;
        }
    }
    if (idx >= argc) {
        fprintf(stderr, "usage: getconf [-v specification] system_var | path_var pathname\n");
        return 1;
    }

    const char* var = argv[idx];
    if (idx + 1 < argc) {
        const int rc = queryPathconf(var, argv[idx + 1]);
        if (rc >= 0)
            return rc;
        fprintf(stderr, "getconf: unknown path variable %s\n", var);
        return 1;
    }

    int rc = querySysconf(var);
    if (rc >= 0)
        return rc;
    rc = queryConfstr(var);
    if (rc >= 0)
        return rc;

    fprintf(stderr, "getconf: unknown variable %s\n", var);
    return 1;
}
