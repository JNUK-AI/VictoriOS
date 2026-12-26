#ifndef _VICTORIOS_ALLOCA_H
#define _VICTORIOS_ALLOCA_H

#include <features.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_DEFAULT_SOURCE) || defined(_GNU_SOURCE) || defined(_VICTORIOS_DEFAULT_EXTENSIONS)
/// @brief Allocate `size` bytes on the caller stack frame.
#define alloca(size) __builtin_alloca(size)
#endif

#ifdef __cplusplus
}
#endif

#endif
