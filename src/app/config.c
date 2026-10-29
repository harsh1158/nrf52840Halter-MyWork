#include "halter/app/config.h"

#include <string.h>

#include "halter/flash/page.h"
#include "halter/util/le.h"

static const uint16_t k_all_keys[] = {HALTER_CFG_KEY_LEAD_MODE, HALTER_CFG_KEY_SAMPLE_PERIOD_NS,
                                      HALTER_CFG_KEY_AFE_ADCMAX, HALTER_CFG_KEY_CONFIG_VERSION};

void halter_config_profile_in(const halter_config_t *c, const halter_profile_in_t *base,
                              halter_profile_in_t *in)
{
    *in = *base;
    in->lead_mode = c->lead_mode;
    in->rate_num = 1000000000u; /* rate = 1 s / period */
    in->rate_den = c->period_ns;
}

void halter_config_encode(const halter_config_t *c, uint8_t out[HALTER_CONFIG_RECORD_SIZE])
{
    memset(out, 0, HALTER_CONFIG_RECORD_SIZE);
    out[0] = HALTER_CONFIG_RECORD_FORMAT;
    out[1] = c->lead_mode;
    halter_put_le32(out + 4, c->version);
    halter_put_le32(out + 8, c->period_ns);
}

halter_status_t halter_config_decode(halter_config_t *c, const uint8_t *in, size_t len)
{
    if (c == NULL || in == NULL || len != HALTER_CONFIG_RECORD_SIZE ||
        in[0] != HALTER_CONFIG_RECORD_FORMAT || in[1] == 0u ||
        in[1] > HALTER_CONFIG_MAX_LEAD_MODE || in[2] != 0u || in[3] != 0u) {
        return HALTER_ERR_FORMAT;
    }
    c->lead_mode = in[1];
    c->version = halter_get_le32(in + 4);
    c->period_ns = halter_get_le32(in + 8);
    return HALTER_OK;
}

static size_t put_entry(const halter_config_t *c, const halter_profile_t *p, uint16_t key,
                        uint8_t *out)
{
    halter_put_le16(out, key);
    switch (key) {
    case HALTER_CFG_KEY_LEAD_MODE:
        out[2] = 1;
        out[3] = c->lead_mode;
        return 4;
    case HALTER_CFG_KEY_SAMPLE_PERIOD_NS:
        out[2] = 4;
        halter_put_le32(out + 3, c->period_ns);
        return 7;
    case HALTER_CFG_KEY_AFE_ADCMAX:
        out[2] = 4;
        halter_put_le32(out + 3, p->afe.adcmax);
        return 7;
    case HALTER_CFG_KEY_CONFIG_VERSION:
        out[2] = 4;
        halter_put_le32(out + 3, c->version);
        return 7;
    default:
        return 0;
    }
}

static bool known(uint16_t key)
{
    for (size_t i = 0; i < sizeof(k_all_keys) / sizeof(k_all_keys[0]); i++) {
        if (k_all_keys[i] == key) {
            return true;
        }
    }
    return false;
}

halter_cfg_result_t halter_config_get(const halter_config_t *c, const halter_profile_t *p,
                                      const uint8_t *req, size_t len, uint8_t *out, size_t cap,
                                      size_t *out_len)
{
    if (len < 2u || cap < HALTER_CONFIG_RESULT_MAX) {
        return HALTER_CFG_BAD_LENGTH;
    }
    size_t count = halter_get_le16(req);
    if (len != 2u + 2u * count) {
        return HALTER_CFG_BAD_LENGTH;
    }
    if (count > sizeof(k_all_keys) / sizeof(k_all_keys[0])) {
        return HALTER_CFG_INVALID_ARGUMENT; /* more keys than exist: a duplicate or unknown */
    }
    uint16_t keys[4];
    size_t n = count == 0u ? 4u : count;
    for (size_t i = 0; i < n; i++) {
        keys[i] = count == 0u ? k_all_keys[i] : halter_get_le16(req + 2u + 2u * i);
        if (!known(keys[i])) {
            return HALTER_CFG_INVALID_ARGUMENT;
        }
        for (size_t j = 0; j < i; j++) {
            if (keys[j] == keys[i]) {
                return HALTER_CFG_INVALID_ARGUMENT;
            }
        }
    }
    halter_put_le32(out, c->version);
    halter_put_le16(out + 4, (uint16_t)n);
    halter_put_le16(out + 6, 0);
    size_t pos = 8;
    for (size_t i = 0; i < n; i++) {
        pos += put_entry(c, p, keys[i], out + pos);
    }
    *out_len = pos;
    return HALTER_CFG_OK;
}

halter_cfg_result_t halter_config_set(const halter_config_t *cur, const halter_profile_in_t *base,
                                      bool session_active, const uint8_t *req, size_t len,
                                      halter_config_t *next, halter_profile_t *next_profile)
{
    if (len < 8u) {
        return HALTER_CFG_BAD_LENGTH;
    }
    uint32_t expected = halter_get_le32(req);
    size_t count = halter_get_le16(req + 4);
    if (halter_get_le16(req + 6) != 0u) {
        return HALTER_CFG_INVALID_ARGUMENT;
    }
    halter_config_t c = *cur;
    bool seen_lead = false, seen_period = false;
    size_t pos = 8;
    for (size_t i = 0; i < count; i++) {
        if (len - pos < 3u || len - pos - 3u < req[pos + 2u]) {
            return HALTER_CFG_BAD_LENGTH;
        }
        uint16_t key = halter_get_le16(req + pos);
        uint8_t vlen = req[pos + 2u];
        const uint8_t *v = req + pos + 3u;
        if (key == HALTER_CFG_KEY_LEAD_MODE && vlen == 1u && !seen_lead) {
            if (v[0] == 0u || v[0] > HALTER_CONFIG_MAX_LEAD_MODE) {
                return HALTER_CFG_INVALID_ARGUMENT;
            }
            c.lead_mode = v[0];
            seen_lead = true;
        } else if (key == HALTER_CFG_KEY_SAMPLE_PERIOD_NS && vlen == 4u && !seen_period) {
            c.period_ns = halter_get_le32(v);
            seen_period = true;
        } else {
            return HALTER_CFG_INVALID_ARGUMENT; /* unknown, read-only, duplicate or bad length */
        }
        pos += 3u + vlen;
    }
    if (pos != len) {
        return HALTER_CFG_BAD_LENGTH;
    }
    if (count == 0u) {
        return HALTER_CFG_INVALID_ARGUMENT;
    }
    if (session_active) {
        return HALTER_CFG_INVALID_STATE;
    }
    if (expected != cur->version) {
        return HALTER_CFG_VERSION_MISMATCH;
    }
    halter_profile_in_t in;
    halter_config_profile_in(&c, base, &in);
    if (c.period_ns == 0u || halter_profile_compute(&in, next_profile) != HALTER_OK) {
        return HALTER_CFG_INVALID_ARGUMENT;
    }
    c.version = cur->version + 1u;
    *next = c;
    return HALTER_CFG_OK;
}
