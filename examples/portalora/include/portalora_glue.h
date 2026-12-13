/**
 * @file portalora_glue.h
 * @brief EXAMPLE glue between MeshLib & PortaLoRa (SX127x), sends through the Waveshare frame format
 *
 * Every frame goes out as 00 00 00 11 + mesh frame (see LoRa_waveshare.h), so the Waveshare USB dongle on the
 * PC hears the whole mesh & the nodes hear each other the same way. Channel check = LoRa CAD.
 *
 * This is only an example, it is NOT a part of the lib (MeshLib itself knows no radio). Copy it into your
 * project & change it 2 whatever radio u have, the mesh needs just 4 functions (see mesh_config_t in mesh.h).
 */
#ifndef PORTALORA_GLUE_H
#define PORTALORA_GLUE_H

#include "LoRa.h"
#include "mesh.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief fills the radio part of a mesh config (tx, delay_ms, channel & ctx)
 * @param cfg config 2 fill, set on_rx & rx_ctx yourself after this call
 * @param lora initialised radio, must stay valid as long as the mesh lives
 * @param own_id unique id of this node
 */
void portalora_glue_config(mesh_config_t *cfg, lora_t *lora, node_id_t own_id);

/**
 * @brief polls the radio once & hands a received frame 2 the mesh (rx callback, forwarding etc. happen inside)
 * @param mesh node state, inited w/ a config 4m portalora_glue_config()
 * @param lora the same radio
 * @param timeout_ms how long we wait 4 a packet, it blocks the radio task so keep it short (~20 ms), 0 = dont wait
 * @return what mesh_receive() says, MESH_SKIP if nothing came or it wasnt a Waveshare frame, MESH_ERR_RX if the
 * radio failed (SPI, CRC error) -> call it in the radio loop, one task per radio
 */
mesh_status_t portalora_glue_poll(mesh_t *mesh, lora_t *lora, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif // PORTALORA_GLUE_H
