#include "common.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
int main(void)
{
    const char* sp = "/tmp/p_unix_s";
    unlink(sp);
    int srv = socket(AF_UNIX, SOCK_STREAM, 0);
    int cli = socket(AF_UNIX, SOCK_STREAM, 0);
    CHECK(srv >= 0 && cli >= 0);
    struct sockaddr_un addr = { 0 };
    addr.sun_family         = AF_UNIX;
    strcpy(addr.sun_path, sp);
    CHECK(bind(srv, (struct sockaddr*)&addr, sizeof(addr)) == 0 && listen(srv, 4) == 0);
    CHECK(connect(cli, (struct sockaddr*)&addr, sizeof(addr)) == 0);
    int acc = accept(srv, NULL, NULL);
    CHECK(acc >= 0 && send(cli, "unx", 3U, 0) == 3);
    char b[8] = { 0 };
    CHECK(recv(acc, b, 3U, 0) == 3 && strcmp(b, "unx") == 0);
    close(acc);
    close(cli);
    close(srv);
    unlink(sp);
    return 0;
}
