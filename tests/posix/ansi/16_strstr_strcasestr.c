#include "common.h"
int main(void) {
    const char* s = "Microkernel POSIX OS";
    CHECK(strstr(s, "POSIX") == s + 12);
    CHECK(strstr(s, "missing") == NULL);
    CHECK(strcasestr(s, "posix") == s + 12);
    return 0;
}
