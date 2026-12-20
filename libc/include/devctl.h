#ifndef _VICTORIOS_DEVCTL_H
#define _VICTORIOS_DEVCTL_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Send device control command `dcmd` to open descriptor `fildes`.
/// @param fildes Open device file descriptor.
/// @param dcmd Device-specific command identifier.
/// @param dev_data_ptr Optional input/output data buffer.
/// @param nbyte Byte size of `dev_data_ptr`.
/// @param dev_info_ptr Optional output receiving device status info.
/// @return Zero on success, or positive `errno`.
int posix_devctl(int fildes, int dcmd, void* dev_data_ptr, size_t nbyte, int* dev_info_ptr);

#ifdef __cplusplus
}
#endif

#endif
