#include "common.h"
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
int main(void)
{
    DIR* d = opendir("/etc");
    CHECK(d != NULL);
    int found = 0;
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, "motd") == 0)
            found = 1;
    }
    CHECK(found == 1);
    rewinddir(d);
    CHECK(readdir(d) != NULL);
    closedir(d);
    int dfd = open("/etc", O_RDONLY | O_DIRECTORY);
    CHECK(dfd >= 0);
    d = fdopendir(dfd);
    CHECK(d != NULL && readdir(d) != NULL);
    closedir(d);
    return 0;
}
