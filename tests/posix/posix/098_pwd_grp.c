#include "common.h"
#include <grp.h>
#include <pwd.h>
int main(void)
{
    struct passwd* pw = getpwuid(0U);
    CHECK(pw != NULL && strcmp(pw->pw_name, "root") == 0);
    struct passwd pw2, *res = NULL;
    char buf[256];
    CHECK(getpwuid_r(0U, &pw2, buf, sizeof(buf), &res) == 0 && res == &pw2);
    struct group* gr = getgrgid(0U);
    CHECK(gr != NULL && strcmp(gr->gr_name, "root") == 0);
    return 0;
}
