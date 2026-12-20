#include "common.h"
static int cmp_int(const void* a, const void* b) {
    int va = *(const int*)a;
    int vb = *(const int*)b;
    return (va > vb) - (va < vb);
}
int main(void) {
    int arr[] = { 9, -3, 7, 1, 0, 5, -8, 4 };
    qsort(arr, 8U, sizeof(int), cmp_int);
    for (int i = 1; i < 8; ++i)
        CHECK(arr[i - 1] <= arr[i]);
    return 0;
}
