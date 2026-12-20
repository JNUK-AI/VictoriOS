#include "common.h"
#include <unistd.h>
int main(void) {
    const char* path = "/tmp/ansi_setvbuf.txt";
    char vbuf[128];
    FILE* f = fopen(path, "w");
    CHECK(f != NULL && setvbuf(f, vbuf, _IOFBF, sizeof(vbuf)) == 0);
    fputs("buffered", f);
    CHECK(fflush(f) == 0);
    fclose(f);
    unlink(path);
    return 0;
}
