#include "common.h"
#include <strings.h>
int main(void)
{
    CHECK(strcmp("abc", "abc") == 0);
    CHECK(strcmp("abc", "abd") < 0);
    CHECK(strncmp("abcdef", "abcxyz", 3U) == 0);
    CHECK(strcasecmp("PoSiX", "posix") == 0);
    CHECK(strncasecmp("PoSiX-OS", "posix_os", 5U) == 0);
    return 0;
}
