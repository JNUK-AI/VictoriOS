#include "common.h"
#include <unistd.h>
int main(void)
{
    const char* p1 = "/tmp/ansi_freopen1.txt";
    const char* p2 = "/tmp/ansi_freopen2.txt";
    FILE* f        = fopen(p1, "w");
    CHECK(f != NULL);
    fputs("one", f);
    f = freopen(p2, "w", f);
    CHECK(f != NULL);
    fputs("two", f);
    fclose(f);
    f            = fopen(p2, "r");
    char buf[16] = { 0 };
    CHECK(f != NULL && fgets(buf, sizeof(buf), f) != NULL && strcmp(buf, "two") == 0);
    fclose(f);
    unlink(p1);
    unlink(p2);
    return 0;
}
