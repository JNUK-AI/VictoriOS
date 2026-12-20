#include "common.h"
#include <arpa/inet.h>
#include <netdb.h>
int main(void) {
    struct hostent* he = gethostbyname("localhost");
    CHECK(he != NULL && he->h_addrtype == AF_INET && he->h_addr_list[0] != NULL);
    struct in_addr ina;
    memcpy(&ina, he->h_addr_list[0], 4U);
    CHECK(gethostbyaddr(&ina, sizeof(ina), AF_INET) != NULL);
    return 0;
}
