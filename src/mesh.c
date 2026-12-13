/**
 * @file mesh.c
 * @brief flooding mesh core, see mesh.h
 */
#include "mesh.h"

#include <stddef.h>
#include <string.h>

// _Static_asserts re compile-time checks, they dont generate code...
_Static_assert(sizeof(mesh_header_t) == 8, "mesh header must be 8 B, its the wire format");
_Static_assert(MESH_MAX_FRAME > sizeof(mesh_header_t) && MESH_MAX_FRAME <= 255, "MESH_MAX_FRAME out of range");
_Static_assert(MESH_CACHE_SIZE > 0 && MESH_CACHE_SIZE <= 65535, "MESH_CACHE_SIZE out of range");
_Static_assert(MESH_BACKOFF_MIN_MS <= MESH_BACKOFF_MAX_MS, "backoff min is bigger than max");

/**
 * @brief xorshift32, good enough 4 backoff
 * @param mesh node state
 * @return next random number
 */
static uint32_t mesh_random(mesh_t *mesh)
{
    mesh->rng ^= mesh->rng << 13;
    mesh->rng ^= mesh->rng >> 17;
    mesh->rng ^= mesh->rng << 5;

    return mesh->rng;
}

/**
 * @brief random value in [min, max]
 * @param mesh node state
 * @param min lower bound
 * @param max upper bound
 * @return random value
 */
static uint32_t mesh_random_range(mesh_t *mesh, uint32_t min, uint32_t max)
{
    return min + mesh_random(mesh) % (max - min + 1U);
}

/**
 * @brief checks if we already saw this msg
 * @param mesh node state
 * @param h header of the msg
 * @return true if src, seq & dst r in the cache
 */
static bool cache_has(const mesh_t *mesh, const mesh_header_t *h)
{
    // src, seq & dst r unique enough 4 our check
    for (uint16_t i = 0; i < mesh->cache_count; i++) {
        if (mesh->cache[i].src == h->src && mesh->cache[i].seq == h->seq && mesh->cache[i].dst == h->dst) {
            return true;
        }
    }

    return false;
}

/**
 * @brief remembers a header, the oldest one gets overwritten when the cache is full
 * @param mesh node state
 * @param h header 2 remember
 */
static void cache_add(mesh_t *mesh, const mesh_header_t *h)
{
    mesh->cache[mesh->cache_next] = *h;
    mesh->cache_next = (uint16_t)((mesh->cache_next + 1U) % MESH_CACHE_SIZE);

    if (mesh->cache_count < MESH_CACHE_SIZE) {
        mesh->cache_count++;
    }
}

/**
 * @brief listen-before-talk, then send whatever is in mesh->frame
 * @param mesh node state
 * @param len frame size
 * @return MESH_OK or MESH_ERR_TX
 * @note after MESH_LBT_TRIES we send anyway, better a collision than a dropped alarm
 */
static mesh_status_t transmit(mesh_t *mesh, size_t len)
{
    // check if cfgured
    if (mesh->cfg.channel != NULL) {
        for (unsigned i = 0; i < MESH_LBT_TRIES; i++) {
            mesh_channel_t state = mesh->cfg.channel(mesh->cfg.ctx);

            if (state == MESH_CHANNEL_ERROR) {
                return MESH_ERR_TX; // radio is dead
            }
            if (state == MESH_CHANNEL_FREE) {
                break;
            }

            uint32_t backoff_ms = mesh_random_range(mesh, MESH_BACKOFF_MIN_MS, MESH_BACKOFF_MAX_MS) * (i + 1U);
            MESH_LOG("mesh: channel busy, try %u/%u, backoff %lu ms\n", i + 1U, (unsigned)MESH_LBT_TRIES,
                     (unsigned long)backoff_ms);
            mesh->cfg.delay_ms(mesh->cfg.ctx, backoff_ms);
        }
    }

    // send the frame, the radio may still fail, we cant do much about it
    return mesh->cfg.tx(mesh->cfg.ctx, mesh->frame, len) ? MESH_OK : MESH_ERR_TX;
}

mesh_status_t mesh_init(mesh_t *mesh, const mesh_config_t *cfg, uint32_t seed)
{
    if (mesh == NULL || cfg == NULL || cfg->tx == NULL || cfg->delay_ms == NULL
        || cfg->own_id == MESH_ADDR_BROADCAST) {
        return MESH_ERR_ARG;
    }

    memset(mesh, 0, sizeof(*mesh));
    mesh->cfg = *cfg;
    mesh->rng = (seed ^ ((uint32_t)cfg->own_id * 2654435761UL)) | 1U; // 0 would stick xorshift
    mesh->seq = (seq_t)mesh_random(mesh); // random start, see the note of mesh_init() in mesh.h

    return MESH_OK;
}

mesh_status_t mesh_send(mesh_t *mesh, node_id_t dst, uint8_t msg_id, const void *payload, size_t len)
{
    if (mesh == NULL || (payload == NULL && len > 0)) {
        return MESH_ERR_ARG;
    }
    if (len > MESH_MAX_FRAME - sizeof(mesh_header_t)) {
        return MESH_ERR_SIZE;
    }

    mesh_header_t h = {
        .src    = mesh->cfg.own_id,
        .dst    = dst,
        .seq    = mesh->seq++,
        .ttl    = MESH_DEFAULT_TTL,
        .msg_id = msg_id,
    };
    // memcpy, the frame buffer has no alignment promise
    memcpy(mesh->frame, &h, sizeof(h));

    if (len > 0) {
        // we cpy paylaod into frame buff
        memcpy(mesh->frame + sizeof(h), payload, len);
    }

    // n now we just send the shit
    return transmit(mesh, sizeof(h) + len);
}

mesh_status_t mesh_receive(mesh_t *mesh, const void *frame, size_t len)
{
    if (mesh == NULL || frame == NULL) {
        return MESH_ERR_ARG;
    }
    if (len < sizeof(mesh_header_t) || len > MESH_MAX_FRAME) {
        return MESH_SKIP;
    }

    mesh_header_t h;
    // cpy frame into buf
    memcpy(&h, frame, sizeof(h));

    if (h.src == mesh->cfg.own_id || cache_has(mesh, &h)) {
        return MESH_SKIP;
    }

    cache_add(mesh, &h);
    const uint8_t *payload = (const uint8_t *)frame + sizeof(h);
    size_t payload_len = len - sizeof(h);
    bool for_us = (h.dst == mesh->cfg.own_id);
    bool delivered = false;

    // a msg 4 everybody goes 2 our app too, but we still pass it on
    // essentialy if we r the dst or its a broadcast, we deliver it, otherwise we just forward it
    if ((for_us || h.dst == MESH_ADDR_BROADCAST) && mesh->cfg.on_rx != NULL) {
        // we receive msg 4 us & call callback
        mesh->cfg.on_rx(mesh->cfg.rx_ctx, &h, payload, payload_len);
        delivered = true;
    }
    if (for_us) {
        return MESH_DELIVERED; // we r the end of the road, nothing 2 forward
    }
    if (h.ttl <= 1) {
        return delivered ? MESH_DELIVERED : MESH_SKIP;
    }

    // forward a copy w/ one hop less, src, dst & seq stay, otherwise every hop would look like a new msg
    // & the flood would never end
    memcpy(mesh->frame, frame, len);
    mesh->frame[offsetof(mesh_header_t, ttl)] = (uint8_t)(h.ttl - 1U);
    mesh->cfg.delay_ms(mesh->cfg.ctx, mesh_random_range(mesh, 1U, MESH_FWD_JITTER_MAX_MS));
    // we transmit the frame after a random delay, so neighbours dont all rebroadcast at once i mean we forward msg
    mesh_status_t status = transmit(mesh, len);

    MESH_LOG("mesh: fwd src=0x%04X dst=0x%04X seq=%u ttl=%u %s\n", (unsigned)h.src, (unsigned)h.dst,
             (unsigned)h.seq, (unsigned)(h.ttl - 1U), status == MESH_OK ? "ok" : "FAIL");

    if (status != MESH_OK) {
        return MESH_ERR_TX;
    }

    return delivered ? MESH_DELIVERED : MESH_FORWARDED;
}
