#include "common.h"
#include <sys/stat.h>
#include <unistd.h>
int main(void) {
    const char* p = "/tmp/p_fifo";
    CHECK(mkfifo(p, 0644) == 0);
    struct stat st;
    CHECK(stat(p, &st) == 0 && S_ISFIFO(st.st_mode));
    unlink(p);
    return 0;
}
