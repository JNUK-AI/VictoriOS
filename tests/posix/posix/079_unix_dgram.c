#include "common.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
int main(void)
{
    const char* sp = "/tmp/p_unix_d";
    unlink(sp);
    int rx = socket(AF_UNIX, SOCK_DGRAM, 0);
    int tx = socket(AF_UNIX, SOCK_DGRAM, 0);
    CHECK(rx >= 0 && tx >= 0);
    struct sockaddr_un addr = { 0 };
    addr.sun_family         = AF_UNIX;
    strcpy(addr.sun_path, sp);
    CHECK(bind(rx, (struct sockaddr*)&addr, sizeof(addr)) == 0);
    CHECK(sendto(tx, "dg", 2U, 0, (struct sockaddr*)&addr, sizeof(addr)) == 2);
    char b[8] = { 0 };
    CHECK(recvfrom(rx, b, 4U, 0, NULL, NULL) == 2 && strcmp(b, "dg") == 0);
    close(tx);
    close(rx);
    unlink(sp);
    return 0;
}
