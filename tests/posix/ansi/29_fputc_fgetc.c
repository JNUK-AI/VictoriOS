#include "common.h"
#include <unistd.h>
int main(void)
{
    const char* path = "/tmp/ansi_fputc.txt";
    FILE* f          = fopen(path, "w");
    CHECK(f != NULL && fputc('A', f) == 'A' && fputc('Z', f) == 'Z');
    fclose(f);
    f = fopen(path, "r");
    CHECK(f != NULL && fgetc(f) == 'A' && fgetc(f) == 'Z' && fgetc(f) == EOF);
    fclose(f);
    unlink(path);
    return 0;
}
