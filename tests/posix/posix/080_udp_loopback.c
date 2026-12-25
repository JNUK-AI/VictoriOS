#include "common.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
int main(void)
{
    int rx = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    int tx = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    CHECK(rx >= 0 && tx >= 0);
    struct sockaddr_in addr = { 0 };
    addr.sin_family         = AF_INET;
    addr.sin_port           = htons(18081U);
    addr.sin_addr.s_addr    = htonl(INADDR_LOOPBACK);
    CHECK(bind(rx, (struct sockaddr*)&addr, sizeof(addr)) == 0);
    CHECK(sendto(tx, "udp", 3U, 0, (struct sockaddr*)&addr, sizeof(addr)) == 3);
    char b[8] = { 0 };
    CHECK(recvfrom(rx, b, 4U, 0, NULL, NULL) == 3 && strcmp(b, "udp") == 0);
    close(tx);
    close(rx);
    return 0;
}
