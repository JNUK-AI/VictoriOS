#include "common.h"
#include <signal.h>
int main(void)
{
    static char alt[16384];
    stack_t ss  = { alt, 0, sizeof(alt) };
    stack_t old = { 0 };
    CHECK(sigaltstack(&ss, &old) == 0);
    stack_t cur = { 0 };
    CHECK(sigaltstack(NULL, &cur) == 0 && cur.ss_sp == alt && cur.ss_size == sizeof(alt));
    return 0;
}
