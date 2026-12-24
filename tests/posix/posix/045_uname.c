#include "common.h"
#include <sys/utsname.h>
int main(void)
{
    struct utsname u;
    CHECK(uname(&u) == 0 && strcmp(u.machine, "x86_64") == 0 && strlen(u.sysname) > 0U);
    return 0;
}
