#include "common.h"
#include <arpa/inet.h>
int main(void) {
    struct in_addr ina;
    CHECK(inet_pton(AF_INET, "10.0.2.15", &ina) == 1);
    char buf[INET_ADDRSTRLEN] = { 0 };
    CHECK(inet_ntop(AF_INET, &ina, buf, sizeof(buf)) == buf && strcmp(buf, "10.0.2.15") == 0);
    return 0;
}
