#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/svc.h>
#include <unistd.h>

/// @brief Default immutable generation bundle path loaded by `svcctl commit`.
static const char kDefaultBundlePath[] = "/etc/svc/generations/current/generation.bundle";

/// @brief Print concise `svcctl` command usage to standard error.
/// @return Non-zero exit code (`2`).
/// @satisfies VICTORIOS-SVC-004-04
static int printUsage(void)
{
    (void)fputs("usage: svcctl <status|graph|logs <idx>|commit <gen> [path]|rollback|start <idx> <pid>|stop "
                "<idx>|restart <idx>>\n",
        stderr);
    return 2;
}

/// @brief Parse a non-negative decimal integer argument safely.
/// @param text Null-terminated decimal string.
/// @param out Destination unsigned 64-bit integer.
/// @return Non-zero on valid decimal input, zero on error.
/// @satisfies VICTORIOS-SVC-004-04
static int parseU64Arg(const char* text, uint64_t* out)
{
    if ((text == NULL) || (text[0] == '\0') || (out == NULL)) {
        return 0;
    }
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if ((text[i] < '0') || (text[i] > '9')) {
            return 0;
        }
    }
    errno              = 0;
    char* endptr       = NULL;
    const uint64_t val = strtoull(text, &endptr, 10);
    if ((endptr == text) || (*endptr != '\0') || (errno == ERANGE)) {
        return 0;
    }
    *out = val;
    return 1;
}

/// @brief Stream read-only `/proc/services` contents directly to standard output.
/// @return Zero on success, or `1` on read failure.
/// @satisfies VICTORIOS-SVC-004-04
static int cmdStatusOrGraph(void)
{
    const int fd = open("/proc/services", O_RDONLY);
    if (fd < 0) {
        (void)fprintf(stderr, "svcctl: open /proc/services failed (errno=%d)\n", errno);
        return 1;
    }
    char buf[512];
    for (;;) {
        const ssize_t got = read(fd, buf, sizeof(buf));
        if (got < 0) {
            (void)close(fd);
            return 1;
        }
        if (got == 0) {
            break;
        }
        (void)fwrite(buf, 1U, (size_t)got, stdout);
    }
    (void)close(fd);
    return 0;
}

/// @brief Read and print the `4 kB` log ring buffer for service `indexArg`.
/// @param indexArg Null-terminated service index argument.
/// @return Zero on success, or non-zero on error.
/// @satisfies VICTORIOS-SVC-004-04
static int cmdLogs(const char* indexArg)
{
    uint64_t idx = 0ULL;
    if (!parseU64Arg(indexArg, &idx) || (idx >= 32ULL)) {
        return printUsage();
    }
    char logBuf[4096];
    size_t got = 0U;
    if (svc_read_log((uint32_t)idx, logBuf, sizeof(logBuf), &got) != 0) {
        (void)fprintf(stderr, "svcctl: logs failed (errno=%d)\n", errno);
        return 1;
    }
    if (got > 0U) {
        (void)fwrite(logBuf, 1U, got, stdout);
    }
    return 0;
}

/// @brief Load a bounded generation bundle from `bundlePath` and commit it atomically.
/// @param genArg Null-terminated generation identifier string.
/// @param bundlePath Filesystem path to the generation bundle file.
/// @return Zero on success, or non-zero on error.
/// @satisfies VICTORIOS-SVC-004-04
static int cmdCommit(const char* genArg, const char* bundlePath)
{
    uint64_t genId = 0ULL;
    if (!parseU64Arg(genArg, &genId) || (genId == 0ULL) || (genId > 0xFFFFFFFFULL)) {
        return printUsage();
    }
    const int fd = open(bundlePath, O_RDONLY);
    if (fd < 0) {
        (void)fprintf(stderr, "svcctl: open %s failed (errno=%d)\n", bundlePath, errno);
        return 1;
    }
    static uint8_t payload[SVC_CTL_MAX_PAYLOAD + 1U];
    size_t total = 0U;
    while (total < sizeof(payload)) {
        const ssize_t got = read(fd, payload + total, sizeof(payload) - total);
        if (got < 0) {
            (void)close(fd);
            return 1;
        }
        if (got == 0) {
            break;
        }
        total += (size_t)got;
    }
    (void)close(fd);
    if ((total == 0U) || (total > SVC_CTL_MAX_PAYLOAD)) {
        (void)fprintf(
            stderr, "svcctl: invalid bundle size %zu (max %u bytes)\n", total, (unsigned int)SVC_CTL_MAX_PAYLOAD);
        return 1;
    }
    if (svc_commit_generation((uint32_t)genId, payload, total) != 0) {
        (void)fprintf(stderr, "svcctl: commit failed (errno=%d)\n", errno);
        return 1;
    }
    (void)printf("svcctl: committed generation %llu (%zu bytes)\n", (unsigned long long)genId, total);
    return 0;
}

/// @brief Dispatch start, stop, or restart lifecycle subcommands.
/// @param argc Argument count.
/// @param argv Argument vector.
/// @return Zero on success, or non-zero on error.
/// @satisfies VICTORIOS-SVC-004-04
static int cmdLifecycle(int argc, char** argv)
{
    uint64_t op   = 0ULL;
    uint64_t arg1 = 0ULL;
    if (strcmp(argv[1], "start") == 0) {
        if ((argc < 4) || !parseU64Arg(argv[3], &arg1)) {
            return printUsage();
        }
        op = SVC_OP_START_SERVICE;
    } else if (strcmp(argv[1], "stop") == 0) {
        op = SVC_OP_STOP_SERVICE;
    } else {
        op = SVC_OP_RESTART_SERVICE;
    }
    uint64_t idx = 0ULL;
    if ((argc < 3) || !parseU64Arg(argv[2], &idx) || (idx >= 32ULL)) {
        return printUsage();
    }
    if (svc_service_action(op, (uint32_t)idx, arg1) != 0) {
        (void)fprintf(stderr, "svcctl: %s failed (errno=%d)\n", argv[1], errno);
        return 1;
    }
    return 0;
}

/// @brief Entry point for the sovereign `svcctl` userspace service control utility.
/// @param argc Argument count.
/// @param argv Argument vector.
/// @return Zero on success, or non-zero exit code.
/// @satisfies VICTORIOS-SVC-004-04
int main(int argc, char** argv)
{
    if (argc < 2) {
        return printUsage();
    }
    if ((strcmp(argv[1], "status") == 0) || (strcmp(argv[1], "graph") == 0)) {
        return cmdStatusOrGraph();
    }
    if (strcmp(argv[1], "logs") == 0) {
        return (argc >= 3) ? cmdLogs(argv[2]) : printUsage();
    }
    if (strcmp(argv[1], "commit") == 0) {
        if (argc < 3) {
            return printUsage();
        }
        return cmdCommit(argv[2], (argc >= 4) ? argv[3] : kDefaultBundlePath);
    }
    if (strcmp(argv[1], "rollback") == 0) {
        if (svc_rollback_generation() != 0) {
            (void)fprintf(stderr, "svcctl: rollback failed (errno=%d)\n", errno);
            return 1;
        }
        (void)puts("svcctl: rolled back generation");
        return 0;
    }
    if ((strcmp(argv[1], "start") == 0) || (strcmp(argv[1], "stop") == 0) || (strcmp(argv[1], "restart") == 0)) {
        return cmdLifecycle(argc, argv);
    }
    return printUsage();
}
