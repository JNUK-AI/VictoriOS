#include "common.h"
#include <getopt.h>
int main(void)
{
    char a0[] = "prog", a1[] = "--out=file.txt", a2[] = "-v";
    char* argv[] = { a0, a1, a2, NULL };
    struct option opts[]
        = { { "out", required_argument, NULL, 'o' }, { "verbose", no_argument, NULL, 'v' }, { NULL, 0, NULL, 0 } };
    optind = 1;
    CHECK(getopt_long(3, argv, "o:v", opts, NULL) == 'o' && strcmp(optarg, "file.txt") == 0);
    CHECK(getopt_long(3, argv, "o:v", opts, NULL) == 'v');
    return 0;
}
