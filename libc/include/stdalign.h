#ifndef _VICTORIOS_STDALIGN_H
#define _VICTORIOS_STDALIGN_H

#ifndef __cplusplus
/// @brief Alignment specifier alias required by `ISO` C11/C17.
#define alignas _Alignas
/// @brief Alignment query operator alias required by `ISO` C11/C17.
#define alignof _Alignof
#endif

/// @brief Indicates `alignas` is defined.
#define __alignas_is_defined 1
/// @brief Indicates `alignof` is defined.
#define __alignof_is_defined 1

#endif
