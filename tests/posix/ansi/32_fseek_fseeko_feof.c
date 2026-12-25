#include "common.h"
#include <unistd.h>
int main(void)
{
    const char* path = "/tmp/ansi_fseek.txt";
    FILE* f          = fopen(path, "w");
    CHECK(f != NULL);
    fputs("0123456789", f);
    fclose(f);
    f = fopen(path, "r");
    CHECK(f != NULL && fseeko(f, 5, SEEK_SET) == 0 && fgetc(f) == '5');
    CHECK(fseek(f, 0, SEEK_END) == 0 && fgetc(f) == EOF && feof(f) != 0);
    fclose(f);
    unlink(path);
    return 0;
}
