#include "test_harness.h"

#include "halter/common/halter_status.h"
#include "halter/common/halter_version.h"

static void test_version_packing(void)
{
    CHECK_EQ(halter_version(), (HALTER_VERSION_MAJOR << 16) |
                                   (HALTER_VERSION_MINOR << 8) |
                                   HALTER_VERSION_PATCH);
}

static void test_status_ok_is_zero(void)
{
    CHECK_EQ(HALTER_OK, 0);
    CHECK(HALTER_ERR_UNCERTAIN != HALTER_OK);
}

int main(void)
{
    RUN(test_version_packing);
    RUN(test_status_ok_is_zero);
    return TEST_RESULT();
}
