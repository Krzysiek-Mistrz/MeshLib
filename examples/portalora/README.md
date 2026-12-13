# MeshLib + PortaLoRa example

MeshLib itself knows no radio, this folder shows how to give it one. Copy `include/` & `src/` into your project
!!!it is NOT built by the lib!!! & change whatever u need.

| File | What it is |
|---|---|
| `include/portalora_glue.h` | `portalora_glue_config()` & `portalora_glue_poll()` |
| `src/portalora_glue.c` | the 3 callbacks: `tx` = `lora_waveshare_send()`, `delay_ms` = the delay of the PortaLoRa port (yields under an RTOS), `channel` = `lora_channel_busy()` |

Every frame goes out as `00 00 00 11` + mesh frame, so the USB dongle on a PC hears the whole mesh
& gets the mesh frame as is ie. 8 B header + payload, parse it there.

```c
#include "portalora_glue.h"

static lora_t radio;           // lora_init() it as always, see the PortaLoRa readme
static mesh_t mesh;

void radio_task(void)
{
    mesh_config_t cfg;
    portalora_glue_config(&cfg, &radio, 0x0002);   // unique id of THIS node
    cfg.on_rx = on_rx;

    mesh_init(&mesh, &cfg, esp_random());

    for (;;) {
        portalora_glue_poll(&mesh, &radio, 20);    // receives, delivers & forwards
        // ... mesh_send() when u have something
    }
}
```

The firmware needs the PortaLoRa `LoRa/` dir in its include paths (`LoRa.h`), see the PortaLoRa readme.
`portalora_glue_poll()` uses one static packet buffer ~260 B, so one poll at a time.
