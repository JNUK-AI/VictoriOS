/* First-party POSIX.1-2024 logger utility. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

static int parsePriority(const char* pri)
{
    if (pri == NULL || pri[0] == '\0')
        return LOG_USER | LOG_NOTICE;
    const char* dot = strchr(pri, '.');
    const char* level = dot != NULL ? dot + 1 : pri;
    if (strcmp(level, "emerg") == 0)
        return LOG_USER | LOG_EMERG;
    if (strcmp(level, "alert") == 0)
        return LOG_USER | LOG_ALERT;
    if (strcmp(level, "crit") == 0)
        return LOG_USER | LOG_CRIT;
    if (strcmp(level, "err") == 0)
        return LOG_USER | LOG_ERR;
    if (strcmp(level, "warning") == 0)
        return LOG_USER | LOG_WARNING;
    if (strcmp(level, "notice") == 0)
        return LOG_USER | LOG_NOTICE;
    if (strcmp(level, "info") == 0)
        return LOG_USER | LOG_INFO;
    if (strcmp(level, "debug") == 0)
        return LOG_USER | LOG_DEBUG;
    return LOG_USER | LOG_NOTICE;
}

int main(int argc, char** argv)
{
    const char* tag = "logger";
    const char* priStr = NULL;
    int logPid = 0;
    int toStderr = 0;
    int i = 1;

    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (strcmp(argv[i], "-t") == 0 && i + 1 < argc)
            tag = argv[++i];
        else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc)
            priStr = argv[++i];
        else if (strcmp(argv[i], "-i") == 0)
            logPid = 1;
        else if (strcmp(argv[i], "-s") == 0)
            toStderr = 1;
        else {
            fprintf(stderr, "usage: logger [-is] [-p pri] [-t tag] [message ...]\n");
            return 1;
        }
        ++i;
    }

    char msg[1024];
    msg[0] = '\0';
    if (i < argc) {
        size_t pos = 0U;
        for (; i < argc && pos + 2U < sizeof(msg); ++i) {
            if (pos > 0U)
                msg[pos++] = ' ';
            const size_t len = strlen(argv[i]);
            const size_t copy = len < sizeof(msg) - 1U - pos ? len : sizeof(msg) - 1U - pos;
            memcpy(msg + pos, argv[i], copy);
            pos += copy;
        }
        msg[pos] = '\0';
    } else if (fgets(msg, (int)sizeof(msg), stdin) != NULL) {
        size_t len = strlen(msg);
        while (len > 0U && (msg[len - 1U] == '\n' || msg[len - 1U] == '\r'))
            msg[--len] = '\0';
    }

    const int pri = parsePriority(priStr);
    const int opts = (logPid ? LOG_PID : 0) | (toStderr ? LOG_PERROR : 0);
    openlog(tag, opts, LOG_USER);
    syslog(pri, "%s", msg);
    closelog();

    (void)mkdir("/var", 0755);
    (void)mkdir("/var/log", 0755);
    FILE* f = fopen("/var/log/messages", "a");
    if (f != NULL) {
        if (logPid)
            fprintf(f, "%s[%d]: %s\n", tag, (int)getpid(), msg);
        else
            fprintf(f, "%s: %s\n", tag, msg);
        (void)fclose(f);
    }
    if (toStderr)
        fprintf(stderr, "%s: %s\n", tag, msg);
    return 0;
}
