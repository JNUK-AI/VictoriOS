#include "common.h"
int main(void)
{
    int a = 0, b = 0;
    char word[16] = { 0 };
    int n         = sscanf("123:hello:-45", "%d:%15[^:]:%d", &a, word, &b);
    CHECK(n == 3 && a == 123 && strcmp(word, "hello") == 0 && b == -45);
    unsigned hex = 0;
    CHECK(sscanf("0xff", "%x", &hex) == 1 && hex == 255U);
    return 0;
}
