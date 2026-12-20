#include "common.h"
int main(void) {
    const char* s = "abracadabra";
    CHECK(strchr(s, 'c') == s + 4);
    CHECK(strrchr(s, 'a') == s + 10);
    CHECK(strchr(s, 'z') == NULL);
    CHECK(strchrnul(s, 'z') == s + strlen(s));
    return 0;
}
