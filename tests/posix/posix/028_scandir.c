#include "common.h"
#include <dirent.h>
static int only_motd(const struct dirent* d)
{
    return strcmp(d->d_name, "motd") == 0;
}
int main(void)
{
    struct dirent** list = NULL;
    int n                = scandir("/etc", &list, only_motd, alphasort);
    CHECK(n == 1 && list != NULL && strcmp(list[0]->d_name, "motd") == 0);
    free(list[0]);
    free(list);
    return 0;
}
