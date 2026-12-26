/* Sovereign POSIX.1-2024 base filesystem utilities. */
#include "xcu.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

int fs_parse_chmod(const char* spec, mode_t cur, mode_t* out)
{
    if (spec == NULL || spec[0] == '\0')
        return -1;
    if (spec[0] >= '0' && spec[0] <= '7') {
        char* end       = NULL;
        unsigned long v = strtoul(spec, &end, 8);
        if (end == spec || *end != '\0')
            return -1;
        *out = (mode_t)(v & 07777UL);
        return 0;
    }
    mode_t mode   = cur & 07777;
    const char* p = spec;
    for (;;) {
        mode_t who = 0;
        while (*p == 'u' || *p == 'g' || *p == 'o' || *p == 'a') {
            if (*p == 'u')
                who |= 04700;
            else if (*p == 'g')
                who |= 02070;
            else if (*p == 'o')
                who |= 01007;
            else
                who |= 07777;
            ++p;
        }
        if (who == 0)
            who = 07777;
        int sawOp = 0;
        while (*p == '+' || *p == '-' || *p == '=') {
            char op     = *p++;
            sawOp       = 1;
            mode_t bits = 0;
            while (*p == 'r' || *p == 'w' || *p == 'x' || *p == 'X' || *p == 's' || *p == 't') {
                if (*p == 'r')
                    bits |= 0444;
                else if (*p == 'w')
                    bits |= 0222;
                else if (*p == 'x')
                    bits |= 0111;
                else if (*p == 'X') {
                    if (S_ISDIR(cur) || (mode & 0111) != 0)
                        bits |= 0111;
                } else if (*p == 's')
                    bits |= 06000;
                else
                    bits |= 01000;
                ++p;
            }
            mode_t m = bits & who;
            if (op == '+')
                mode |= m;
            else if (op == '-')
                mode &= ~m;
            else
                mode = (mode & ~who) | m;
        }
        if (!sawOp)
            return -1;
        if (*p == '\0') {
            *out = mode & 07777;
            return 0;
        }
        if (*p != ',')
            return -1;
        ++p;
    }
}

void fs_format_mode(mode_t mode, char out[11])
{
    if (S_ISDIR(mode))
        out[0] = 'd';
    else if (S_ISLNK(mode))
        out[0] = 'l';
    else if (S_ISFIFO(mode))
        out[0] = 'p';
    else if (S_ISCHR(mode))
        out[0] = 'c';
    else if (S_ISBLK(mode))
        out[0] = 'b';
    else if (S_ISSOCK(mode))
        out[0] = 's';
    else
        out[0] = '-';
    out[1]  = (mode & S_IRUSR) ? 'r' : '-';
    out[2]  = (mode & S_IWUSR) ? 'w' : '-';
    out[3]  = (mode & S_ISUID) ? ((mode & S_IXUSR) ? 's' : 'S') : ((mode & S_IXUSR) ? 'x' : '-');
    out[4]  = (mode & S_IRGRP) ? 'r' : '-';
    out[5]  = (mode & S_IWGRP) ? 'w' : '-';
    out[6]  = (mode & S_ISGID) ? ((mode & S_IXGRP) ? 's' : 'S') : ((mode & S_IXGRP) ? 'x' : '-');
    out[7]  = (mode & S_IROTH) ? 'r' : '-';
    out[8]  = (mode & S_IWOTH) ? 'w' : '-';
    out[9]  = (mode & S_ISVTX) ? ((mode & S_IXOTH) ? 't' : 'T') : ((mode & S_IXOTH) ? 'x' : '-');
    out[10] = '\0';
}

int fs_parse_dd_size(const char* s, uint64_t* out)
{
    if (s == NULL || s[0] == '\0')
        return -1;
    char* end            = NULL;
    unsigned long long v = strtoull(s, &end, 10);
    if (end == s)
        return -1;
    uint64_t mult = 1U;
    if (*end != '\0') {
        if (end[1] != '\0')
            return -1;
        if (*end == 'b')
            mult = 512U;
        else if (*end == 'k' || *end == 'K')
            mult = 1024U;
        else if (*end == 'm' || *end == 'M')
            mult = 1048576U;
        else
            return -1;
    }
    if (v > UINT64_MAX / mult)
        return -1;
    *out = (uint64_t)v * mult;
    return 0;
}

int fs_write_all(int fd, const char* buf, size_t n)
{
    size_t off = 0U;
    while (off < n) {
        ssize_t w = write(fd, buf + off, n - off);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        off += (size_t)w;
    }
    return 0;
}

static int fs_copy_file(const char* src, const char* dst, int preserve, int force)
{
    struct stat st;
    if (stat(src, &st) != 0) {
        fprintf(stderr, "cp: %s: %s\n", src, strerror(errno));
        return 1;
    }
    int inFd = open(src, O_RDONLY);
    if (inFd < 0) {
        fprintf(stderr, "cp: %s: %s\n", src, strerror(errno));
        return 1;
    }
    int outFd = open(dst, O_WRONLY | O_CREAT | O_TRUNC, st.st_mode & 07777);
    if (outFd < 0 && force) {
        (void)unlink(dst);
        outFd = open(dst, O_WRONLY | O_CREAT | O_TRUNC, st.st_mode & 07777);
    }
    if (outFd < 0) {
        fprintf(stderr, "cp: %s: %s\n", dst, strerror(errno));
        (void)close(inFd);
        return 1;
    }
    char buf[4096];
    int status = 0;
    for (;;) {
        ssize_t r = read(inFd, buf, sizeof(buf));
        if (r < 0) {
            if (errno == EINTR)
                continue;
            status = 1;
            break;
        }
        if (r == 0)
            break;
        if (fs_write_all(outFd, buf, (size_t)r) != 0) {
            status = 1;
            break;
        }
    }
    (void)close(inFd);
    (void)close(outFd);
    if (preserve && status == 0) {
        (void)chmod(dst, st.st_mode & 07777);
        (void)chown(dst, st.st_uid, st.st_gid);
        struct timespec ts[2];
        ts[0].tv_sec  = st.st_atime;
        ts[0].tv_nsec = 0;
        ts[1].tv_sec  = st.st_mtime;
        ts[1].tv_nsec = 0;
        (void)utimensat(AT_FDCWD, dst, ts, 0);
    }
    return status;
}

int fs_copy_tree(const char* src, const char* dst, int preserve, int force, int depth)
{
    if (depth > 32) {
        fprintf(stderr, "cp: recursion limit exceeded at %s\n", src);
        return 1;
    }
    struct stat st;
    if (lstat(src, &st) != 0) {
        fprintf(stderr, "cp: %s: %s\n", src, strerror(errno));
        return 1;
    }
    if (S_ISLNK(st.st_mode)) {
        char target[PATH_MAX];
        ssize_t n = readlink(src, target, sizeof(target) - 1U);
        if (n < 0)
            return 1;
        target[n] = '\0';
        if (force)
            (void)unlink(dst);
        return symlink(target, dst) == 0 ? 0 : 1;
    }
    if (!S_ISDIR(st.st_mode))
        return fs_copy_file(src, dst, preserve, force);
    if (mkdir(dst, (st.st_mode & 07777) | 0700) != 0 && errno != EEXIST) {
        fprintf(stderr, "cp: %s: %s\n", dst, strerror(errno));
        return 1;
    }
    DIR* dir = opendir(src);
    if (dir == NULL)
        return 1;
    int status = 0;
    struct dirent* ent;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
            continue;
        char sChild[PATH_MAX];
        char dChild[PATH_MAX];
        snprintf(sChild, sizeof(sChild), "%s/%s", src, ent->d_name);
        snprintf(dChild, sizeof(dChild), "%s/%s", dst, ent->d_name);
        if (fs_copy_tree(sChild, dChild, preserve, force, depth + 1) != 0)
            status = 1;
    }
    (void)closedir(dir);
    if (preserve)
        (void)chmod(dst, st.st_mode & 07777);
    return status;
}

int fs_remove_tree(const char* path, int recursive, int force, int depth)
{
    if (depth > 32) {
        fprintf(stderr, "rm: recursion limit exceeded at %s\n", path);
        return 1;
    }
    const char* base = strrchr(path, '/');
    base             = base != NULL ? base + 1 : path;
    if (strcmp(base, ".") == 0 || strcmp(base, "..") == 0) {
        fprintf(stderr, "rm: cannot remove '%s'\n", path);
        return 1;
    }
    struct stat st;
    if (lstat(path, &st) != 0) {
        if (force && errno == ENOENT)
            return 0;
        fprintf(stderr, "rm: %s: %s\n", path, strerror(errno));
        return 1;
    }
    if (S_ISDIR(st.st_mode)) {
        if (!recursive) {
            fprintf(stderr, "rm: %s: is a directory\n", path);
            return 1;
        }
        DIR* dir = opendir(path);
        if (dir == NULL) {
            fprintf(stderr, "rm: %s: %s\n", path, strerror(errno));
            return 1;
        }
        int status = 0;
        struct dirent* ent;
        while ((ent = readdir(dir)) != NULL) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
                continue;
            char child[PATH_MAX];
            snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
            if (fs_remove_tree(child, 1, force, depth + 1) != 0)
                status = 1;
        }
        (void)closedir(dir);
        if (rmdir(path) != 0) {
            fprintf(stderr, "rm: %s: %s\n", path, strerror(errno));
            return 1;
        }
        return status;
    }
    if (unlink(path) != 0) {
        if (force && errno == ENOENT)
            return 0;
        fprintf(stderr, "rm: %s: %s\n", path, strerror(errno));
        return 1;
    }
    return 0;
}

int fs_mkdir_p(const char* path, mode_t mode, int hasMode)
{
    char buf[PATH_MAX];
    size_t len = strlen(path);
    if (len == 0U || len >= sizeof(buf))
        return 1;
    memcpy(buf, path, len + 1U);
    while (len > 1U && buf[len - 1U] == '/')
        buf[--len] = '\0';
    for (char* p = buf + 1; *p != '\0'; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(buf, 0777) != 0 && errno != EEXIST) {
                fprintf(stderr, "mkdir: %s: %s\n", buf, strerror(errno));
                return 1;
            }
            *p = '/';
        }
    }
    mode_t finalMode = hasMode ? mode : 0777;
    if (mkdir(buf, finalMode) != 0) {
        if (errno == EEXIST) {
            struct stat st;
            if (stat(buf, &st) == 0 && S_ISDIR(st.st_mode))
                return 0;
        }
        fprintf(stderr, "mkdir: %s: %s\n", buf, strerror(errno));
        return 1;
    }
    if (hasMode)
        (void)chmod(buf, mode);
    return 0;
}

static int fs_parse_uid(const char* name, uid_t* out)
{
    struct passwd* pw = getpwnam(name);
    if (pw != NULL) {
        *out = pw->pw_uid;
        return 0;
    }
    char* end       = NULL;
    unsigned long v = strtoul(name, &end, 10);
    if (end == name || *end != '\0')
        return -1;
    *out = (uid_t)v;
    return 0;
}

static int fs_parse_gid(const char* name, gid_t* out)
{
    struct group* gr = getgrnam(name);
    if (gr != NULL) {
        *out = gr->gr_gid;
        return 0;
    }
    char* end       = NULL;
    unsigned long v = strtoul(name, &end, 10);
    if (end == name || *end != '\0')
        return -1;
    *out = (gid_t)v;
    return 0;
}

int xcu_basename(int argc, char** argv)
{
    int i = 1;
    if (i < argc && strcmp(argv[i], "--") == 0)
        ++i;
    if (i >= argc || argc - i > 2) {
        fprintf(stderr, "usage: basename string [suffix]\n");
        return 1;
    }
    char buf[PATH_MAX];
    size_t len = strlen(argv[i]);
    if (len >= sizeof(buf))
        len = sizeof(buf) - 1U;
    memcpy(buf, argv[i], len);
    buf[len] = '\0';
    if (len == 0U) {
        puts(".");
        return 0;
    }
    while (len > 0U && buf[len - 1U] == '/')
        buf[--len] = '\0';
    if (len == 0U) {
        puts("/");
        return 0;
    }
    char* base = strrchr(buf, '/');
    base       = base != NULL ? base + 1 : buf;
    if (i + 1 < argc) {
        const char* suf = argv[i + 1];
        size_t bl       = strlen(base);
        size_t sl       = strlen(suf);
        if (sl > 0U && sl < bl && strcmp(base + bl - sl, suf) == 0)
            base[bl - sl] = '\0';
    }
    puts(base);
    return 0;
}

int xcu_dirname(int argc, char** argv)
{
    int i = 1;
    if (i < argc && strcmp(argv[i], "--") == 0)
        ++i;
    if (argc - i != 1) {
        fprintf(stderr, "usage: dirname string\n");
        return 1;
    }
    char buf[PATH_MAX];
    size_t len = strlen(argv[i]);
    if (len >= sizeof(buf))
        len = sizeof(buf) - 1U;
    memcpy(buf, argv[i], len);
    buf[len] = '\0';
    if (len == 0U) {
        puts(".");
        return 0;
    }
    while (len > 0U && buf[len - 1U] == '/')
        buf[--len] = '\0';
    if (len == 0U) {
        puts("/");
        return 0;
    }
    char* slash = strrchr(buf, '/');
    if (slash == NULL) {
        puts(".");
        return 0;
    }
    while (slash > buf && *slash == '/')
        --slash;
    slash[1] = '\0';
    puts(buf);
    return 0;
}

int xcu_cat(int argc, char** argv)
{
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-u") == 0) {
            ++i;
            continue;
        }
        fprintf(stderr, "usage: cat [-u] [file ...]\n");
        return 1;
    }
    char buf[4096];
    int status = 0;
    if (i >= argc) {
        for (;;) {
            ssize_t r = read(STDIN_FILENO, buf, sizeof(buf));
            if (r < 0) {
                if (errno == EINTR)
                    continue;
                return 1;
            }
            if (r == 0)
                break;
            if (fs_write_all(STDOUT_FILENO, buf, (size_t)r) != 0)
                return 1;
        }
        return 0;
    }
    for (; i < argc; ++i) {
        int fd = strcmp(argv[i], "-") == 0 ? STDIN_FILENO : open(argv[i], O_RDONLY);
        if (fd < 0) {
            fprintf(stderr, "cat: %s: %s\n", argv[i], strerror(errno));
            status = 1;
            continue;
        }
        for (;;) {
            ssize_t r = read(fd, buf, sizeof(buf));
            if (r < 0) {
                if (errno == EINTR)
                    continue;
                status = 1;
                break;
            }
            if (r == 0)
                break;
            if (fs_write_all(STDOUT_FILENO, buf, (size_t)r) != 0) {
                status = 1;
                break;
            }
        }
        if (fd != STDIN_FILENO)
            (void)close(fd);
    }
    return status;
}

static int fs_chmod_tree(const char* path, const char* spec, int recursive, int depth)
{
    if (depth > 32)
        return 1;
    struct stat st;
    if (stat(path, &st) != 0) {
        fprintf(stderr, "chmod: %s: %s\n", path, strerror(errno));
        return 1;
    }
    mode_t newMode = 0;
    if (fs_parse_chmod(spec, st.st_mode, &newMode) != 0) {
        fprintf(stderr, "chmod: invalid mode '%s'\n", spec);
        return 1;
    }
    int status = 0;
    if (chmod(path, newMode) != 0) {
        fprintf(stderr, "chmod: %s: %s\n", path, strerror(errno));
        status = 1;
    }
    if (recursive && S_ISDIR(st.st_mode)) {
        DIR* dir = opendir(path);
        if (dir == NULL)
            return 1;
        struct dirent* ent;
        while ((ent = readdir(dir)) != NULL) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
                continue;
            char child[PATH_MAX];
            snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
            if (fs_chmod_tree(child, spec, 1, depth + 1) != 0)
                status = 1;
        }
        (void)closedir(dir);
    }
    return status;
}

int xcu_chmod(int argc, char** argv)
{
    int recursive = 0;
    int i         = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-R") == 0)
            recursive = 1;
        else
            break;
        ++i;
    }
    if (argc - i < 2) {
        fprintf(stderr, "usage: chmod [-R] mode file ...\n");
        return 1;
    }
    const char* spec = argv[i++];
    int status       = 0;
    for (; i < argc; ++i) {
        if (fs_chmod_tree(argv[i], spec, recursive, 0) != 0)
            status = 1;
    }
    return status;
}

static int fs_chown_tree(const char* path, uid_t uid, gid_t gid, int noFollow, int recursive, int depth)
{
    if (depth > 32)
        return 1;
    int rc     = noFollow ? lchown(path, uid, gid) : chown(path, uid, gid);
    int status = 0;
    if (rc != 0) {
        fprintf(stderr, "chown: %s: %s\n", path, strerror(errno));
        status = 1;
    }
    if (recursive) {
        struct stat st;
        if (lstat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
            DIR* dir = opendir(path);
            if (dir != NULL) {
                struct dirent* ent;
                while ((ent = readdir(dir)) != NULL) {
                    if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
                        continue;
                    char child[PATH_MAX];
                    snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
                    if (fs_chown_tree(child, uid, gid, noFollow, 1, depth + 1) != 0)
                        status = 1;
                }
                (void)closedir(dir);
            }
        }
    }
    return status;
}

int xcu_chown(int argc, char** argv)
{
    int recursive = 0;
    int noFollow  = 0;
    int i         = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == 'R')
                recursive = 1;
            else if (*p == 'h')
                noFollow = 1;
            else if (*p == 'H' || *p == 'L' || *p == 'P')
                continue;
            else {
                fprintf(stderr, "usage: chown [-hR] owner[:group] file ...\n");
                return 1;
            }
        }
        ++i;
    }
    if (argc - i < 2) {
        fprintf(stderr, "usage: chown [-hR] owner[:group] file ...\n");
        return 1;
    }
    char spec[128];
    snprintf(spec, sizeof(spec), "%s", argv[i++]);
    uid_t uid   = (uid_t)-1;
    gid_t gid   = (gid_t)-1;
    char* colon = strchr(spec, ':');
    if (colon != NULL) {
        *colon = '\0';
        if (colon[1] != '\0' && fs_parse_gid(colon + 1, &gid) != 0) {
            fprintf(stderr, "chown: invalid group '%s'\n", colon + 1);
            return 1;
        }
    }
    if (spec[0] != '\0' && fs_parse_uid(spec, &uid) != 0) {
        fprintf(stderr, "chown: invalid user '%s'\n", spec);
        return 1;
    }
    int status = 0;
    for (; i < argc; ++i) {
        if (fs_chown_tree(argv[i], uid, gid, noFollow, recursive, 0) != 0)
            status = 1;
    }
    return status;
}

int xcu_chgrp(int argc, char** argv)
{
    int recursive = 0;
    int noFollow  = 0;
    int i         = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == 'R')
                recursive = 1;
            else if (*p == 'h')
                noFollow = 1;
            else if (*p == 'H' || *p == 'L' || *p == 'P')
                continue;
            else {
                fprintf(stderr, "usage: chgrp [-hR] group file ...\n");
                return 1;
            }
        }
        ++i;
    }
    if (argc - i < 2) {
        fprintf(stderr, "usage: chgrp [-hR] group file ...\n");
        return 1;
    }
    gid_t gid = (gid_t)-1;
    if (fs_parse_gid(argv[i++], &gid) != 0) {
        fprintf(stderr, "chgrp: invalid group\n");
        return 1;
    }
    int status = 0;
    for (; i < argc; ++i) {
        if (fs_chown_tree(argv[i], (uid_t)-1, gid, noFollow, recursive, 0) != 0)
            status = 1;
    }
    return status;
}

int xcu_cp(int argc, char** argv)
{
    int recursive = 0;
    int preserve  = 0;
    int force     = 0;
    int i         = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        for (const char* p = argv[i] + 1; *p != '\0'; ++p) {
            if (*p == 'R' || *p == 'r')
                recursive = 1;
            else if (*p == 'p')
                preserve = 1;
            else if (*p == 'f')
                force = 1;
            else if (*p == 'i' || *p == 'H' || *p == 'L' || *p == 'P')
                continue;
            else {
                fprintf(stderr, "usage: cp [-fipRr] source ... target\n");
                return 1;
            }
        }
        ++i;
    }
    if (argc - i < 2) {
        fprintf(stderr, "usage: cp [-fipRr] source ... target\n");
        return 1;
    }
    const char* dst = argv[argc - 1];
    struct stat dstSt;
    int dstIsDir = (stat(dst, &dstSt) == 0 && S_ISDIR(dstSt.st_mode));
    if (argc - i > 2 && !dstIsDir) {
        fprintf(stderr, "cp: target '%s' is not a directory\n", dst);
        return 1;
    }
    int status = 0;
    for (; i < argc - 1; ++i) {
        char target[PATH_MAX];
        if (dstIsDir) {
            const char* base = strrchr(argv[i], '/');
            base             = base != NULL ? base + 1 : argv[i];
            snprintf(target, sizeof(target), "%s/%s", dst, base);
        } else {
            snprintf(target, sizeof(target), "%s", dst);
        }
        int rc = recursive ? fs_copy_tree(argv[i], target, preserve, force, 0)
                           : fs_copy_file(argv[i], target, preserve, force);
        if (rc != 0)
            status = 1;
    }
    return status;
}
