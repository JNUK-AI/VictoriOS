#include "common.h"
#include <libgen.h>
int main(void)
{
    char p1[] = "/usr/bin/sh";
    char p2[] = "/usr/bin/sh";
    CHECK(strcmp(dirname(p1), "/usr/bin") == 0);
    CHECK(strcmp(basename(p2), "sh") == 0);
    char p3[] = "/";
    CHECK(strcmp(dirname(p3), "/") == 0);
    return 0;
}
