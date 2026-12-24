#include "common.h"
int main(void)
{
    int* arr = (int*)calloc(32U, sizeof(int));
    CHECK(arr != NULL);
    for (int i = 0; i < 32; ++i)
        CHECK(arr[i] == 0);
    free(arr);
    return 0;
}
