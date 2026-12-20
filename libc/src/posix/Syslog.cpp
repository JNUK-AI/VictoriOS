#include "victorios/libc/SyslogOps.hpp"

#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace victorios::libc::detail {

namespace {

    /// @brief Create each missing parent directory of the sink path.
    /// @param path null-terminated sink file path starting with `/`.
    void ensureSinkParents(const char* path) noexcept
    {
        char buf[128] { };
        size_t len = 0U;
        while (path[len] != '\0' && len + 1U < sizeof(buf)) {
            buf[len] = path[len];
            if (path[len] == '/' && len > 0U) {
                buf[len] = '\0';
                (void)mkdir(buf, 0755U);
                buf[len] = '/';
            }
            ++len;
        }
    }

} // namespace

/// @brief Append one formatted line to the guest syslog sink file.
/// @param line null-terminated line including its trailing newline.
void appendSyslogLine(const char* line)
{
    if (line == nullptr)
        return;
    ensureSinkParents(VICTORIOS_SYSLOG_SINK);
    const int fd = open(VICTORIOS_SYSLOG_SINK, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0)
        return;
    const size_t len = strlen(line);
    (void)write(fd, line, len);
    (void)close(fd);
}

} // namespace victorios::libc::detail
