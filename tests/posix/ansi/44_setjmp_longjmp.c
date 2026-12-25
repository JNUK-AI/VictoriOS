#include "common.h"
#include <setjmp.h>
static jmp_buf g_jb;
static void do_jump(int val)
{
    longjmp(g_jb, val);
}
int main(void)
{
    volatile int step = 0;
    int rc            = setjmp(g_jb);
    if (rc == 0) {
        step = 1;
        do_jump(77);
    }
    CHECK(rc == 77 && step == 1);
    return 0;
}
