#include "common.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
int main(void)
{
    int srv = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    int cli = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    CHECK(srv >= 0 && cli >= 0);
    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in addr = { 0 };
    addr.sin_family         = AF_INET;
    addr.sin_port           = htons(18082U);
    addr.sin_addr.s_addr    = htonl(INADDR_LOOPBACK);
    CHECK(bind(srv, (struct sockaddr*)&addr, sizeof(addr)) == 0 && listen(srv, 4) == 0);
    CHECK(connect(cli, (struct sockaddr*)&addr, sizeof(addr)) == 0);
    int acc = accept(srv, NULL, NULL);
    CHECK(acc >= 0 && send(cli, "tcp", 3U, 0) == 3);
    char b[8] = { 0 };
    CHECK(recv(acc, b, 3U, 0) == 3 && strcmp(b, "tcp") == 0);
    close(acc);
    close(cli);
    close(srv);
    return 0;
}
