#include "common.h"
#include <arpa/inet.h>
#include <netdb.h>
int main(void) {
    struct servent* se = getservbyname("http", "tcp");
    CHECK(se != NULL && ntohs((uint16_t)se->s_port) == 80U);
    CHECK(getservbyport(htons(80U), "tcp") != NULL);
    return 0;
}
