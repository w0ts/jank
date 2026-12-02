/* SPDX-License-Identifier: GPL-3.0-only */
/* Link across the legs (docs/netsplit.md, stage 2): one jank_peer is ONE Link node with an address on each leg it is on (the group's air and the computer's
 * USB network share the link-local one, the router leg has its own, jp_set_router). Nothing is relayed: a peer on any leg joins the node's session, and a
 * change made on one leg reaches the others because the node rebroadcasts its own state on every leg. Here: three fake segments (eth, group, router),
 * plain Link nodes (link.c) on them, one or two jank units on the same three segments. Times are this model's. Exit status: the number of failed checks. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "jank_core.h"
#include "jank_peer.h"

static int fails, checks;
#define CHECK(c)                                                  \
    do {                                                          \
        checks++;                                                 \
        if (!(c)) {                                               \
            printf("FAIL %s:%d: %s\n", __func__, __LINE__, #c);   \
            fails++;                                              \
        }                                                         \
    } while (0)

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static const uint8_t LINK_MAC[6] = {0x01, 0x00, 0x5E, 0x4C, 0x4E, 0x4B};
#define MCAST LK_MCAST_IP

static size_t udp(uint8_t *f, const uint8_t *dst, const uint8_t *src, uint32_t sip, uint32_t dip, uint16_t sport, uint16_t dport, const uint8_t *pl, size_t n)
{
    memcpy(f, dst, 6);
    memcpy(f + 6, src, 6);
    f[12] = 8;
    f[13] = 0;
    memset(f + 14, 0, 28);
    f[14] = 0x45;
    f[16] = (uint8_t)((28 + n) >> 8);
    f[17] = (uint8_t)(28 + n);
    f[22] = 1;
    f[23] = 17;
    wr32(f + 26, sip);
    wr32(f + 30, dip);
    f[34] = (uint8_t)(sport >> 8);
    f[35] = (uint8_t)sport;
    f[36] = (uint8_t)(dport >> 8);
    f[37] = (uint8_t)dport;
    f[38] = (uint8_t)((8 + n) >> 8);
    f[39] = (uint8_t)(8 + n);
    memcpy(f + 42, pl, n);
    return 42 + n;
}

/* ---- the model: segments with members; a member is a plain Link node, or one leg of a jank unit */
#define SEGS 3
#define SEG_ETH 0
#define SEG_GROUP 1
#define SEG_ROUTER 2
struct unit;
struct plain {
    struct lk_node k;
    uint32_t ip;
    uint8_t mac[6];
    int seg;
    uint32_t rx;
};
struct unit {
    struct jank_peer jp;
    int seg_of[5];                     /* by where: JP_TO_AIR 1, JP_TO_USB 2, JP_TO_NET 4 -> its segment, -1 none */
    uint32_t sent[5];                  /* frames out by where, that reached a segment */
    uint32_t emitted[5];               /* frames the node handed out by where, a leg that is not there (a segment of -1: bridge.c drops them) included */
    uint32_t echoed;                   /* frames of its own that came back to it */
};
#define MAXP 8
#define MAXU 2
static struct plain pl[MAXP];
static int npl;
static struct unit un[MAXU];
static int nun;
static int64_t now;
static uint32_t frames_on[SEGS];

static struct plain *plain_by_ip(int seg, uint32_t ip)
{
    for (int i = 0; i < npl; i++)
        if (pl[i].seg == seg && pl[i].ip == ip)
            return &pl[i];
    return NULL;
}

/* a frame on a segment, from member (plain node, or unit and its leg): queued, delivered to every other member at the next step (no recursion) */
#define QMAX 4096u
struct wire {
    int seg;
    size_t len;
    struct plain *from_pl;
    struct unit *from_un;
    uint32_t from_where;
    uint8_t f[JP_FRAME_MAX];
};
static struct wire wq[QMAX];
static uint32_t nwq;

static void on_wire(int seg, const uint8_t *f, size_t len, struct plain *from_pl, struct unit *from_un, uint32_t from_where)
{
    if (nwq >= QMAX)
        return;
    wq[nwq].seg = seg;
    wq[nwq].len = len;
    wq[nwq].from_pl = from_pl;
    wq[nwq].from_un = from_un;
    wq[nwq].from_where = from_where;
    memcpy(wq[nwq].f, f, len);
    nwq++;
    frames_on[seg]++;
}

static void deliver(const struct wire *w)
{
    const uint8_t *f = w->f;
    uint32_t dip = rd32(f + 30);
    int multicast = !memcmp(f, LINK_MAC, 6);
    for (int i = 0; i < npl; i++) {
        struct plain *p = &pl[i];
        if (p->seg != w->seg || p == w->from_pl)
            continue;
        if (multicast || dip == p->ip) {
            p->rx++;
            lk_rx(&p->k, now, rd32(f + 26), (uint16_t)(f[34] << 8 | f[35]), f + 42, (uint32_t)(w->len - 42));
        }
    }
    for (int u = 0; u < nun; u++)
        for (uint32_t wh = 1; wh <= 4; wh <<= 1) {
            if (un[u].seg_of[wh] != w->seg || (&un[u] == w->from_un && wh == w->from_where))
                continue;
            if (&un[u] == w->from_un)
                un[u].echoed++;
            (void)jp_input(&un[u].jp, f, w->len, wh, now);
        }
}

static void unit_out(void *ctx, uint32_t where, const uint8_t *eth, size_t len)
{
    struct unit *u = ctx;
    u->emitted[where]++;
    if (u->seg_of[where] < 0)
        return;
    u->sent[where]++;
    on_wire(u->seg_of[where], eth, len, NULL, u, where);
}

static int plain_send(void *ctx, uint32_t ip, uint16_t port, const uint8_t *data, uint32_t n)
{
    struct plain *p = ctx;
    uint8_t f[JP_FRAME_MAX];
    const uint8_t *dst = LINK_MAC;
    static uint8_t found[6];
    if (ip != MCAST) {                 /* a unicast: the MAC of whoever holds the address on this segment */
        const struct plain *q = plain_by_ip(p->seg, ip);
        int hit = 0;
        if (q) {
            memcpy(found, q->mac, 6);
            hit = 1;
        }
        for (int u = 0; !hit && u < nun; u++)
            for (uint32_t w = 1; w <= 4; w <<= 1)
                if (un[u].seg_of[w] == p->seg && ((w == JP_TO_NET ? un[u].jp.net_ip : un[u].jp.ip) == ip)) {
                    memcpy(found, w == JP_TO_USB ? un[u].jp.usb_mac : un[u].jp.air_mac, 6);
                    hit = 1;
                }
        if (!hit)
            return -1;
        dst = found;
    }
    on_wire(p->seg, f, udp(f, dst, p->mac, p->ip, ip, LK_MCAST_PORT, port, data, n), p, NULL, 0);
    return 0;
}

static void add_plain(int seg, uint32_t ip, int32_t mpb, int64_t age_us)
{
    struct plain *p = &pl[npl];
    struct lk_cfg c = {ip, LK_MCAST_PORT, plain_send, p};
    memset(p, 0, sizeof *p);
    p->seg = seg;
    p->ip = ip;
    p->mac[0] = 0x0A;
    p->mac[5] = (uint8_t)(npl + 1);
    lk_init(&p->k, &c, 1000u + (uint32_t)npl * 77u, mpb);
    lk_enable(&p->k, 1, now - age_us);
    lk_set_addr(&p->k, ip, LK_MCAST_PORT);
    npl++;
}

static void add_unit(int seg_eth, int seg_group, int seg_router, uint32_t router_ip)
{
    static const uint8_t USB[6] = {0x06, 0x11, 0x22, 0x33, 0x44, 0x00};
    static const uint8_t AIR[6] = {0x02, 0x6A, 0x6B, 0x33, 0x44, 0x00};
    struct unit *u = &un[nun];
    uint8_t usb[6], air[6];
    memset(u, 0, sizeof *u);
    memcpy(usb, USB, 6);
    memcpy(air, AIR, 6);
    usb[4] = air[4] = (uint8_t)(0x40 + nun);
    usb[5] = air[5] = (uint8_t)(0x10 + nun);
    for (int i = 0; i < 5; i++)
        u->seg_of[i] = -1;
    u->seg_of[JP_TO_USB] = seg_eth;
    u->seg_of[JP_TO_AIR] = seg_group;
    u->seg_of[JP_TO_NET] = seg_router;
    jp_init(&u->jp, usb, air, 0x4321u + (uint32_t)nun * 999u, unit_out, u);
    jp_allow(&u->jp, 1, now);
    if (router_ip)
        jp_set_router(&u->jp, router_ip, 0xFFFFFF00u);
    nun++;
}

static void reset(void)
{
    npl = nun = 0;
    nwq = 0;
    now = 1000000;
    memset(frames_on, 0, sizeof frames_on);
}

static void run_for(int64_t us)
{
    int64_t end = now + us;
    while (now < end) {
        uint32_t n = nwq;                                 /* what was on the wires at the start of the step */
        static struct wire cur[QMAX];
        memcpy(cur, wq, n * sizeof wq[0]);
        nwq = 0;
        for (uint32_t i = 0; i < n; i++)
            deliver(&cur[i]);
        for (int i = 0; i < npl; i++)
            lk_poll(&pl[i].k, now);
        for (int u = 0; u < nun; u++)
            jp_poll(&un[u].jp, now);
        now += 2000;
    }
}

static int same_session(const struct lk_node *a, const struct lk_node *b) { return !memcmp(a->sess, b->sess, 8); }

#define ETH_IP 0xA9FE0A0Bu             /* 169.254.10.11: the computer */
#define GRP_IP 0xA9FE1415u             /* 169.254.20.21: a unit on the group */
#define RTR_IP 0xC0A80115u             /* 192.168.1.21: a phone on the router */
#define UNIT_ROUTER_IP 0xC0A80142u     /* 192.168.1.66: the jank's address there */

/* a peer on each of the three legs, each with a session of its own: all end in ONE session and the tempo of the oldest, and a change of tempo on the router
 * leg reaches the eth and group legs, with the jank unit in the middle and nothing relayed */
static void test_three_legs_one_session(void)
{
    reset();
    add_plain(SEG_ETH, ETH_IP, 500000, 30000000);        /* the oldest: 120 BPM */
    add_plain(SEG_GROUP, GRP_IP, 400000, 20000000);      /* 150 BPM */
    add_plain(SEG_ROUTER, RTR_IP, 600000, 10000000);     /* 100 BPM, the youngest */
    add_unit(SEG_ETH, SEG_GROUP, SEG_ROUTER, UNIT_ROUTER_IP);
    run_for(40000000);
    CHECK(un[0].jp.on && jp_joined(&un[0].jp));
    CHECK(same_session(&pl[0].k, &pl[1].k) && same_session(&pl[0].k, &pl[2].k) && same_session(&pl[0].k, &un[0].jp.k));
    CHECK(lk_mpb(&pl[0].k) == 500000 && lk_mpb(&pl[1].k) == 500000 && lk_mpb(&pl[2].k) == 500000 && jp_mpb(&un[0].jp) == 500000);
    CHECK(jp_peers(&un[0].jp) == 3);                      /* it hears all three, on their own legs */
    /* the router's phone changes the tempo: the other two legs get it through the unit */
    lk_set_tempo(&pl[2].k, 450000, now);
    run_for(8000000);
    CHECK(lk_mpb(&pl[0].k) == 450000 && lk_mpb(&pl[1].k) == 450000 && jp_mpb(&un[0].jp) == 450000);
    /* and the eth leg's start reaches the router leg */
    lk_set_playing(&pl[0].k, 1, lk_beat_at(&pl[0].k, now) + 4000000, now);
    run_for(8000000);
    CHECK(lk_playing(&pl[2].k) && lk_playing(&pl[1].k));
    /* each leg heard the unit with its own address: the router phone never saw a link-local endpoint */
    CHECK(pl[2].k.peer[0].used && (pl[2].k.peer[0].mip == UNIT_ROUTER_IP));
    CHECK(pl[0].k.peer[0].used && ((pl[0].k.peer[0].mip & 0xFFFF0000u) == 0xA9FE0000u));
    CHECK(un[0].echoed == 0);
}

/* two units on the same three legs: every datagram is heard by both and by the plain nodes, nothing is forwarded, so the traffic is a few frames a second
 * and does not grow (no storm), one session, and no unit hears its own frames back */
static void test_two_units_no_storm(void)
{
    uint32_t before[SEGS];
    reset();
    add_plain(SEG_ETH, ETH_IP, 500000, 30000000);
    add_plain(SEG_GROUP, GRP_IP, 500000, 20000000);
    add_plain(SEG_ROUTER, RTR_IP, 500000, 10000000);
    add_unit(SEG_ETH, SEG_GROUP, SEG_ROUTER, UNIT_ROUTER_IP);
    add_unit(SEG_ETH, SEG_GROUP, SEG_ROUTER, UNIT_ROUTER_IP + 1);
    run_for(30000000);
    CHECK(same_session(&un[0].jp.k, &un[1].jp.k) && same_session(&un[0].jp.k, &pl[0].k) && same_session(&pl[1].k, &pl[2].k) && same_session(&pl[0].k, &pl[2].k));
    memcpy(before, frames_on, sizeof before);
    run_for(10000000);                                    /* 10 s more */
    for (int s = 0; s < SEGS; s++)
        CHECK(frames_on[s] - before[s] < 700u);           /* under 70 frames a second on a segment of 5 Link nodes; a storm would be thousands */
    run_for(10000000);
    for (int s = 0; s < SEGS; s++)
        CHECK(frames_on[s] - before[s] < 1400u);          /* and it does not grow: the second 10 s cost the same */
    CHECK(un[0].echoed == 0 && un[1].echoed == 0);
}

/* the router leg goes away (the station lost the router): the other legs go on in one session, the router's phone forgets the unit; it comes back */
static void test_leg_leaves_and_returns(void)
{
    reset();
    add_plain(SEG_ETH, ETH_IP, 500000, 30000000);
    add_plain(SEG_GROUP, GRP_IP, 500000, 20000000);
    add_plain(SEG_ROUTER, RTR_IP, 500000, 10000000);
    add_unit(SEG_ETH, SEG_GROUP, SEG_ROUTER, UNIT_ROUTER_IP);
    run_for(30000000);
    CHECK(jp_peers(&un[0].jp) == 3);
    jp_set_router(&un[0].jp, 0, 0);
    run_for(15000000);
    CHECK(un[0].jp.on && same_session(&pl[0].k, &pl[1].k) && same_session(&pl[0].k, &un[0].jp.k));
    CHECK(jp_peers(&un[0].jp) == 2);                      /* the router's phone timed out */
    CHECK(lk_peers(&pl[2].k) == 0);                       /* and it no longer hears the unit's frames */
    lk_set_tempo(&pl[0].k, 480000, now);                  /* the legs that are left still follow each other */
    run_for(8000000);
    CHECK(lk_mpb(&pl[1].k) == 480000 && jp_mpb(&un[0].jp) == 480000);
    jp_set_router(&un[0].jp, UNIT_ROUTER_IP, 0xFFFFFF00u);
    run_for(25000000);
    CHECK(jp_peers(&un[0].jp) == 3 && same_session(&pl[2].k, &pl[0].k));
    CHECK(lk_mpb(&pl[2].k) == 480000);                    /* the phone joined the running session, it did not impose its own tempo */
}

/* two legs only (no router address): the old behaviour, the group and the computer; the router leg is silent and nothing is sent to it */
static void test_two_legs_only(void)
{
    reset();
    add_plain(SEG_ETH, ETH_IP, 500000, 30000000);
    add_plain(SEG_GROUP, GRP_IP, 400000, 20000000);
    add_plain(SEG_ROUTER, RTR_IP, 600000, 10000000);
    add_unit(SEG_ETH, SEG_GROUP, SEG_ROUTER, 0);          /* no address on the router leg */
    run_for(30000000);
    CHECK(same_session(&pl[0].k, &pl[1].k) && same_session(&pl[0].k, &un[0].jp.k));
    CHECK(!same_session(&pl[0].k, &pl[2].k) && un[0].sent[JP_TO_NET] == 0);   /* the router's phone stays in a session of its own */
    CHECK(lk_peers(&pl[2].k) == 0);
}

/* a message on the router leg ends with the router address, on the others with the link-local one (the measurement endpoint) */
static void test_endpoint_per_leg(void)
{
    uint8_t m[40] = {0};
    struct jank_peer *p;
    reset();
    add_plain(SEG_ROUTER, RTR_IP, 500000, 1000000);
    add_unit(SEG_ETH, SEG_GROUP, SEG_ROUTER, UNIT_ROUTER_IP);
    p = &un[0].jp;
    run_for(3000000);
    CHECK(pl[0].k.peer[0].used && pl[0].k.peer[0].mip == UNIT_ROUTER_IP && p->ip != UNIT_ROUTER_IP);
    (void)m;
    (void)wr32;
}

/* USB ETH off (docs/netsplit.md): the computer has no network card, so the eth leg is not there. The unit's node is the same one with an address on the group
 * and the router legs: the two stay one session, a change on either reaches the other, the router leg keeps its own address, and a computer on the segment the
 * card would have been on hears nothing of the unit (and the unit nothing of it). Then the router goes and comes back with the card still absent. */
static void test_eth_absent(void)
{
    reset();
    add_plain(SEG_ETH, ETH_IP, 450000, 30000000);        /* a computer with a Link app, on a segment the unit is not on */
    add_plain(SEG_GROUP, GRP_IP, 400000, 20000000);      /* 150 BPM */
    add_plain(SEG_ROUTER, RTR_IP, 600000, 10000000);     /* 100 BPM, the youngest */
    add_unit(-1, SEG_GROUP, SEG_ROUTER, UNIT_ROUTER_IP);
    run_for(40000000);
    CHECK(un[0].jp.on && jp_joined(&un[0].jp));
    CHECK(same_session(&pl[1].k, &pl[2].k) && same_session(&pl[1].k, &un[0].jp.k));      /* group and router: one session */
    CHECK(!same_session(&pl[0].k, &un[0].jp.k) && lk_peers(&pl[0].k) == 0);              /* the computer on the card's segment: nothing heard, nothing joined */
    CHECK(lk_mpb(&pl[1].k) == 400000 && lk_mpb(&pl[2].k) == 400000 && jp_mpb(&un[0].jp) == 400000);   /* the oldest of the two legs' tempo */
    CHECK(jp_peers(&un[0].jp) == 2);                      /* it hears the two peers on its legs */
    CHECK(un[0].sent[JP_TO_USB] == 0 && un[0].sent[JP_TO_AIR] > 0 && un[0].sent[JP_TO_NET] > 0);   /* nothing reaches the card's segment ... */
    CHECK(un[0].emitted[JP_TO_USB] > 0);                  /* ... because the bridge drops what the node hands to the leg (usb_net_present), the node itself is unchanged */
    lk_set_tempo(&pl[2].k, 450000, now);                  /* a change on the router leg reaches the group, with nothing relayed */
    run_for(8000000);
    CHECK(lk_mpb(&pl[1].k) == 450000 && jp_mpb(&un[0].jp) == 450000);
    lk_set_playing(&pl[1].k, 1, lk_beat_at(&pl[1].k, now) + 4000000, now);   /* and a start on the group reaches the router */
    run_for(8000000);
    CHECK(lk_playing(&pl[2].k));
    CHECK(pl[2].k.peer[0].used && pl[2].k.peer[0].mip == UNIT_ROUTER_IP);             /* the router's phone still sees the router address */
    CHECK(un[0].echoed == 0);
    jp_set_router(&un[0].jp, 0, 0);                       /* the router goes: the group leg goes on alone, no card either */
    run_for(15000000);
    CHECK(un[0].jp.on && jp_peers(&un[0].jp) == 1 && lk_peers(&pl[2].k) == 0);
    jp_set_router(&un[0].jp, UNIT_ROUTER_IP, 0xFFFFFF00u);
    run_for(25000000);
    CHECK(jp_peers(&un[0].jp) == 2 && same_session(&pl[2].k, &pl[1].k));
    CHECK(un[0].sent[JP_TO_USB] == 0);                    /* the card was never there */
}

int main(void)
{
    test_three_legs_one_session();
    test_two_units_no_storm();
    test_leg_leaves_and_returns();
    test_two_legs_only();
    test_endpoint_per_leg();
    test_eth_absent();
    printf("legs: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
