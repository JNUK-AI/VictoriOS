#include "common.h"
#include <sys/socket.h>
#include <unistd.h>
int main(void) {
    int sv[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    CHECK(send(sv[0], "pair", 4U, 0) == 4);
    char b[8] = { 0 };
    CHECK(recv(sv[1], b, 4U, 0) == 4 && strcmp(b, "pair") == 0);
    close(sv[0]);
    close(sv[1]);
    return 0;
}
