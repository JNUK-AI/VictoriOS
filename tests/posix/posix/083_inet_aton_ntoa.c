#include "common.h"
#include <arpa/inet.h>
int main(void)
{
    struct in_addr ina;
    CHECK(inet_aton("192.168.1.10", &ina) == 1);
    CHECK(strcmp(inet_ntoa(ina), "192.168.1.10") == 0);
    CHECK(inet_addr("127.0.0.1") == htonl(INADDR_LOOPBACK));
    return 0;
}
