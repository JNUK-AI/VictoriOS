#include "common.h"
int main(void)
{
    srand(12345U);
    int a1 = rand();
    int a2 = rand();
    srand(12345U);
    CHECK(rand() == a1 && rand() == a2);
    CHECK(a1 >= 0 && a1 <= RAND_MAX);
    return 0;
}
