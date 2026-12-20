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
    int i = 1;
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
    int i = 1;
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
    time_t now = time(NULL);
    struct tm* tm = utc ? gmtime(&now) : localtime(&now);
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
    int i = 1;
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
    unsigned long long used = total > avail ? total - avail : 0ULL;
    unsigned long long div = kb ? 1024ULL : 512ULL;
    unsigned long long pct = total > 0ULL ? (used * 100ULL) / total : 0ULL;
    printf("Filesystem %s-blocks Used Available Capacity Mounted on\n", kb ? "1024" : "512");
    printf("rootfs %llu %llu %llu %llu%% %s\n",
        total / div, used / div, avail / div, pct, path);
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
    int i = 1;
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
    *out = strtoll(s, &end, 10);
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
        const char* a = argv[1];
        const char* op = argv[2];
        const char* b = argv[3];
        long long x = 0, y = 0;
        if (expr_is_int(a, &x) && expr_is_int(b, &y)) {
            if (strcmp(op, "+") == 0) {
                printf("%lld\n", x + y);
                return (x + y == 0) ? 1 : 0;
            }
            if (strcmp(op, "-") == 0) {
                printf("%lld\n", x - y);
                return (x - y == 0) ? 1 : 0;
            }
            if (strcmp(op, "*") == 0) {
                printf("%lld\n", x * y);
                return (x * y == 0) ? 1 : 0;
            }
            if (strcmp(op, "/") == 0) {
                if (y == 0)
                    return 2;
                printf("%lld\n", x / y);
                return (x / y == 0) ? 1 : 0;
            }
            if (strcmp(op, "%") == 0) {
                if (y == 0)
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
    int i = 1;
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
            int fd = open(argv[i], O_RDONLY);
            ssize_t n = (fd >= 0) ? read(fd, magic, sizeof(magic)) : 0;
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
        base = base != NULL ? base + 1 : path;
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
    const char* root = (argc > 1 && argv[1][0] != '-') ? argv[1] : ".";
    int i = (argc > 1 && argv[1][0] != '-') ? 2 : 1;
    const char* namePat = NULL;
    char typeFilter = '\0';
    int print0 = 0;
    int maxDepth = -1;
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
    uid_t uid = rFlag ? getuid() : geteuid();
    gid_t gid = rFlag ? getgid() : getegid();
    struct passwd* pw = getpwuid(uid);
    struct group* gr = getgrgid(gid);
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
    printf("uid=%lu(%s) gid=%lu(%s) groups=%lu(%s)\n",
        (unsigned long)uid, pw != NULL ? pw->pw_name : "unknown",
        (unsigned long)gid, gr != NULL ? gr->gr_name : "unknown",
        (unsigned long)gid, gr != NULL ? gr->gr_name : "unknown");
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
    const char* name = (pw != NULL) ? pw->pw_name : getenv("LOGNAME");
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
    optind = 1;
    return xcu_nroff(3, nargv);
}

int xcu_more(int argc, char** argv)
{
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0')
        ++i;
    char buf[4096];
    int first = 1;
    while (first || i < argc) {
        first = 0;
        FILE* f = (i >= argc || strcmp(argv[i], "-") == 0) ? stdin : fopen(argv[i], "r");
        if (f == NULL)
            return 1;
        size_t n;
        while ((n = fread(buf, 1U, sizeof(buf), f)) > 0U)
            (void)fwrite(buf, 1U, n, stdout);
        if (f != stdin)
            (void)fclose(f);
        ++i;
    }
    return 0;
}

int xcu_nohup(int argc, char** argv)
{
    if (argc < 2)
        return 127;
    (void)signal(SIGHUP, SIG_IGN);
    if (isatty(STDOUT_FILENO)) {
        int fd = open("nohup.out", O_WRONLY | O_CREAT | O_APPEND, 0600);
        if (fd >= 0) {
            (void)dup2(fd, STDOUT_FILENO);
            (void)close(fd);
        }
    }
    if (isatty(STDERR_FILENO))
        (void)dup2(STDOUT_FILENO, STDERR_FILENO);
    execvp(argv[1], argv + 1);
    return errno == ENOENT ? 127 : 126;
}

int xcu_printf(int argc, char** argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: printf format [argument ...]\n");
        return 1;
    }
    const char* fmt = argv[1];
    int argIdx = 2;
    do {
        for (const char* p = fmt; *p != '\0'; ++p) {
            if (*p == '\\' && p[1] != '\0') {
                ++p;
                switch (*p) {
                case 'n':
                    putchar('\n');
                    break;
                case 't':
                    putchar('\t');
                    break;
                case 'r':
                    putchar('\r');
                    break;
                case '\\':
                    putchar('\\');
                    break;
                case 'a':
                    putchar('\a');
                    break;
                case 'b':
                    putchar('\b');
                    break;
                case 'f':
                    putchar('\f');
                    break;
                case 'v':
                    putchar('\v');
                    break;
                case '0':
                case '1':
                case '2':
                case '3':
                case '4':
                case '5':
                case '6':
                case '7': {
                    int v = *p - '0';
                    for (int k = 0; k < 2 && p[1] >= '0' && p[1] <= '7'; ++k)
                        v = (v << 3) | (*++p - '0');
                    putchar(v & 0xFF);
                    break;
                }
                default:
                    putchar(*p);
                    break;
                }
                continue;
            }
            if (*p == '%' && p[1] != '\0') {
                ++p;
                if (*p == '%') {
                    putchar('%');
                    continue;
                }
                char spec[32];
                size_t si = 0U;
                spec[si++] = '%';
                while (*p != '\0' && si + 2U < sizeof(spec)
                    && (strchr("-+ #0.123456789", *p) != NULL)) {
                    spec[si++] = *p++;
                }
                char conv = *p;
                const char* val = (argIdx < argc) ? argv[argIdx++] : "";
                if (conv == 's') {
                    spec[si++] = 's';
                    spec[si] = '\0';
                    printf(spec, val);
                } else if (conv == 'b') {
                    for (const char* q = val; *q != '\0'; ++q) {
                        if (*q == '\\' && q[1] == 'n') {
                            putchar('\n');
                            ++q;
                        } else if (*q == '\\' && q[1] == 't') {
                            putchar('\t');
                            ++q;
                        } else {
                            putchar(*q);
                        }
                    }
                } else if (conv == 'c') {
                    putchar(val[0]);
                } else if (conv == 'd' || conv == 'i') {
                    spec[si++] = 'l';
                    spec[si++] = 'l';
                    spec[si++] = 'd';
                    spec[si] = '\0';
                    printf(spec, val[0] != '\0' ? strtoll(val, NULL, 0) : 0LL);
                } else if (conv == 'u' || conv == 'o' || conv == 'x' || conv == 'X') {
                    spec[si++] = 'l';
                    spec[si++] = 'l';
                    spec[si++] = conv;
                    spec[si] = '\0';
                    printf(spec, val[0] != '\0' ? strtoull(val, NULL, 0) : 0ULL);
                } else {
                    putchar(conv);
                }
                continue;
            }
            putchar(*p);
        }
    } while (argIdx < argc && argIdx > 2);
    return 0;
}

int xcu_ps(int argc, char** argv)
{
    (void)argc;
    (void)argv;
    puts("PID   PPID  STAT CMD");
    DIR* d = opendir("/proc");
    if (d != NULL) {
        struct dirent* e;
        while ((e = readdir(d)) != NULL) {
            if (!isdigit((unsigned char)e->d_name[0]))
                continue;
            printf("%-5s %-5d R    %s\n", e->d_name, 1, e->d_name);
        }
        (void)closedir(d);
    } else {
        printf("%-5d %-5d R    sh\n", (int)getpid(), (int)getppid());
    }
    return 0;
}

int xcu_sleep(int argc, char** argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: sleep seconds\n");
        return 1;
    }
    char* end = NULL;
    double sec = strtod(argv[1], &end);
    if (end == argv[1] || sec < 0.0)
        return 1;
    struct timespec ts;
    ts.tv_sec = (time_t)sec;
    ts.tv_nsec = (long)((sec - (double)ts.tv_sec) * 1000000000.0);
    (void)nanosleep(&ts, NULL);
    return 0;
}

int xcu_stty(int argc, char** argv)
{
    struct termios tio;
    if (tcgetattr(STDIN_FILENO, &tio) != 0)
        return 1;
    if (argc < 2 || strcmp(argv[1], "-a") == 0 || strcmp(argv[1], "-g") == 0) {
        printf("speed 9600 baud; %s %s\n",
            (tio.c_lflag & ICANON) ? "icanon" : "-icanon",
            (tio.c_lflag & ECHO) ? "echo" : "-echo");
        return 0;
    }
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "echo") == 0)
            tio.c_lflag |= ECHO;
        else if (strcmp(argv[i], "-echo") == 0)
            tio.c_lflag &= ~ECHO;
        else if (strcmp(argv[i], "icanon") == 0)
            tio.c_lflag |= ICANON;
        else if (strcmp(argv[i], "-icanon") == 0)
            tio.c_lflag &= ~ICANON;
        else if (strcmp(argv[i], "raw") == 0)
            tio.c_lflag &= ~(ICANON | ECHO);
        else if (strcmp(argv[i], "-raw") == 0 || strcmp(argv[i], "sane") == 0)
            tio.c_lflag |= (ICANON | ECHO);
    }
    return tcsetattr(STDIN_FILENO, TCSANOW, &tio) == 0 ? 0 : 1;
}

static int test_eval_expr(char** argv, int* pos, int end);

static int test_eval_primary(char** argv, int* pos, int end)
{
    if (*pos >= end)
        return 0;
    const char* a = argv[*pos];
    if (strcmp(a, "!") == 0) {
        ++(*pos);
        return !test_eval_primary(argv, pos, end);
    }
    if (strcmp(a, "(") == 0) {
        ++(*pos);
        int v = test_eval_expr(argv, pos, end);
        if (*pos < end && strcmp(argv[*pos], ")") == 0)
            ++(*pos);
        return v;
    }
    if (*pos + 2 < end) {
        const char* op = argv[*pos + 1];
        const char* b = argv[*pos + 2];
        if (strcmp(op, "=") == 0) {
            *pos += 3;
            return strcmp(a, b) == 0;
        }
        if (strcmp(op, "!=") == 0) {
            *pos += 3;
            return strcmp(a, b) != 0;
        }
        if (strcmp(op, "-eq") == 0) {
            *pos += 3;
            return strtoll(a, NULL, 10) == strtoll(b, NULL, 10);
        }
        if (strcmp(op, "-ne") == 0) {
            *pos += 3;
            return strtoll(a, NULL, 10) != strtoll(b, NULL, 10);
        }
        if (strcmp(op, "-lt") == 0) {
            *pos += 3;
            return strtoll(a, NULL, 10) < strtoll(b, NULL, 10);
        }
        if (strcmp(op, "-le") == 0) {
            *pos += 3;
            return strtoll(a, NULL, 10) <= strtoll(b, NULL, 10);
        }
        if (strcmp(op, "-gt") == 0) {
            *pos += 3;
            return strtoll(a, NULL, 10) > strtoll(b, NULL, 10);
        }
        if (strcmp(op, "-ge") == 0) {
            *pos += 3;
            return strtoll(a, NULL, 10) >= strtoll(b, NULL, 10);
        }
    }
    if (*pos + 1 < end && a[0] == '-' && a[1] != '\0' && a[2] == '\0') {
        const char* arg = argv[*pos + 1];
        struct stat st;
        switch (a[1]) {
        case 'z':
            *pos += 2;
            return arg[0] == '\0';
        case 'n':
            *pos += 2;
            return arg[0] != '\0';
        case 'e':
            *pos += 2;
            return stat(arg, &st) == 0;
        case 'f':
            *pos += 2;
            return stat(arg, &st) == 0 && S_ISREG(st.st_mode);
        case 'd':
            *pos += 2;
            return stat(arg, &st) == 0 && S_ISDIR(st.st_mode);
        case 'L':
        case 'h':
            *pos += 2;
            return lstat(arg, &st) == 0 && S_ISLNK(st.st_mode);
        case 's':
            *pos += 2;
            return stat(arg, &st) == 0 && st.st_size > 0;
        case 'r':
            *pos += 2;
            return access(arg, R_OK) == 0;
        case 'w':
            *pos += 2;
            return access(arg, W_OK) == 0;
        case 'x':
            *pos += 2;
            return access(arg, X_OK) == 0;
        case 'p':
            *pos += 2;
            return stat(arg, &st) == 0 && S_ISFIFO(st.st_mode);
        default:
            break;
        }
    }
    ++(*pos);
    return a[0] != '\0';
}

static int test_eval_and(char** argv, int* pos, int end)
{
    int v = test_eval_primary(argv, pos, end);
    while (*pos < end && strcmp(argv[*pos], "-a") == 0) {
        ++(*pos);
        int r = test_eval_primary(argv, pos, end);
        v = v && r;
    }
    return v;
}

static int test_eval_expr(char** argv, int* pos, int end)
{
    int v = test_eval_and(argv, pos, end);
    while (*pos < end && strcmp(argv[*pos], "-o") == 0) {
        ++(*pos);
        int r = test_eval_and(argv, pos, end);
        v = v || r;
    }
    return v;
}

int xcu_test(int argc, char** argv)
{
    int end = argc;
    const char* name = (argc > 0 && argv[0] != NULL) ? strrchr(argv[0], '/') : NULL;
    name = name != NULL ? name + 1 : (argc > 0 ? argv[0] : "test");
    if (strcmp(name, "[") == 0) {
        if (end < 2 || strcmp(argv[end - 1], "]") != 0) {
            fprintf(stderr, "[: missing ']'\n");
            return 2;
        }
        --end;
    }
    if (end <= 1)
        return 1;
    int pos = 1;
    int result = test_eval_expr(argv, &pos, end);
    return result ? 0 : 1;
}

int xcu_time(int argc, char** argv)
{
    int i = 1;
    if (i < argc && strcmp(argv[i], "-p") == 0)
        ++i;
    if (i >= argc)
        return 0;
    struct timespec t0, t1;
    (void)clock_gettime(CLOCK_MONOTONIC, &t0);
    pid_t pid = fork();
    if (pid < 0)
        return 126;
    if (pid == 0) {
        execvp(argv[i], argv + i);
        _exit(errno == ENOENT ? 127 : 126);
    }
    int status = 0;
    (void)waitpid(pid, &status, 0);
    (void)clock_gettime(CLOCK_MONOTONIC, &t1);
    double elapsed = (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9;
    if (elapsed < 0.0)
        elapsed = 0.0;
    fprintf(stderr, "real %.2f\nuser 0.00\nsys 0.00\n", elapsed);
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128;
}

int xcu_tsort(int argc, char** argv)
{
    FILE* f = (argc > 1 && strcmp(argv[1], "-") != 0) ? fopen(argv[1], "r") : stdin;
    if (f == NULL)
        return 1;
    char nodes[128][64];
    int nNodes = 0;
    int adj[128][128];
    int indeg[128];
    memset(adj, 0, sizeof(adj));
    memset(indeg, 0, sizeof(indeg));
    char tok1[64], tok2[64];
    while (fscanf(f, "%63s %63s", tok1, tok2) == 2) {
        int u = -1, v = -1;
        for (int k = 0; k < nNodes; ++k) {
            if (strcmp(nodes[k], tok1) == 0)
                u = k;
            if (strcmp(nodes[k], tok2) == 0)
                v = k;
        }
        if (u < 0 && nNodes < 128) {
            strcpy(nodes[nNodes], tok1);
            u = nNodes++;
        }
        if (v < 0 && nNodes < 128) {
            strcpy(nodes[nNodes], tok2);
            v = nNodes++;
        }
        if (u >= 0 && v >= 0 && u != v && !adj[u][v]) {
            adj[u][v] = 1;
            ++indeg[v];
        }
    }
    if (f != stdin)
        (void)fclose(f);
    int done[128];
    memset(done, 0, sizeof(done));
    int emitted = 0;
    while (emitted < nNodes) {
        int pick = -1;
        for (int k = 0; k < nNodes; ++k) {
            if (!done[k] && indeg[k] == 0) {
                pick = k;
                break;
            }
        }
        if (pick < 0)
            return 1;
        done[pick] = 1;
        puts(nodes[pick]);
        ++emitted;
        for (int k = 0; k < nNodes; ++k) {
            if (adj[pick][k])
                --indeg[k];
        }
    }
    return 0;
}

int xcu_tty(int argc, char** argv)
{
    int silent = (argc > 1 && strcmp(argv[1], "-s") == 0);
    if (!isatty(STDIN_FILENO)) {
        if (!silent)
            puts("not a tty");
        return 1;
    }
    const char* name = ttyname(STDIN_FILENO);
    if (!silent)
        puts(name != NULL ? name : "/dev/tty");
    return 0;
}

int xcu_uname(int argc, char** argv)
{
    int showS = 0, showN = 0, showR = 0, showV = 0, showM = 0;
    for (int i = 1; i < argc && argv[i][0] == '-'; ++i) {
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == 'a')
                showS = showN = showR = showV = showM = 1;
            else if (*p == 's')
                showS = 1;
            else if (*p == 'n')
                showN = 1;
            else if (*p == 'r')
                showR = 1;
            else if (*p == 'v')
                showV = 1;
            else if (*p == 'm')
                showM = 1;
            else
                return 1;
        }
    }
    if (!showS && !showN && !showR && !showV && !showM)
        showS = 1;
    struct utsname u;
    if (uname(&u) != 0)
        return 1;
    int first = 1;
    if (showS) {
        fputs(u.sysname, stdout);
        first = 0;
    }
    if (showN) {
        printf("%s%s", first ? "" : " ", u.nodename);
        first = 0;
    }
    if (showR) {
        printf("%s%s", first ? "" : " ", u.release);
        first = 0;
    }
    if (showV) {
        printf("%s%s", first ? "" : " ", u.version);
        first = 0;
    }
    if (showM)
        printf("%s%s", first ? "" : " ", u.machine);
    putchar('\n');
    return 0;
}

int xcu_who(int argc, char** argv)
{
    (void)argc;
    (void)argv;
    struct passwd* pw = getpwuid(getuid());
    printf("%s\tconsole\n", pw != NULL ? pw->pw_name : "root");
    return 0;
}

int xcu_xargs(int argc, char** argv)
{
    int nullDelim = 0;
    int maxArgs = 64;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-0") == 0)
            nullDelim = 1;
        else if (strcmp(argv[i], "-n") == 0 && i + 1 < argc)
            maxArgs = (int)strtol(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "-t") == 0)
            continue;
        else
            break;
        ++i;
    }
    if (maxArgs < 1 || maxArgs > 64)
        maxArgs = 64;
    const char* cmd = (i < argc) ? argv[i++] : "echo";
    char* baseArgs[64];
    int nBase = 0;
    baseArgs[nBase++] = (char*)cmd;
    while (i < argc && nBase < 63)
        baseArgs[nBase++] = argv[i++];

    char* extra[64];
    int nExtra = 0;
    char tok[512];
    int status = 0;
    for (;;) {
        size_t len = 0U;
        int c;
        if (nullDelim) {
            while ((c = fgetc(stdin)) != EOF && c != '\0') {
                if (len + 1U < sizeof(tok))
                    tok[len++] = (char)c;
            }
        } else {
            while ((c = fgetc(stdin)) != EOF && isspace(c))
                ;
            while (c != EOF && !isspace(c)) {
                if (len + 1U < sizeof(tok))
                    tok[len++] = (char)c;
                c = fgetc(stdin);
            }
        }
        if (len > 0U) {
            tok[len] = '\0';
            extra[nExtra++] = strdup(tok);
        }
        if (nExtra >= maxArgs || (c == EOF && nExtra > 0)) {
            char* runArgv[130];
            int k = 0;
            for (int b = 0; b < nBase; ++b)
                runArgv[k++] = baseArgs[b];
            for (int e = 0; e < nExtra; ++e)
                runArgv[k++] = extra[e];
            runArgv[k] = NULL;
            pid_t pid = fork();
            if (pid == 0) {
                execvp(cmd, runArgv);
                _exit(errno == ENOENT ? 127 : 126);
            }
            if (pid > 0) {
                int st = 0;
                (void)waitpid(pid, &st, 0);
                if (!WIFEXITED(st) || WEXITSTATUS(st) != 0)
                    status = 123;
            }
            for (int e = 0; e < nExtra; ++e)
                free(extra[e]);
            nExtra = 0;
        }
        if (c == EOF)
            break;
    }
    return status;
}
