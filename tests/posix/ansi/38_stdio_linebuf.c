#include "common.h"
#include <unistd.h>
int main(void)
{
    const char* path = "/tmp/ansi_lbf.txt";
    FILE* f          = fopen(path, "w");
    CHECK(f != NULL && setvbuf(f, NULL, _IOLBF, 64U) == 0);
    fputs("line1\n", f);
    fclose(f);
    unlink(path);
    return 0;
}
