# MeshLib = hardware-agnostic flooding mesh 4 diff radios

![Version](https://img.shields.io/github/v/tag/Krzysiek-Mistrz/MeshLib) [![CI](https://github.com/Krzysiek-Mistrz/MeshLib/actions/workflows/ci.yml/badge.svg)](https://github.com/Krzysiek-Mistrz/MeshLib/actions/workflows/ci.yml) ![License](https://img.shields.io/badge/license-Modified%20MIT-blue) ![C11](https://img.shields.io/badge/C-11-informational)

Tiny C mesh, it knows nothing about ur radio. U give it 3 callbacks -> send a frame, wait x ms, is the channel
busy & it handles the rest: header, dedup, TTL, listen-before-talk & forwarding. It works with any radio that can
send & receive few bytes i mean LoRa, FSK, nRF24, ... on any MCU, the lib has no deps. An example of the
callbacks on top of [PortaLoRa](https://github.com/Krzysiek-Mistrz/PortaLoRa) (4 SX127x) is in [`examples/portalora/`](examples/portalora).
Lib was born 4 forest fire detection hackathon project, rewritten as standalone lib.

| Folder | What it is |
|---|---|
| `include/mesh.h`, `src/mesh.c` | The lib. Pure C11, no hardware, no deps |
| `examples/portalora/` | Example callbacks 4 PortaLoRa, **not** a part of the lib, copy & adapt |
| `tests/` | Host tests w/ a simulated network, `tests/run.sh` |
| `docs/` | Architecture diagram, [architecture.puml](docs/architecture.puml) |

Test status: host tests 2 hops, loops, TTL, broadcast, dedup, listen-before-talk, errors. **The PortaLoRa example only
compiles, it was not run on hardware as a separate lib**

## Features

- flooding mesh w/ dedup cache, TTL, unicast and broadcast
- listen-before-talk w/ random backoff, jitter on forwarded frames
- 8 B header, little-endian, your payload follows
- no deps, any radio that can send & receive few bytes
- radio comes in through callbacks in `mesh_config_t`, `tx` and `delay_ms` r required

## Architecture

![architecture](docs/img/architecture.png)

Source in [docs/architecture.puml](docs/architecture.puml).

## Supported platforms and requirements

| Platform | Status |
|---|---|
| any MCU w/ a C11 compiler | the core has no hardware deps, host tests simulate a whole network |
| SX127x via PortaLoRa | `examples/portalora/` compiles, not run on hardware as a separate lib |

Requirements: a C11 compiler and a radio that can send & receive few bytes. CMake 3.16+ if u use the provided
`CMakeLists.txt`, ESP-IDF registers the lib as a component.

## Installation

```bash
git submodule add https://github.com/Krzysiek-Mistrz/MeshLib.git
```

```cmake
# STM32 or any CMake firmware
add_subdirectory(MeshLib)
target_link_libraries(firmware PRIVATE meshlib)

# ESP-IDF, before include($ENV{IDF_PATH}/tools/cmake/project.cmake)
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/MeshLib")
```

Without CMake add `src/mesh.c` and the `include/` dir to your build, thats all.

## Docs

The architecture diagram, ie. who uses who, is in [docs/architecture.puml](docs/architecture.puml), start there if u want 2 read the code.

## How it works

Flooding: every node that hears a frame repeats it, unless it already saw it, it was 4 itself or the TTL ended.

```
A ---- B ---- C        A sends 2 C:  A -> B where B isnt dst, ttl 5 -> 4, forwards -> C = delivered
```

1. **Header** 8 B, little-endian, packed in front of your payload:

   | src (2B) | dst (2B) | seq (2B) | ttl (1B) | msg_id (1B) | payload ... |
   |---|---|---|---|---|---|

   `msg_id` is yours, the mesh doesnt look at it.
2. **Dedup:** a ring cache of the last `MESH_CACHE_SIZE` headers. Already seen = dropped.
3. **TTL:** every hop takes 1, at 1 the frame dies.
4. **Delivery:** `dst == own_id` -> your `on_rx` callback, the frame isnt forwarded any further.
   `dst == MESH_ADDR_BROADCAST` (0xFFFF) -> your `on_rx` callback **and** forwarded.
5. **Listen-before-talk:** before every transmit the channel is checked. Busy = random backoff
   (`MESH_BACKOFF_MIN_MS`..`MAX`, longer w/ every try), after `MESH_LBT_TRIES` the frame goes out anyway - better a
   collision than a dropped alarm.
6. **Jitter:** a forwarded frame waits a random 1..`MESH_FWD_JITTER_MAX_MS` first, so the neighbours that heard it
   dont all rebroadcast at the same moment.

Not included: ACKs, retransmissions, routing tables, encryption. Flooding is fine 4 a handful of
nodes, with many nodes it eats the band, keep `MESH_DEFAULT_TTL` small.

## Using it

U fill the config w/ your radio functions, init the node & feed it received frames:

```c
#include "mesh.h"

static mesh_t mesh;

static bool my_tx(void *ctx, const uint8_t *frame, size_t len)  { /* send, true = ok */ }
static void my_delay(void *ctx, uint32_t ms)                    { /* osDelay(ms) */ }
static mesh_channel_t my_channel(void *ctx)                     { /* FREE / BUSY / ERROR, or leave NULL */ }

// called when a msg 4 this node || broadcast arrives
static void on_rx(void *ctx, const mesh_header_t *h, const uint8_t *payload, size_t len)
{
    // h->src, h->msg_id, payload[0..len)
}

void radio_task(void)
{
    mesh_config_t cfg = { .own_id = 3, .ctx = &radio, .tx = my_tx, .delay_ms = my_delay,
                          .channel = my_channel, .on_rx = on_rx };
    mesh_init(&mesh, &cfg, esp_random());      // the seed must differ on every boot

    for (;;) {
        if (my_radio_receive(frame, &len, 20)) {
            mesh_receive(&mesh, frame, len);   // delivers & forwards
        }

        if (time_to_send) {
            mesh_send(&mesh, MESH_ADDR_BROADCAST, MSG_MEASUREMENT, &m, sizeof(m));
        }
    }
}
```

`mesh_receive()` never modifies the frame (we forward a copy). Max frame = `MESH_MAX_FRAME` (default 240 B).
`ctx` is passed 2 `tx`, `delay_ms` & `channel`, put there whatever u need (radio handle etc.), `rx_ctx` goes 2 `on_rx`.

**One task per radio.** Neither the radio nor `mesh_t` is thread safe, other tasks hand their data 2 the radio
task through a queue.

### PortaLoRa

[`examples/portalora/`](examples/portalora) has the 3 callbacks + a poll function 4 PortaLoRa, see its [README](examples/portalora/README.md).

## Adding 2 a project

**STM32 (CMake):**

```cmake
add_subdirectory(../MeshLib ${CMAKE_BINARY_DIR}/meshlib)
target_link_libraries(${CMAKE_PROJECT_NAME} meshlib)
```

**ESP32 (ESP-IDF), in the project `CMakeLists.txt` before `include(...)`:**

```cmake
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../MeshLib")
```

It has 2 be `list(APPEND ...)`, a plain `set` breaks the build in PlatformIO. The component is named like the
folder (`MeshLib`), so use that in `REQUIRES` if u need it.

**Anything else:** compile `src/mesh.c` & add `include/` 2 the include paths.

## Tuning

All with `-D` on the compiler command line:

| Macro | Default | What |
|---|---|---|
| `MESH_MAX_FRAME` | 240 | max header + payload in bytes (8..255) |
| `MESH_CACHE_SIZE` | 64 | remembered headers 4 dedup, 8 B of RAM each. Must be bigger than the number of msgs seen in a few TTL hops |
| `MESH_DEFAULT_TTL` | 5 | hops of your own msgs |
| `MESH_LBT_TRIES` | 4 | channel checks b4 sending anyway |
| `MESH_BACKOFF_MIN_MS` / `MAX_MS` | 20 / 200 | backoff range |
| `MESH_FWD_JITTER_MAX_MS` | 100 | random delay b4 forwarding |
| `MESH_LOG(...)` | empty | printf-like debug hook |

RAM of one `mesh_t` = `MESH_MAX_FRAME` + `8 * MESH_CACHE_SIZE` + ~40 B (about 800 B w/ the defaults).

## Gotchas

- **Unique ids:** two nodes w/ the same id ignore each other's msgs. `0xFFFF` is reserved 4broadcast.
- **Seed:** pass something different on every boot `esp_random()`, or UID ^ tick on STM32. Otherwise after a reboot
  `seq` starts from the same value & the others drop your first msgs as duplicates until their cache rolls over.
- **Blocking:** `mesh_send()` & `mesh_receive()` block backoff, TX time, forwarding jitter. Under an RTOS give the lib 
  `delay_ms` that yields (`osDelay` / `vTaskDelay`).
- **Forwarding in the rx path:** `mesh_receive()` may transmit (forward), so it can take 100s of ms.

## Tests

```sh
tests/run.sh                                  # needs only a C compiler
PORTALORA=../PortaLoRa/LoRa tests/run.sh      # + compile check of the PortaLoRa example
```

```sh
cmake -S . -B build -DMESH_BUILD_TESTS=ON      # same tests through CTest
cmake --build build && ctest --test-dir build --output-on-failure
```

## Contributing

Issues & PRs welcome, see [CONTRIBUTING.md](CONTRIBUTING.md).

## License

Built w/ ❤️ using pure C. Krzychu_Mistrz @ 2026 & See [LICENSE](LICENSE).
#BigShoutout 2 **@FILIP-ISKRA** 4 helping me w/ MeshLib!