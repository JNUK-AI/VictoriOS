#ifndef _VICTORIOS_SYS_SYSMACROS_H
#define _VICTORIOS_SYS_SYSMACROS_H

#include <sys/types.h>

/// @brief Extract major device number from `dev_t`.
#define major(dev) ((unsigned int)(((dev) >> 8) & 0xffU))
/// @brief Extract minor device number from `dev_t`.
#define minor(dev) ((unsigned int)((dev) & 0xffU))
/// @brief Combine major and minor numbers into `dev_t`.
#define makedev(maj, min) ((dev_t)((((maj) & 0xffU) << 8) | ((min) & 0xffU)))

#endif
