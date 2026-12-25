#include "common.h"
#include <unistd.h>
int main(void)
{
    const char* path = "/tmp/ansi_ungetc.txt";
    FILE* f          = fopen(path, "w");
    CHECK(f != NULL);
    fputs("xyz", f);
    fclose(f);
    f = fopen(path, "r");
    CHECK(f != NULL && fgetc(f) == 'x');
    CHECK(ungetc('Q', f) == 'Q' && fgetc(f) == 'Q' && fgetc(f) == 'y');
    fclose(f);
    unlink(path);
    return 0;
}
