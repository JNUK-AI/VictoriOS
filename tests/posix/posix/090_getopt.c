#include "common.h"
#include <getopt.h>
int main(void)
{
    char a0[] = "prog", a1[] = "-a", a2[] = "-b", a3[] = "val";
    char* argv[] = { a0, a1, a2, a3, NULL };
    optind       = 1;
    CHECK(getopt(4, argv, "ab:") == 'a');
    CHECK(getopt(4, argv, "ab:") == 'b' && strcmp(optarg, "val") == 0);
    CHECK(getopt(4, argv, "ab:") == -1);
    return 0;
}
