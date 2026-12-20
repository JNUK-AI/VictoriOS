#include "common.h"
int main(void)
{
    char* p = (char*)malloc(16U);
    CHECK(p != NULL);
    strcpy(p, "victorios");
    p = (char*)realloc(p, 256U);
    CHECK(p != NULL && strcmp(p, "victorios") == 0);
    p = (char*)realloc(p, 8U);
    CHECK(p != NULL && memcmp(p, "victorios", 7U) == 0);
    free(p);
    return 0;
}
