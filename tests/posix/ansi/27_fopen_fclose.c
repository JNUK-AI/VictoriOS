#include "common.h"
#include <unistd.h>
int main(void)
{
    const char* path = "/tmp/ansi_fopen.txt";
    FILE* f          = fopen(path, "w");
    CHECK(f != NULL);
    CHECK(fprintf(f, "line=%d\n", 9) > 0);
    CHECK(fclose(f) == 0);
    f = fopen(path, "r");
    CHECK(f != NULL);
    int v = 0;
    CHECK(fscanf(f, "line=%d", &v) == 1 && v == 9);
    CHECK(fclose(f) == 0);
    unlink(path);
    return 0;
}
