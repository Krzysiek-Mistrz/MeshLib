/**
 * @file portalora_glue.c
 * @brief mesh <-> PortaLoRa glue, see portalora_glue.h
 */
#include "portalora_glue.h"

#include "LoRa_waveshare.h"

/**
 * @brief mesh_tx_fn on top of PortaLoRa
 * @param ctx lora_t pointer
 * @param frame mesh frame
 * @param len frame size, max LORA_WAVESHARE_MAX_PAYLOAD
 * @return true if the radio sent it
 */
static bool lora_tx(void *ctx, const uint8_t *frame, size_t len)
{
    return lora_waveshare_send((lora_t *)ctx, frame, len) == LORA_OK;
}

/**
 * @brief mesh_delay_fn on top of PortaLoRa, uses the delay of the port so an RTOS port yields the CPU
 * @param ctx lora_t pointer
 * @param ms delay in ms
 */
static void lora_delay(void *ctx, uint32_t ms)
{
    lora_t *lora = (lora_t *)ctx;
    lora->port.delay_ms(lora->port.ctx, ms);
}

/**
 * @brief mesh_channel_fn on top of PortaLoRa (CAD)
 * @param ctx lora_t pointer
 * @return free, busy or error
 */
static mesh_channel_t lora_channel(void *ctx)
{
    bool busy = false;
    lora_status_t status = lora_channel_busy((lora_t *)ctx, &busy);

    if (status == LORA_OK) {
        return busy ? MESH_CHANNEL_BUSY : MESH_CHANNEL_FREE;
    }
    if (status == LORA_ERR_TIMEOUT) {
        return MESH_CHANNEL_BUSY; // CAD didnt finish, we cant tell so we play safe & back off
    }

    return MESH_CHANNEL_ERROR; // SPI is dead
}

void portalora_glue_config(mesh_config_t *cfg, lora_t *lora, node_id_t own_id)
{
    if (cfg == NULL) {
        return;
    }

    cfg->own_id   = own_id;
    cfg->ctx      = lora;
    cfg->tx       = lora_tx;
    cfg->delay_ms = lora_delay;
    cfg->channel  = lora_channel;
}

mesh_status_t portalora_glue_poll(mesh_t *mesh, lora_t *lora, uint32_t timeout_ms)
{
    static lora_packet_t packet; // ~260 B, too much 4 a small stack, so one poll at a time (one task per radio)

    if (mesh == NULL || lora == NULL) {
        return MESH_ERR_ARG;
    }

    lora_status_t status = lora_receive(lora, &packet, timeout_ms);

    if (status == LORA_ERR_TIMEOUT) {
        return MESH_SKIP; // nothing came, totally normal
    }
    if (status != LORA_OK) {
        return MESH_ERR_RX;
    }

    const uint8_t *frame = NULL;
    size_t len = 0;

    // not from the dongle format = not ours
    if (!lora_waveshare_parse(&packet, &frame, &len)) {
        return MESH_SKIP;
    }

    return mesh_receive(mesh, frame, len);
}
