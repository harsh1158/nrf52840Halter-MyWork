#include "halter/sim/kv_sim.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define KV_SLOTS 64u

typedef struct {
    bool used;
    uint16_t key;
    uint16_t len;
    uint8_t value[HALTER_KV_MAX_VALUE];
} kv_slot_t;

struct halter_kv_sim {
    kv_slot_t slots[KV_SLOTS];
    bool cut_armed;
    bool cut_applied;
    uint32_t cut_countdown;
    bool powered_off;
    uint32_t writes;
};

static kv_slot_t *find(halter_kv_sim_t *s, uint16_t key)
{
    for (unsigned i = 0; i < KV_SLOTS; i++) {
        if (s->slots[i].used && s->slots[i].key == key) {
            return &s->slots[i];
        }
    }
    return NULL;
}

static halter_status_t kv_read(void *ctx, uint16_t key, uint8_t *buf, size_t cap, size_t *len)
{
    halter_kv_sim_t *s = ctx;
    if (s->powered_off) {
        return HALTER_ERR_STATE;
    }
    if (buf == NULL || len == NULL) {
        return HALTER_ERR_ARG;
    }
    kv_slot_t *slot = find(s, key);
    if (slot == NULL) {
        return HALTER_ERR_ERASED;
    }
    if (slot->len > cap) {
        return HALTER_ERR_LENGTH;
    }
    memcpy(buf, slot->value, slot->len);
    *len = slot->len;
    return HALTER_OK;
}

static halter_status_t apply(halter_kv_sim_t *s, uint16_t key, const uint8_t *data, size_t len)
{
    kv_slot_t *slot = find(s, key);
    for (unsigned i = 0; slot == NULL && i < KV_SLOTS; i++) {
        if (!s->slots[i].used) {
            slot = &s->slots[i];
        }
    }
    if (slot == NULL) {
        return HALTER_ERR_LENGTH; /* store full */
    }
    slot->used = true;
    slot->key = key;
    slot->len = (uint16_t)len;
    memcpy(slot->value, data, len);
    return HALTER_OK;
}

static halter_status_t kv_write(void *ctx, uint16_t key, const uint8_t *data, size_t len)
{
    halter_kv_sim_t *s = ctx;
    if (s->powered_off) {
        return HALTER_ERR_STATE;
    }
    if (data == NULL || len > HALTER_KV_MAX_VALUE) {
        return HALTER_ERR_ARG;
    }
    s->writes++;
    if (s->cut_armed) {
        if (s->cut_countdown == 0u) {
            s->cut_armed = false;
            s->powered_off = true;
            if (s->cut_applied) {
                (void)apply(s, key, data, len);
            }
            return HALTER_ERR_UNCERTAIN;
        }
        s->cut_countdown--;
    }
    return apply(s, key, data, len);
}

static const halter_kv_ops_t k_kv_ops = {.read = kv_read, .write = kv_write};

halter_kv_sim_t *halter_kv_sim_create(void)
{
    return calloc(1, sizeof(halter_kv_sim_t));
}

void halter_kv_sim_destroy(halter_kv_sim_t *sim)
{
    free(sim);
}

halter_kv_t halter_kv_sim_store(halter_kv_sim_t *sim)
{
    halter_kv_t kv = {.ops = &k_kv_ops, .ctx = sim};
    return kv;
}

void halter_kv_sim_power_cut_after(halter_kv_sim_t *sim, uint32_t n, bool applied)
{
    sim->cut_armed = true;
    sim->cut_countdown = n;
    sim->cut_applied = applied;
}

void halter_kv_sim_power_on(halter_kv_sim_t *sim)
{
    sim->powered_off = false;
    sim->cut_armed = false;
}

void halter_kv_sim_wipe(halter_kv_sim_t *sim)
{
    memset(sim->slots, 0, sizeof(sim->slots));
}

uint32_t halter_kv_sim_write_count(const halter_kv_sim_t *sim)
{
    return sim->writes;
}
