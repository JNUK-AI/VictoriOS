#ifndef VICTORIOS_POSIX_TEST_COMMON_H
#define VICTORIOS_POSIX_TEST_COMMON_H

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "[FAIL] %s:%d: %s (errno=%d)\n", __FILE__, __LINE__, #cond, errno);                        \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

#endif
