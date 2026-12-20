#include "common.h"
#include <arpa/inet.h>
int main(void) {
    CHECK(ntohs(htons(0x1234U)) == 0x1234U);
    CHECK(ntohl(htonl(0x12345678U)) == 0x12345678U);
    CHECK(htons(0x0102U) == 0x0201U);
    return 0;
}
