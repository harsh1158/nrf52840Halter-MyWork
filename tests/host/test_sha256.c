/* SHA-256 against FIPS 180-4 vectors (cross-checked with Python hashlib). */
#include <string.h>

#include "test_harness.h"

#include "halter/util/sha256.h"

static void hex(const uint8_t d[32], char out[65])
{
    static const char *x = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out[2 * i] = x[d[i] >> 4];
        out[2 * i + 1] = x[d[i] & 15];
    }
    out[64] = 0;
}

static void digest(const uint8_t *m, size_t len, char out[65])
{
    halter_sha256_t c;
    uint8_t d[32];
    halter_sha256_init(&c);
    halter_sha256_update(&c, m, len);
    halter_sha256_final(&c, d);
    hex(d, out);
}

static void test_fips_vectors(void)
{
    char h[65];
    digest((const uint8_t *)"", 0, h);
    CHECK(strcmp(h, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);
    digest((const uint8_t *)"abc", 3, h);
    CHECK(strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);
    const char *m = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    digest((const uint8_t *)m, strlen(m), h);
    CHECK(strcmp(h, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1") == 0);
}

static void test_million_a_in_pieces(void)
{
    static uint8_t a[1000];
    memset(a, 'a', sizeof(a));
    halter_sha256_t c;
    uint8_t d[32];
    char h[65];
    halter_sha256_init(&c);
    for (int i = 0; i < 1000; i++) {
        halter_sha256_update(&c, a, sizeof(a));
    }
    halter_sha256_final(&c, d);
    hex(d, h);
    CHECK(strcmp(h, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0") == 0);
}

static void test_odd_split_boundaries(void)
{
    static uint8_t data[10007];
    for (size_t i = 0; i < sizeof(data); i++) {
        data[i] = (uint8_t)(i * 7u + 3u);
    }
    /* Feed with uneven chunk sizes crossing block boundaries. */
    halter_sha256_t c;
    uint8_t d[32];
    char h[65];
    halter_sha256_init(&c);
    size_t off = 0, step = 1;
    while (off < sizeof(data)) {
        size_t n = (off + step > sizeof(data)) ? sizeof(data) - off : step;
        halter_sha256_update(&c, data + off, n);
        off += n;
        step = (step * 3u + 1u) % 131u + 1u;
    }
    halter_sha256_final(&c, d);
    hex(d, h);
    CHECK(strcmp(h, "a9183d620a0eed0f01e505e2632d536cf1759163c6938203abc38afe286c37a2") == 0);
}

int main(void)
{
    RUN(test_fips_vectors);
    RUN(test_million_a_in_pieces);
    RUN(test_odd_split_boundaries);
    return TEST_RESULT();
}
