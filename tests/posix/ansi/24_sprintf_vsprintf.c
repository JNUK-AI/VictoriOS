#include "common.h"
#include <stdarg.h>
static int fmt_wrap(char* out, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsprintf(out, fmt, ap);
    va_end(ap);
    return r;
}
int main(void) {
    char buf[64];
    CHECK(sprintf(buf, "%lld:%llu", -42LL, 99ULL) == 6 && strcmp(buf, "-42:99") == 0);
    CHECK(fmt_wrap(buf, "[%5s]", "ok") == 7 && strcmp(buf, "[   ok]") == 0);
    return 0;
}
