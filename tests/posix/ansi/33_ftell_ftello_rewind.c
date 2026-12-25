#include "common.h"
#include <unistd.h>
int main(void)
{
    const char* path = "/tmp/ansi_ftell.txt";
    FILE* f          = fopen(path, "w+");
    CHECK(f != NULL);
    fputs("abcdef", f);
    CHECK(ftell(f) == 6L && ftello(f) == 6);
    rewind(f);
    CHECK(ftell(f) == 0L && fgetc(f) == 'a');
    fclose(f);
    unlink(path);
    return 0;
}
