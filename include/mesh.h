/**
 * @file mesh.h
 * @brief hardware agnostic flooding mesh: header, dedup, TTL, listen-before-talk & forwarding
 *
 * The core knows nothing about radios. U give it 3 callbacks (send a frame, wait x ms, is the channel busy)
 * & it does the rest: every node repeats what it hears, a small cache of already seen headers stops the loops,
 * TTL stops the rest & a random backoff / jitter keeps neighbours from talking at the same moment.
 *
 * Wire format of a frame (little-endian, packed), the payload is whatever u want:
 *
 *   | src (2B) | dst (2B) | seq (2B) | ttl (1B) | msg_id (1B) | payload ... |
 *
 * No ACKs, no routing tables, no retransmissions. 1 mesh_t = 1 radio, NOT thread safe -> one task per mesh.
 */
#ifndef MESH_H
#define MESH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// build time tuning, override w/ -D on the compiler command line
#ifndef MESH_MAX_FRAME
#  define MESH_MAX_FRAME         240U // header + payload, set it 2 the max packet of your radio (SX127x 255, Waveshare dongle 240)
#endif
#ifndef MESH_CACHE_SIZE
#  define MESH_CACHE_SIZE        64U  // how many recent headers we remember 4 dedup, 8 B each
#endif
#ifndef MESH_DEFAULT_TTL
#  define MESH_DEFAULT_TTL       5U   // max hops of our own msgs, big TTL only clogs the band
#endif
#ifndef MESH_LBT_TRIES
#  define MESH_LBT_TRIES         4U   // channel checks b4 we send anyway
#endif
#ifndef MESH_BACKOFF_MIN_MS
#  define MESH_BACKOFF_MIN_MS    20U  // random backoff when the channel is busy, x try number
#endif
#ifndef MESH_BACKOFF_MAX_MS
#  define MESH_BACKOFF_MAX_MS    200U
#endif
#ifndef MESH_FWD_JITTER_MAX_MS
#  define MESH_FWD_JITTER_MAX_MS 100U // random delay b4 forwarding, so neighbours dont all rebroadcast at once
#endif

// debug log hook, empty by default, define it b4 including mesh.h as a printf like macro
#ifndef MESH_LOG
#  define MESH_LOG(...) ((void)0)
#endif

// dst of a msg 4 everybody, delivered 2 the app of every node that hears it & forwarded further
#define MESH_ADDR_BROADCAST 0xFFFFU

typedef uint16_t node_id_t;
typedef uint8_t ttl_t;
typedef uint16_t seq_t;

/** @brief mesh header, first bytes of every frame */
typedef struct __attribute__((packed)) {
    node_id_t src;  // who sent it first
    node_id_t dst;  // node id or MESH_ADDR_BROADCAST
    seq_t seq;      // counter of the sender, together w/ src it identifies the msg
    ttl_t ttl;      // hops left
    uint8_t msg_id; // app defined msg type, the mesh doesnt care
} mesh_header_t;

/** @brief mesh msg w/ a payload of any type */
typedef struct __attribute__((packed)) {
    mesh_header_t header;
    uint8_t payload[];
} mesh_msg_t;

/** @brief status codes of the mesh ops */
typedef enum {
    MESH_OK = 0,     // sent
    MESH_DELIVERED,  // receive: msg was 4 us & the rx callback got it (a broadcast is also forwarded)
    MESH_FORWARDED,  // receive: msg was 4 somebody else & we passed it on
    MESH_SKIP,       // receive: nothing 2 do (own msg, duplicate, too short, ttl ended)
    MESH_ERR_ARG,    // NULL or a bad config
    MESH_ERR_SIZE,   // payload doesnt fit in MESH_MAX_FRAME
    MESH_ERR_TX,     // the radio refused or the channel check failed
    MESH_ERR_RX,     // the radio failed while receiving (only the adapters return it)
} mesh_status_t;

/** @brief what the channel check says */
typedef enum {
    MESH_CHANNEL_FREE = 0,
    MESH_CHANNEL_BUSY,  // somebody talks, also use it when u cant tell
    MESH_CHANNEL_ERROR, // the radio is dead, no point in trying
} mesh_channel_t;

/**
 * @brief sends one ready frame over the radio
 * @param ctx user pointer from mesh_config_t
 * @param frame header + payload
 * @param len frame size
 * @return true if the radio sent it
 */
typedef bool (*mesh_tx_fn)(void *ctx, const uint8_t *frame, size_t len);

/**
 * @brief waits x ms, under an RTOS it should yield the CPU
 * @param ctx user pointer from mesh_config_t
 * @param ms delay in ms
 */
typedef void (*mesh_delay_fn)(void *ctx, uint32_t ms);

/**
 * @brief listens if somebody transmits right now (e.g. LoRa CAD)
 * @param ctx user pointer from mesh_config_t
 * @return see mesh_channel_t
 */
typedef mesh_channel_t (*mesh_channel_fn)(void *ctx);

/**
 * @brief called when a msg 4 this node arrives
 * @param ctx rx_ctx from mesh_config_t
 * @param header header of the msg, a copy so u can keep it
 * @param payload points into the rx buffer, copy it if u need it later
 * @param len payload size
 */
typedef void (*mesh_rx_fn)(void *ctx, const mesh_header_t *header, const uint8_t *payload, size_t len);

/** @brief everything the mesh needs from the outside */
typedef struct {
    node_id_t own_id;         // unique in the network, not MESH_ADDR_BROADCAST
    void *ctx;                // passed 2 tx, delay_ms & channel
    mesh_tx_fn tx;            // required
    mesh_delay_fn delay_ms;   // required
    mesh_channel_fn channel;  // optional, NULL = no listen-before-talk
    mesh_rx_fn on_rx;         // optional, NULL = msgs 4 us r dropped (still forwarded)
    void *rx_ctx;             // passed 2 on_rx
} mesh_config_t;

/** @brief state of 1 mesh node, init it w/ mesh_init() & dont touch the fields */
typedef struct {
    mesh_config_t cfg;
    seq_t seq;                                 // next seq of our own msgs
    uint32_t rng;                              // xorshift32 state
    mesh_header_t cache[MESH_CACHE_SIZE];      // ring of recently seen headers
    uint16_t cache_count;                      // filled slots, so empty ones never match anything
    uint16_t cache_next;                       // slot the next header goes 2
    uint8_t frame[MESH_MAX_FRAME];             // tx buffer, also holds the frame we forward
} mesh_t;

/**
 * @brief inits a mesh node
 * @param mesh node state
 * @param cfg config, copied
 * @param seed must differ on every boot (esp_random() or UID ^ tick), otherwise seq restarts from the same value
 * & others drop our msgs as duplicates until their cache rolls over
 * @return MESH_OK or MESH_ERR_ARG
 */
mesh_status_t mesh_init(mesh_t *mesh, const mesh_config_t *cfg, uint32_t seed);

/**
 * @brief sends a NEW msg from this node
 * @param mesh node state
 * @param dst node id or MESH_ADDR_BROADCAST
 * @param msg_id app defined msg type
 * @param payload data, copied, can be NULL if len == 0
 * @param len payload size
 * @return MESH_OK, MESH_ERR_SIZE, MESH_ERR_TX or MESH_ERR_ARG
 * @note blocks while the channel is busy (max MESH_LBT_TRIES backoffs) & while the radio transmits
 */
mesh_status_t mesh_send(mesh_t *mesh, node_id_t dst, uint8_t msg_id, const void *payload, size_t len);

/**
 * @brief handles a frame 4m the radio: skips own & duplicates, delivers msgs 4 us, forwards the rest till TTL ends
 * @param mesh node state
 * @param frame header + payload as received
 * @param len frame size
 * @return MESH_DELIVERED, MESH_FORWARDED, MESH_SKIP, MESH_ERR_TX or MESH_ERR_ARG
 * @note the frame is never modified, we forward a copy
 */
mesh_status_t mesh_receive(mesh_t *mesh, const void *frame, size_t len);

#ifdef __cplusplus
}
#endif

#endif // MESH_H
