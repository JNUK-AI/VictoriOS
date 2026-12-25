#include "common.h"
#include <unistd.h>
int main(void)
{
    const char* path = "/tmp/ansi_fread.bin";
    int tx[4]        = { 10, 20, 30, 40 };
    FILE* f          = fopen(path, "wb");
    CHECK(f != NULL && fwrite(tx, sizeof(int), 4U, f) == 4U);
    fclose(f);
    int rx[4] = { 0 };
    f         = fopen(path, "rb");
    CHECK(f != NULL && fread(rx, sizeof(int), 4U, f) == 4U);
    CHECK(memcmp(tx, rx, sizeof(tx)) == 0);
    fclose(f);
    unlink(path);
    return 0;
}
