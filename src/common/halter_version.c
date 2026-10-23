#include "halter/common/halter_version.h"

uint32_t halter_version(void)
{
    return ((uint32_t)HALTER_VERSION_MAJOR << 16) |
           ((uint32_t)HALTER_VERSION_MINOR << 8) |
           (uint32_t)HALTER_VERSION_PATCH;
}
