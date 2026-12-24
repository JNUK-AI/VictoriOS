#include "common.h"
#include <regex.h>
int main(void)
{
    regex_t re;
    regmatch_t rm[2];
    CHECK(regcomp(&re, "^a\\([0-9]*\\)z$", 0) == 0);
    CHECK(regexec(&re, "a123z", 2U, rm, 0) == 0 && rm[1].rm_so == 1 && rm[1].rm_eo == 4);
    regfree(&re);
    return 0;
}
