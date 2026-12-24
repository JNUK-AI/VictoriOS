#include "common.h"
#include <sys/mman.h>
int main(void)
{
    char* p = (char*)mmap(NULL, 8192U, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(p != MAP_FAILED);
    strcpy(p, "anon-map");
    CHECK(strcmp(p, "anon-map") == 0);
    CHECK(munmap(p, 8192U) == 0);
    return 0;
}
