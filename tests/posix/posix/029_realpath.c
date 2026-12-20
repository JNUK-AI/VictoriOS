#include "common.h"
#include <limits.h>
int main(void) {
    char* rp = realpath("/etc/../etc/./motd", NULL);
    CHECK(rp != NULL && strcmp(rp, "/etc/motd") == 0);
    free(rp);
    return 0;
}
