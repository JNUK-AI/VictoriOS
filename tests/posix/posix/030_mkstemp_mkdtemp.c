#include "common.h"
#include <unistd.h>
int main(void)
{
    char ftmpl[] = "/tmp/p_tmp_XXXXXX";
    int fd       = mkstemp(ftmpl);
    CHECK(fd >= 0 && access(ftmpl, F_OK) == 0);
    close(fd);
    unlink(ftmpl);
    char dtmpl[] = "/tmp/p_dir_XXXXXX";
    CHECK(mkdtemp(dtmpl) == dtmpl && access(dtmpl, F_OK) == 0);
    rmdir(dtmpl);
    return 0;
}
