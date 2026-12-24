#include "common.h"
int main(void)
{
    void* p = malloc(128U);
    CHECK(p != NULL);
    memset(p, 0xA5, 128U);
    CHECK(((unsigned char*)p)[0] == 0xA5 && ((unsigned char*)p)[127] == 0xA5);
    free(p);
    free(NULL);
    return 0;
}
