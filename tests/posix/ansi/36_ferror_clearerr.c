#include "common.h"
#include <unistd.h>
int main(void)
{
    const char* path = "/tmp/ansi_ferror.txt";
    FILE* f          = fopen(path, "w");
    CHECK(f != NULL);
    fclose(f);
    f = fopen(path, "r");
    CHECK(f != NULL && fgetc(f) == EOF && feof(f) != 0);
    clearerr(f);
    CHECK(feof(f) == 0 && ferror(f) == 0);
    fclose(f);
    unlink(path);
    return 0;
}
