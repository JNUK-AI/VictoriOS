#include "common.h"
int main(void)
{
    FILE* f = popen("echo popen-pass", "r");
    CHECK(f != NULL);
    char buf[32] = { 0 };
    CHECK(fgets(buf, sizeof(buf), f) != NULL && strcmp(buf, "popen-pass\n") == 0);
    int st = pclose(f);
    CHECK(st == 0);
    return 0;
}
