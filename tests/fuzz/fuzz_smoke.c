/*
 * libFuzzer entry point stub. Parsers added in WBS 1.2+ get their own
 * fuzz targets with the same shape.
 */
#include <stddef.h>
#include <stdint.h>

#include "halter/common/halter_version.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    (void)data;
    (void)size;
    (void)halter_version();
    return 0;
}
