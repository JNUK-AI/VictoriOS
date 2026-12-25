#include "common.h"
#include <netdb.h>
int main(void)
{
    struct addrinfo hints = { 0 }, *res = NULL;
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    CHECK(getaddrinfo("localhost", "80", &hints, &res) == 0 && res != NULL);
    freeaddrinfo(res);
    return 0;
}
