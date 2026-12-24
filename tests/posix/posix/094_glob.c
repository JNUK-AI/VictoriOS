#include "common.h"
#include <glob.h>
int main(void)
{
    glob_t g = { 0 };
    CHECK(glob("/etc/*", 0, NULL, &g) == 0 && g.gl_pathc > 0U);
    globfree(&g);
    return 0;
}
