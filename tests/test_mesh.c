// host tests of the mesh core: a tiny simulated network, no radio needed
// build & run: tests/run.sh

#include <stdio.h>
#include <string.h>
#include "mesh.h"

#define MAX_NODES   4
#define INBOX_SIZE  32

typedef struct {
    uint8_t data[MESH_MAX_FRAME];
    size_t len;
} sim_frame_t;

typedef struct {
    mesh_t mesh;
    sim_frame_t inbox[INBOX_SIZE];
    int inbox_count;
    int delivered;            // how many times the rx callback fired
    node_id_t last_src;
    uint8_t last_msg_id;
    uint8_t last_payload[16];
    size_t last_len;
    int sent;                 // frames this node put on the air
    int busy_left;            // channel reports busy this many times
    int channel_checks;
    int delays;
    bool radio_dead;
} sim_node_t;

static sim_node_t nodes[MAX_NODES];
static bool link_up[MAX_NODES][MAX_NODES]; // link_up[a][b] = b hears a
static int failures;

#define CHECK(cond) do { if (!(cond)) { printf("  FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static bool sim_tx(void *ctx, const uint8_t *frame, size_t len)
{
    sim_node_t *self = ctx;

    if (self->radio_dead) {
        return false;
    }
    self->sent++;

    for (int i = 0; i < MAX_NODES; i++) {
        if (link_up[self - nodes][i] && nodes[i].inbox_count < INBOX_SIZE) {
            memcpy(nodes[i].inbox[nodes[i].inbox_count].data, frame, len);
            nodes[i].inbox[nodes[i].inbox_count].len = len;
            nodes[i].inbox_count++;
        }
    }

    return true;
}

static void sim_delay(void *ctx, uint32_t ms)
{
    (void)ms;
    ((sim_node_t *)ctx)->delays++;
}

static mesh_channel_t sim_channel(void *ctx)
{
    sim_node_t *self = ctx;
    self->channel_checks++;

    if (self->radio_dead) {
        return MESH_CHANNEL_ERROR;
    }
    if (self->busy_left > 0) {
        self->busy_left--;

        return MESH_CHANNEL_BUSY;
    }

    return MESH_CHANNEL_FREE;
}

static void sim_on_rx(void *ctx, const mesh_header_t *h, const uint8_t *payload, size_t len)
{
    sim_node_t *self = ctx;
    self->delivered++;
    self->last_src = h->src;
    self->last_msg_id = h->msg_id;
    self->last_len = len;
    memcpy(self->last_payload, payload, len < sizeof(self->last_payload) ? len : sizeof(self->last_payload));
}

static void setup(int count, bool with_channel)
{
    memset(nodes, 0, sizeof(nodes));
    memset(link_up, 0, sizeof(link_up));

    for (int i = 0; i < count; i++) {
        mesh_config_t cfg = {
            .own_id   = (node_id_t)(i + 1),
            .ctx      = &nodes[i],
            .tx       = sim_tx,
            .delay_ms = sim_delay,
            .channel  = with_channel ? sim_channel : NULL,
            .on_rx    = sim_on_rx,
            .rx_ctx   = &nodes[i],
        };
        CHECK(mesh_init(&nodes[i].mesh, &cfg, 1234U + (uint32_t)i) == MESH_OK);
    }
}

static void connect(int a, int b)
{
    link_up[a][b] = true;
    link_up[b][a] = true;
}

// delivers every pending frame until the network is quiet
static int run_network(void)
{
    int rounds = 0;

    for (bool busy = true; busy && rounds < 100; rounds++) {
        busy = false;

        for (int i = 0; i < MAX_NODES; i++) {
            while (nodes[i].inbox_count > 0) {
                sim_frame_t f = nodes[i].inbox[0];
                memmove(&nodes[i].inbox[0], &nodes[i].inbox[1], (size_t)(nodes[i].inbox_count - 1) * sizeof(f));
                nodes[i].inbox_count--;
                mesh_receive(&nodes[i].mesh, f.data, f.len);
                busy = true;
            }
        }
    }

    return rounds;
}

static void test_two_hops(void)
{
    printf("two hops: A(1) - B(2) - C(3)\n");
    setup(3, true);
    connect(0, 1);
    connect(1, 2);

    CHECK(mesh_send(&nodes[0].mesh, 3, 7, "hi", 2) == MESH_OK);
    run_network();

    CHECK(nodes[2].delivered == 1);
    CHECK(nodes[2].last_src == 1);
    CHECK(nodes[2].last_msg_id == 7);
    CHECK(nodes[2].last_len == 2 && memcmp(nodes[2].last_payload, "hi", 2) == 0);
    CHECK(nodes[1].delivered == 0); // B only relays
    CHECK(nodes[1].sent == 1);      // B forwarded exactly once
    CHECK(nodes[2].sent == 0);      // dst doesnt forward
    CHECK(nodes[0].delivered == 0); // A never gets its own msg back
}

static void test_triangle_no_loop(void)
{
    printf("triangle: every node hears every node, no endless loop\n");
    setup(3, true);
    connect(0, 1);
    connect(1, 2);
    connect(0, 2);

    CHECK(mesh_send(&nodes[0].mesh, 3, 1, "x", 1) == MESH_OK);
    int rounds = run_network();

    CHECK(rounds < 100);
    CHECK(nodes[2].delivered == 1); // dedup, C heard it from A & from B but delivers once
    CHECK(nodes[0].sent == 1);
    CHECK(nodes[1].sent == 1);      // B forwards once, then its own copy comes back & is ignored
}

static void test_ttl_ends(void)
{
    printf("ttl: a chain longer than the TTL doesnt reach the end\n");
    setup(4, false);
    connect(0, 1);
    connect(1, 2);
    connect(2, 3);

    // MESH_DEFAULT_TTL = 5 survives 3 hops, so we shorten the budget by sending a frame w/ ttl 2 by hand
    mesh_header_t h = { .src = 1, .dst = 4, .seq = 9, .ttl = 2, .msg_id = 0 };
    uint8_t frame[sizeof(h) + 1];
    memcpy(frame, &h, sizeof(h));
    frame[sizeof(h)] = 0x55;
    CHECK(sim_tx(&nodes[0], frame, sizeof(frame)));
    run_network();

    CHECK(nodes[1].sent == 1);      // ttl 2 -> forwarded w/ ttl 1
    CHECK(nodes[2].sent == 0);      // ttl 1 -> dies here
    CHECK(nodes[3].delivered == 0);
}

static void test_ttl_decrements_on_the_wire(void)
{
    printf("ttl: forwarded frame has one hop less, the rest is untouched\n");
    setup(2, false);
    connect(0, 1);

    mesh_header_t h = { .src = 9, .dst = 5, .seq = 77, .ttl = 4, .msg_id = 3 };
    uint8_t frame[sizeof(h) + 3] = {0};
    memcpy(frame, &h, sizeof(h));
    memcpy(frame + sizeof(h), "abc", 3);

    CHECK(mesh_receive(&nodes[0].mesh, frame, sizeof(frame)) == MESH_FORWARDED);
    CHECK(nodes[1].inbox_count == 1);

    mesh_header_t out;
    memcpy(&out, nodes[1].inbox[0].data, sizeof(out));
    CHECK(out.src == 9 && out.dst == 5 && out.seq == 77 && out.msg_id == 3);
    CHECK(out.ttl == 3);
    CHECK(memcmp(nodes[1].inbox[0].data + sizeof(out), "abc", 3) == 0);
    CHECK(frame[offsetof(mesh_header_t, ttl)] == 4); // we never touch the callers buffer
}

static void test_broadcast(void)
{
    printf("broadcast: delivered everywhere & still forwarded\n");
    setup(3, false);
    connect(0, 1);
    connect(1, 2);

    CHECK(mesh_send(&nodes[0].mesh, MESH_ADDR_BROADCAST, 2, "b", 1) == MESH_OK);
    run_network();

    CHECK(nodes[1].delivered == 1);
    CHECK(nodes[2].delivered == 1);
    CHECK(nodes[1].sent == 1);
}

static void test_own_and_duplicates(void)
{
    printf("own msgs & duplicates are skipped\n");
    setup(1, false);

    mesh_header_t h = { .src = 1, .dst = 1, .seq = 5, .ttl = 3, .msg_id = 0 };
    CHECK(mesh_receive(&nodes[0].mesh, &h, sizeof(h)) == MESH_SKIP); // from ourselves

    h.src = 2;
    CHECK(mesh_receive(&nodes[0].mesh, &h, sizeof(h)) == MESH_DELIVERED);
    CHECK(mesh_receive(&nodes[0].mesh, &h, sizeof(h)) == MESH_SKIP); // the same msg again
    h.seq = 6;
    CHECK(mesh_receive(&nodes[0].mesh, &h, sizeof(h)) == MESH_DELIVERED); // new seq
    CHECK(nodes[0].delivered == 2);
}

static void test_cache_rolls_over(void)
{
    printf("cache: the oldest header is forgotten after MESH_CACHE_SIZE msgs\n");
    setup(1, false);

    mesh_header_t h = { .src = 2, .dst = 1, .seq = 0, .ttl = 3, .msg_id = 0 };

    for (unsigned i = 0; i <= MESH_CACHE_SIZE; i++) { // CACHE_SIZE + 1 different msgs
        h.seq = (seq_t)i;
        CHECK(mesh_receive(&nodes[0].mesh, &h, sizeof(h)) == MESH_DELIVERED);
    }

    h.seq = (seq_t)MESH_CACHE_SIZE;
    CHECK(mesh_receive(&nodes[0].mesh, &h, sizeof(h)) == MESH_SKIP);      // still remembered
    h.seq = 0;
    CHECK(mesh_receive(&nodes[0].mesh, &h, sizeof(h)) == MESH_DELIVERED); // overwritten, so its new again
}

static void test_empty_cache_matches_nothing(void)
{
    printf("an all zero header isnt a duplicate on a fresh node\n");
    setup(1, false);

    mesh_header_t h = { .src = 0, .dst = 0, .seq = 0, .ttl = 3, .msg_id = 0 };
    uint8_t frame[sizeof(h) + 1] = {0};
    memcpy(frame, &h, sizeof(h));

    CHECK(mesh_receive(&nodes[0].mesh, frame, sizeof(frame)) != MESH_SKIP);
}

static void test_listen_before_talk(void)
{
    printf("listen-before-talk: backs off while busy, sends anyway after MESH_LBT_TRIES\n");
    setup(2, true);
    connect(0, 1);

    nodes[0].busy_left = 2;
    CHECK(mesh_send(&nodes[0].mesh, 2, 0, "a", 1) == MESH_OK);
    CHECK(nodes[0].channel_checks == 3); // busy, busy, free
    CHECK(nodes[0].delays == 2);
    CHECK(nodes[0].sent == 1);

    nodes[0].channel_checks = 0;
    nodes[0].delays = 0;
    nodes[0].busy_left = 1000; // never free
    CHECK(mesh_send(&nodes[0].mesh, 2, 0, "b", 1) == MESH_OK);
    CHECK(nodes[0].channel_checks == (int)MESH_LBT_TRIES);
    CHECK(nodes[0].sent == 2); // we sent anyway
}

static void test_errors(void)
{
    printf("errors: bad args, too big payload, dead radio\n");
    setup(2, true);
    connect(0, 1);

    mesh_config_t good = nodes[0].mesh.cfg;
    mesh_t m;
    CHECK(mesh_init(NULL, &good, 1) == MESH_ERR_ARG);
    CHECK(mesh_init(&m, NULL, 1) == MESH_ERR_ARG);
    mesh_config_t bad = good;
    bad.tx = NULL;
    CHECK(mesh_init(&m, &bad, 1) == MESH_ERR_ARG);
    bad = good;
    bad.delay_ms = NULL;
    CHECK(mesh_init(&m, &bad, 1) == MESH_ERR_ARG);
    bad = good;
    bad.own_id = MESH_ADDR_BROADCAST;
    CHECK(mesh_init(&m, &bad, 1) == MESH_ERR_ARG);

    uint8_t big[MESH_MAX_FRAME] = {0};
    CHECK(mesh_send(&nodes[0].mesh, 2, 0, big, MESH_MAX_FRAME - sizeof(mesh_header_t) + 1) == MESH_ERR_SIZE);
    CHECK(mesh_send(&nodes[0].mesh, 2, 0, big, MESH_MAX_FRAME - sizeof(mesh_header_t)) == MESH_OK); // exactly fits
    CHECK(mesh_send(&nodes[0].mesh, 2, 0, NULL, 1) == MESH_ERR_ARG);
    CHECK(mesh_send(&nodes[0].mesh, 2, 0, NULL, 0) == MESH_OK); // header only msg
    CHECK(mesh_send(NULL, 2, 0, NULL, 0) == MESH_ERR_ARG);
    CHECK(mesh_receive(NULL, big, 8) == MESH_ERR_ARG);
    CHECK(mesh_receive(&nodes[0].mesh, big, 3) == MESH_SKIP); // shorter than a header

    nodes[0].radio_dead = true;
    CHECK(mesh_send(&nodes[0].mesh, 2, 0, "x", 1) == MESH_ERR_TX);
    nodes[0].radio_dead = false;
    nodes[0].mesh.cfg.channel = NULL; // no LBT, so the failure comes from tx itself
    nodes[0].radio_dead = true;
    CHECK(mesh_send(&nodes[0].mesh, 2, 0, "x", 1) == MESH_ERR_TX);
}

static void test_seq_increments(void)
{
    printf("seq: every new msg gets the next number\n");
    setup(2, false);
    connect(0, 1);

    CHECK(mesh_send(&nodes[0].mesh, 2, 0, "a", 1) == MESH_OK);
    CHECK(mesh_send(&nodes[0].mesh, 2, 0, "b", 1) == MESH_OK);
    CHECK(nodes[1].inbox_count == 2);

    mesh_header_t a, b;
    memcpy(&a, nodes[1].inbox[0].data, sizeof(a));
    memcpy(&b, nodes[1].inbox[1].data, sizeof(b));
    CHECK((seq_t)(a.seq + 1) == b.seq);
    CHECK(a.src == 1 && a.ttl == MESH_DEFAULT_TTL);
}

int main(void)
{
    test_two_hops();
    test_triangle_no_loop();
    test_ttl_ends();
    test_ttl_decrements_on_the_wire();
    test_broadcast();
    test_own_and_duplicates();
    test_cache_rolls_over();
    test_empty_cache_matches_nothing();
    test_listen_before_talk();
    test_errors();
    test_seq_increments();

    if (failures != 0) {
        printf("\n%d check(s) FAILED\n", failures);

        return 1;
    }

    printf("\nall mesh tests passed\n");

    return 0;
}
