#include "common.h"
int main(void) {
    void* p = NULL;
    CHECK(posix_memalign(&p, 64U, 256U) == 0 && p != NULL && ((uintptr_t)p & 63U) == 0U);
    free(p);
    void* a = aligned_alloc(32U, 128U);
    CHECK(a != NULL && ((uintptr_t)a & 31U) == 0U);
    free(a);
    return 0;
}
