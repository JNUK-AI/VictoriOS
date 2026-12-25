#include "common.h"
#include <sys/socket.h>
#include <unistd.h>
int main(void)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(s >= 0);
    int val = 1;
    CHECK(setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &val, sizeof(val)) == 0);
    int out       = 0;
    socklen_t len = sizeof(out);
    CHECK(getsockopt(s, SOL_SOCKET, SO_REUSEADDR, &out, &len) == 0 && out != 0);
    int err = 0;
    len     = sizeof(err);
    CHECK(getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0);
    close(s);
    return 0;
}
