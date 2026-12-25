#include "common.h"
#include <unistd.h>
int main(void)
{
    const char* path = "/tmp/ansi_rwplus.txt";
    FILE* f          = fopen(path, "w+");
    CHECK(f != NULL);
    fputs("hello", f);
    fseek(f, 0, SEEK_SET);
    char buf[16] = { 0 };
    CHECK(fread(buf, 1U, 5U, f) == 5U && strcmp(buf, "hello") == 0);
    fclose(f);
    unlink(path);
    return 0;
}
