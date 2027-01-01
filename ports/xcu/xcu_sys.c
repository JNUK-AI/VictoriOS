/* Sovereign POSIX.1-2024 system, inspection, formatting, and control utilities. */
#include "xcu.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <grp.h>
#include <limits.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

int xcu_true(int argc, char** argv)
{
    (void)argc;
    (void)argv;
    return 0;
}

int xcu_false(int argc, char** argv)
{
    (void)argc;
    (void)argv;
    return 1;
}

int xcu_echo(int argc, char** argv)
{
    int noNl = 0;
    int i    = 1;
    if (i < argc && strcmp(argv[i], "-n") == 0) {
        noNl = 1;
        ++i;
    }
    for (; i < argc; ++i) {
        if (i > (noNl ? 2 : 1))
            putchar(' ');
        fputs(argv[i], stdout);
    }
    if (!noNl)
        putchar('\n');
    return ferror(stdout) ? 1 : 0;
}

int xcu_pwd(int argc, char** argv)
{
    int physical = 0;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-P") == 0)
            physical = 1;
        else if (strcmp(argv[i], "-L") == 0)
            physical = 0;
    }
    if (!physical) {
        const char* envPwd = getenv("PWD");
        if (envPwd != NULL && envPwd[0] == '/') {
            puts(envPwd);
            return 0;
        }
    }
    char buf[PATH_MAX];
    if (getcwd(buf, sizeof(buf)) == NULL) {
        fprintf(stderr, "pwd: %s\n", strerror(errno));
        return 1;
    }
    puts(buf);
    return 0;
}

int xcu_date(int argc, char** argv)
{
    int utc = 0;
    int i   = 1;
    while (i < argc && argv[i][0] == '-') {
        if (strcmp(argv[i], "-u") == 0)
            utc = 1;
        else if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        ++i;
    }
    const char* fmt = (i < argc && argv[i][0] == '+') ? argv[i] + 1 : "%a %b %e %H:%M:%S %Z %Y";
    time_t now      = time(NULL);
    struct tm* tm   = utc ? gmtime(&now) : localtime(&now);
    if (tm == NULL)
        return 1;
    char buf[256];
    if (strftime(buf, sizeof(buf), fmt, tm) == 0U && fmt[0] != '\0')
        return 1;
    puts(buf);
    return 0;
}

int xcu_df(int argc, char** argv)
{
    int kb = 0;
    int i  = 1;
    while (i < argc && argv[i][0] == '-') {
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == 'k')
                kb = 1;
        }
        ++i;
    }
    const char* path = (i < argc) ? argv[i] : "/";
    struct statvfs sv;
    if (statvfs(path, &sv) != 0) {
        fprintf(stderr, "df: %s: %s\n", path, strerror(errno));
        return 1;
    }
    unsigned long long bsize = sv.f_frsize > 0U ? (unsigned long long)sv.f_frsize : 512ULL;
    unsigned long long total = (unsigned long long)sv.f_blocks * bsize;
    unsigned long long avail = (unsigned long long)sv.f_bavail * bsize;
    unsigned long long used  = total > avail ? total - avail : 0ULL;
    unsigned long long div   = kb ? 1024ULL : 512ULL;
    unsigned long long pct   = total > 0ULL ? (used * 100ULL) / total : 0ULL;
    printf("Filesystem %s-blocks Used Available Capacity Mounted on\n", kb ? "1024" : "512");
    printf("rootfs %llu %llu %llu %llu%% %s\n", total / div, used / div, avail / div, pct, path);
    return 0;
}

static unsigned long long sys_du_walk(const char* path, int all, int summarize, int depth, int isRoot)
{
    if (depth > 32)
        return 0ULL;
    struct stat st;
    if (lstat(path, &st) != 0)
        return 0ULL;
    unsigned long long kb = ((unsigned long long)st.st_size + 1023ULL) / 1024ULL;
    if (S_ISDIR(st.st_mode)) {
        DIR* dir = opendir(path);
        if (dir != NULL) {
            struct dirent* ent;
            while ((ent = readdir(dir)) != NULL) {
                if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
                    continue;
                char child[PATH_MAX];
                snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
                kb += sys_du_walk(child, all, summarize, depth + 1, 0);
            }
            (void)closedir(dir);
        }
        if (!summarize || isRoot)
            printf("%llu\t%s\n", kb, path);
    } else if (all || isRoot) {
        printf("%llu\t%s\n", kb, path);
    }
    return kb;
}

int xcu_du(int argc, char** argv)
{
    int all = 0, summarize = 0;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == 'a')
                all = 1;
            else if (*p == 's')
                summarize = 1;
        }
        ++i;
    }
    if (i >= argc) {
        (void)sys_du_walk(".", all, summarize, 0, 1);
        return 0;
    }
    for (; i < argc; ++i)
        (void)sys_du_walk(argv[i], all, summarize, 0, 1);
    return 0;
}

int xcu_env(int argc, char** argv)
{
    extern char** environ;
    int ignoreEnv = 0;
    int i         = 1;
    while (i < argc && strcmp(argv[i], "-i") == 0) {
        ignoreEnv = 1;
        ++i;
    }
    if (ignoreEnv)
        environ = NULL;
    while (i < argc && strchr(argv[i], '=') != NULL) {
        (void)putenv(argv[i]);
        ++i;
    }
    if (i >= argc) {
        if (environ != NULL) {
            for (char** e = environ; *e != NULL; ++e)
                puts(*e);
        }
        return 0;
    }
    execvp(argv[i], argv + i);
    fprintf(stderr, "env: %s: %s\n", argv[i], strerror(errno));
    return errno == ENOENT ? 127 : 126;
}

static int expr_is_int(const char* s, long long* out)
{
    if (s == NULL || s[0] == '\0')
        return 0;
    char* end = NULL;
    *out      = strtoll(s, &end, 10);
    return *end == '\0';
}

int xcu_expr(int argc, char** argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: expr expression\n");
        return 2;
    }
    if (argc == 2) {
        puts(argv[1]);
        return (argv[1][0] == '\0' || strcmp(argv[1], "0") == 0) ? 1 : 0;
    }
    if (argc == 4) {
        const char* a  = argv[1];
        const char* op = argv[2];
        const char* b  = argv[3];
        long long x = 0, y = 0;
        if (expr_is_int(a, &x) && expr_is_int(b, &y)) {
            if (strcmp(op, "+") == 0) {
                const long long r = (long long)((unsigned long long)x + (unsigned long long)y);
                printf("%lld\n", r);
                return (r == 0) ? 1 : 0;
            }
            if (strcmp(op, "-") == 0) {
                const long long r = (long long)((unsigned long long)x - (unsigned long long)y);
                printf("%lld\n", r);
                return (r == 0) ? 1 : 0;
            }
            if (strcmp(op, "*") == 0) {
                const long long r = (long long)((unsigned long long)x * (unsigned long long)y);
                printf("%lld\n", r);
                return (r == 0) ? 1 : 0;
            }
            if (strcmp(op, "/") == 0) {
                if (y == 0 || (x == LLONG_MIN && y == -1))
                    return 2;
                printf("%lld\n", x / y);
                return (x / y == 0) ? 1 : 0;
            }
            if (strcmp(op, "%") == 0) {
                if (y == 0 || (x == LLONG_MIN && y == -1))
                    return 2;
                printf("%lld\n", x % y);
                return (x % y == 0) ? 1 : 0;
            }
            if (strcmp(op, "=") == 0) {
                puts(x == y ? "1" : "0");
                return x == y ? 0 : 1;
            }
            if (strcmp(op, "!=") == 0) {
                puts(x != y ? "1" : "0");
                return x != y ? 0 : 1;
            }
            if (strcmp(op, "<") == 0) {
                puts(x < y ? "1" : "0");
                return x < y ? 0 : 1;
            }
            if (strcmp(op, "<=") == 0) {
                puts(x <= y ? "1" : "0");
                return x <= y ? 0 : 1;
            }
            if (strcmp(op, ">") == 0) {
                puts(x > y ? "1" : "0");
                return x > y ? 0 : 1;
            }
            if (strcmp(op, ">=") == 0) {
                puts(x >= y ? "1" : "0");
                return x >= y ? 0 : 1;
            }
        }
        if (strcmp(op, "=") == 0) {
            int eq = strcmp(a, b) == 0;
            puts(eq ? "1" : "0");
            return eq ? 0 : 1;
        }
        if (strcmp(op, "!=") == 0) {
            int ne = strcmp(a, b) != 0;
            puts(ne ? "1" : "0");
            return ne ? 0 : 1;
        }
        if (strcmp(op, "|") == 0) {
            const char* res = (a[0] != '\0' && strcmp(a, "0") != 0) ? a : b;
            puts(res);
            return (res[0] == '\0' || strcmp(res, "0") == 0) ? 1 : 0;
        }
        if (strcmp(op, "&") == 0) {
            int ok = (a[0] != '\0' && strcmp(a, "0") != 0 && b[0] != '\0' && strcmp(b, "0") != 0);
            puts(ok ? a : "0");
            return ok ? 0 : 1;
        }
    }
    return 2;
}

int xcu_file(int argc, char** argv)
{
    int noFollow = 0;
    int i        = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "-h") == 0)
            noFollow = 1;
        ++i;
    }
    if (i >= argc)
        return 1;
    for (; i < argc; ++i) {
        struct stat st;
        int rc = noFollow ? lstat(argv[i], &st) : stat(argv[i], &st);
        if (rc != 0) {
            printf("%s: cannot open (%s)\n", argv[i], strerror(errno));
            continue;
        }
        if (S_ISDIR(st.st_mode))
            printf("%s: directory\n", argv[i]);
        else if (S_ISLNK(st.st_mode))
            printf("%s: symbolic link\n", argv[i]);
        else if (S_ISFIFO(st.st_mode))
            printf("%s: fifo (named pipe)\n", argv[i]);
        else if (st.st_size == 0)
            printf("%s: empty\n", argv[i]);
        else {
            unsigned char magic[4] = { 0 };
            int fd                 = open(argv[i], O_RDONLY);
            ssize_t n              = (fd >= 0) ? read(fd, magic, sizeof(magic)) : 0;
            if (fd >= 0)
                (void)close(fd);
            if (n >= 4 && magic[0] == 0x7F && magic[1] == 'E' && magic[2] == 'L' && magic[3] == 'F')
                printf("%s: ELF executable\n", argv[i]);
            else if (n >= 2 && magic[0] == '#' && magic[1] == '!')
                printf("%s: script text executable\n", argv[i]);
            else
                printf("%s: ASCII text or data\n", argv[i]);
        }
    }
    return 0;
}

static void sys_find_walk(const char* path, const char* namePat, char typeFilter, int print0, int maxDepth, int depth)
{
    if (maxDepth >= 0 && depth > maxDepth)
        return;
    struct stat st;
    if (lstat(path, &st) != 0)
        return;
    int match = 1;
    if (namePat != NULL) {
        const char* base = strrchr(path, '/');
        base             = base != NULL ? base + 1 : path;
        if (fnmatch(namePat, base, 0) != 0)
            match = 0;
    }
    if (typeFilter != '\0') {
        if (typeFilter == 'f' && !S_ISREG(st.st_mode))
            match = 0;
        else if (typeFilter == 'd' && !S_ISDIR(st.st_mode))
            match = 0;
        else if (typeFilter == 'l' && !S_ISLNK(st.st_mode))
            match = 0;
    }
    if (match) {
        fputs(path, stdout);
        putchar(print0 ? '\0' : '\n');
    }
    if (S_ISDIR(st.st_mode) && depth < 32) {
        DIR* dir = opendir(path);
        if (dir != NULL) {
            struct dirent* ent;
            while ((ent = readdir(dir)) != NULL) {
                if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
                    continue;
                char child[PATH_MAX];
                if (strcmp(path, "/") == 0)
                    snprintf(child, sizeof(child), "/%s", ent->d_name);
                else
                    snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
                sys_find_walk(child, namePat, typeFilter, print0, maxDepth, depth + 1);
            }
            (void)closedir(dir);
        }
    }
}

int xcu_find(int argc, char** argv)
{
    const char* root    = (argc > 1 && argv[1][0] != '-') ? argv[1] : ".";
    int i               = (argc > 1 && argv[1][0] != '-') ? 2 : 1;
    const char* namePat = NULL;
    char typeFilter     = '\0';
    int print0          = 0;
    int maxDepth        = -1;
    while (i < argc) {
        if (strcmp(argv[i], "-name") == 0 && i + 1 < argc)
            namePat = argv[++i];
        else if (strcmp(argv[i], "-type") == 0 && i + 1 < argc)
            typeFilter = argv[++i][0];
        else if (strcmp(argv[i], "-maxdepth") == 0 && i + 1 < argc)
            maxDepth = (int)strtol(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "-print0") == 0)
            print0 = 1;
        else if (strcmp(argv[i], "-print") == 0)
            print0 = 0;
        ++i;
    }
    sys_find_walk(root, namePat, typeFilter, print0, maxDepth, 0);
    return 0;
}

int xcu_id(int argc, char** argv)
{
    int uFlag = 0, gFlag = 0, GFlag = 0, nFlag = 0, rFlag = 0;
    for (int i = 1; i < argc && argv[i][0] == '-'; ++i) {
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == 'u')
                uFlag = 1;
            else if (*p == 'g')
                gFlag = 1;
            else if (*p == 'G')
                GFlag = 1;
            else if (*p == 'n')
                nFlag = 1;
            else if (*p == 'r')
                rFlag = 1;
        }
    }
    uid_t uid         = rFlag ? getuid() : geteuid();
    gid_t gid         = rFlag ? getgid() : getegid();
    struct passwd* pw = getpwuid(uid);
    struct group* gr  = getgrgid(gid);
    if (uFlag) {
        if (nFlag && pw != NULL)
            puts(pw->pw_name);
        else
            printf("%lu\n", (unsigned long)uid);
        return 0;
    }
    if (gFlag || GFlag) {
        if (nFlag && gr != NULL)
            puts(gr->gr_name);
        else
            printf("%lu\n", (unsigned long)gid);
        return 0;
    }
    printf("uid=%lu(%s) gid=%lu(%s) groups=%lu(%s)\n", (unsigned long)uid, pw != NULL ? pw->pw_name : "unknown",
        (unsigned long)gid, gr != NULL ? gr->gr_name : "unknown", (unsigned long)gid,
        gr != NULL ? gr->gr_name : "unknown");
    return 0;
}

int xcu_kill(int argc, char** argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: kill [-s sig | -l] pid ...\n");
        return 1;
    }
    int i = 1;
    if (strcmp(argv[i], "-l") == 0) {
        puts("HUP INT QUIT ILL TRAP ABRT BUS FPE KILL USR1 SEGV USR2 PIPE ALRM TERM");
        return 0;
    }
    int sig = SIGTERM;
    if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
        const char* s = argv[++i];
        if (str2sig(s, &sig) != 0)
            sig = (int)strtol(s, NULL, 10);
        ++i;
    } else if (argv[i][0] == '-' && argv[i][1] != '\0') {
        if (isdigit((unsigned char)argv[i][1]))
            sig = (int)strtol(argv[i] + 1, NULL, 10);
        else if (str2sig(argv[i] + 1, &sig) != 0)
            return 1;
        ++i;
    }
    int status = 0;
    for (; i < argc; ++i) {
        pid_t pid = (pid_t)strtol(argv[i], NULL, 10);
        if (kill(pid, sig) != 0) {
            fprintf(stderr, "kill: %d: %s\n", (int)pid, strerror(errno));
            status = 1;
        }
    }
    return status;
}

int xcu_link(int argc, char** argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: link file1 file2\n");
        return 1;
    }
    if (link(argv[1], argv[2]) != 0) {
        fprintf(stderr, "link: %s\n", strerror(errno));
        return 1;
    }
    return 0;
}

int xcu_unlink(int argc, char** argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: unlink file\n");
        return 1;
    }
    if (unlink(argv[1]) != 0) {
        fprintf(stderr, "unlink: %s\n", strerror(errno));
        return 1;
    }
    return 0;
}

int xcu_logname(int argc, char** argv)
{
    (void)argc;
    (void)argv;
    struct passwd* pw = getpwuid(getuid());
    const char* name  = (pw != NULL) ? pw->pw_name : getenv("LOGNAME");
    if (name == NULL || name[0] == '\0')
        return 1;
    puts(name);
    return 0;
}

int xcu_man(int argc, char** argv)
{
    int i = 1;
    if (i < argc && strcmp(argv[i], "-k") == 0) {
        DIR* d = opendir("/usr/share/man/man1");
        if (d == NULL)
            return 1;
        struct dirent* e;
        while ((e = readdir(d)) != NULL) {
            if (e->d_name[0] != '.')
                puts(e->d_name);
        }
        (void)closedir(d);
        return 0;
    }
    if (i < argc && isdigit((unsigned char)argv[i][0]) && argv[i][1] == '\0')
        ++i;
    if (i >= argc) {
        fprintf(stderr, "usage: man [section] name\n");
        return 1;
    }
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "/usr/share/man/man1/%s.1", argv[i]);
    if (access(path, R_OK) != 0) {
        fprintf(stderr, "man: no entry for %s\n", argv[i]);
        return 1;
    }
    char* nargv[] = { "nroff", "-mandoc", path, NULL };
    optind        = 1;
    return xcu_nroff(3, nargv);
}
