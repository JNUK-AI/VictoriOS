#define _POSIX_C_SOURCE 202405L
#include <errno.h>
#include <stdalign.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdnoreturn.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>
#include <uchar.h>
#include <unistd.h>
#include <utime.h>

#ifdef _VICTORIOS_LEGACY_ISSUE7
#error "_VICTORIOS_LEGACY_ISSUE7 must stay undefined under strict _POSIX_C_SOURCE=202405L"
#endif

static int cmp_order(const void* a, const void* b, void* ctx)
{
    int va   = *(const int*)a;
    int vb   = *(const int*)b;
    int desc = *(const int*)ctx;
    if (va == vb)
        return 0;
    return desc ? (va < vb ? 1 : -1) : (va < vb ? -1 : 1);
}

int main(void)
{
    if (_POSIX_C_SOURCE != 202405L)
        return 1;
    if (_POSIX_VERSION != 202405L || _POSIX2_VERSION != 202405L || _XOPEN_VERSION != 800)
        return 2;
    if (sysconf(_SC_VERSION) != 202405L || sysconf(_SC_XOPEN_VERSION) != 800L || sysconf(_SC_XOPEN_UNIX) != 1L
        || sysconf(_SC_XOPEN_ENH_I18N) != 1L)
        return 12;
    if (_POSIX2_C_DEV != -1 || _POSIX2_SW_DEV != -1 || _POSIX2_UPE != -1)
        return 13;
    if (sysconf(_SC_2_C_DEV) != -1L || sysconf(_SC_2_SW_DEV) != -1L || sysconf(_SC_2_UPE) != -1L)
        return 14;
    if (__alignas_is_defined != 1 || __alignof_is_defined != 1)
        return 3;
    if (sizeof(char16_t) != 2U || sizeof(char32_t) != 4U)
        return 4;

    atomic_int counter;
    atomic_init(&counter, 10);
    int prev = atomic_fetch_add(&counter, 5);
    if (prev != 10 || atomic_load(&counter) != 15)
        return 5;

    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) != TIME_UTC)
        return 6;

    void* arr = reallocarray(NULL, 8U, sizeof(int));
    if (arr == NULL)
        return 7;
    free(arr);

    errno = 0;
    if (reallocarray(NULL, SIZE_MAX, 2U) != NULL || errno != ENOMEM)
        return 8;

    int vals[4] = { 4, 1, 3, 2 };
    int desc    = 0;
    qsort_r(vals, 4U, sizeof(int), cmp_order, &desc);
    if (vals[0] != 1 || vals[3] != 4)
        return 9;
    desc = 1;
    qsort_r(vals, 4U, sizeof(int), cmp_order, &desc);
    if (vals[0] != 4 || vals[3] != 1)
        return 10;

    unsigned char secret[16];
    for (size_t i = 0U; i < sizeof(secret); ++i)
        secret[i] = 0xAAU;
    explicit_bzero(secret, sizeof(secret));
    for (size_t i = 0U; i < sizeof(secret); ++i) {
        if (secret[i] != 0U)
            return 11;
    }
    return 0;
}
