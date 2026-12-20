#include "common.h"
#include <net/if.h>
int main(void) {
    unsigned int idx = if_nametoindex("lo");
    CHECK(idx == 1U);
    char name[IF_NAMESIZE] = { 0 };
    CHECK(if_indextoname(idx, name) == name && strcmp(name, "lo") == 0);
    return 0;
}
