#include "common.h"
#include <regex.h>
int main(void) {
    regex_t re;
    regmatch_t rm[2];
    CHECK(regcomp(&re, "(foo|bar)+[0-9]+", REG_EXTENDED) == 0);
    CHECK(regexec(&re, "xxbarfoo42yy", 2U, rm, 0) == 0 && rm[0].rm_so == 2 && rm[0].rm_eo == 10);
    regfree(&re);
    return 0;
}
