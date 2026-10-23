#ifndef HALTER_VERSION_H
#define HALTER_VERSION_H

#include <stdint.h>

#define HALTER_VERSION_MAJOR 0
#define HALTER_VERSION_MINOR 1
#define HALTER_VERSION_PATCH 0

/* Packed as 0x00MMmmpp. */
uint32_t halter_version(void);

#endif /* HALTER_VERSION_H */
