#include "common.h"
#include <signal.h>
int main(void)
{
    CHECK(strerror(ENOENT) != NULL && strlen(strerror(ENOENT)) > 0U);
    CHECK(strerror(EINVAL) != NULL && strlen(strerror(EINVAL)) > 0U);
    CHECK(strsignal(SIGSEGV) != NULL && strcmp(strsignal(SIGSYS), "Bad system call") == 0);
    return 0;
}
