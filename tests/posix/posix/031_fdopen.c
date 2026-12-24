#include "common.h"
#include <unistd.h>
int main(void)
{
    int fds[2];
    CHECK(pipe(fds) == 0);
    FILE* fw = fdopen(fds[1], "w");
    FILE* fr = fdopen(fds[0], "r");
    CHECK(fw != NULL && fr != NULL);
    fputs("fdopen-ok\n", fw);
    fflush(fw);
    char buf[32] = { 0 };
    CHECK(fgets(buf, sizeof(buf), fr) != NULL && strcmp(buf, "fdopen-ok\n") == 0);
    fclose(fw);
    fclose(fr);
    return 0;
}
