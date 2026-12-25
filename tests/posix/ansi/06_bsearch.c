#include "common.h"
static int cmp_int(const void* a, const void* b)
{
    int va = *(const int*)a;
    int vb = *(const int*)b;
    return (va > vb) - (va < vb);
}
int main(void)
{
    int arr[]  = { -10, -2, 0, 3, 7, 15, 42 };
    int key    = 15;
    int* found = (int*)bsearch(&key, arr, 7U, sizeof(int), cmp_int);
    CHECK(found != NULL && *found == 15);
    key = 14;
    CHECK(bsearch(&key, arr, 7U, sizeof(int), cmp_int) == NULL);
    return 0;
}
