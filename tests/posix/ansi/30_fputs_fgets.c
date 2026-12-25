#include "common.h"
#include <unistd.h>
int main(void)
{
    const char* path = "/tmp/ansi_fgets.txt";
    FILE* f          = fopen(path, "w");
    CHECK(f != NULL && fputs("first\nsecond\n", f) >= 0);
    fclose(f);
    f = fopen(path, "r");
    char line[32];
    CHECK(fgets(line, sizeof(line), f) != NULL && strcmp(line, "first\n") == 0);
    CHECK(fgets(line, sizeof(line), f) != NULL && strcmp(line, "second\n") == 0);
    CHECK(fgets(line, sizeof(line), f) == NULL);
    fclose(f);
    unlink(path);
    return 0;
}
