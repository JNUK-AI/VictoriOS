#include "common.h"
#include <unistd.h>
int main(void)
{
    const char* p = "/tmp/p_getline.txt";
    FILE* f       = fopen(p, "w");
    CHECK(f != NULL);
    fputs("alpha:beta\ngamma\n", f);
    fclose(f);
    f          = fopen(p, "r");
    char* line = NULL;
    size_t cap = 0U;
    CHECK(getdelim(&line, &cap, ':', f) == 6 && strcmp(line, "alpha:") == 0);
    CHECK(getline(&line, &cap, f) == 5 && strcmp(line, "beta\n") == 0);
    free(line);
    fclose(f);
    unlink(p);
    return 0;
}
