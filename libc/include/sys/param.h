#ifndef _VICTORIOS_SYS_PARAM_H
#define _VICTORIOS_SYS_PARAM_H

#include <limits.h>

/// @brief Bits per byte (`CHAR_BIT`).
#define NBBY CHAR_BIT
/// @brief Maximum pathname length alias (`PATH_MAX`).
#define MAXPATHLEN PATH_MAX
/// @brief Maximum hostname length (`64`).
#define MAXHOSTNAMELEN 64

/// @brief Return smaller of `a` and `b`.
#define MIN(a, b) (((a) < (b)) ? (a) : (b))
/// @brief Return larger of `a` and `b`.
#define MAX(a, b) (((a) > (b)) ? (a) : (b))
/// @brief Compute number of units of size `y` needed for `x`.
#define howmany(x, y) (((x) + ((y) - 1)) / (y))
/// @brief Round `x` up to nearest multiple of `y`.
#define roundup(x, y) ((((x) + ((y) - 1)) / (y)) * (y))

#endif
