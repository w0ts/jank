/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests of the Launchpad's Digitone side (core/jank_lpdn2.h) against a fake Digitone: what goes out on its USB queue (whole SysEx requests, as room allows), how its
 * answers move the app, the host's session and screen. Exit status: the number of failed checks. */
#include <stdio.h>
#include <string.h>
#include "jank_lpapp_int.h"            /* (jlapp_say) */
#include "jank_lpdn2.h"
#include "jank_lpscales.h"

static int fails, checks;
#define CHECK(c)                                                  \
    do {                                                          \
        checks++;                                                 \
        if (!(c)) {                                               \
            printf("FAIL %s:%d: %s\n", __func__, __LINE__, #c);   \
            fails++;                                              \
        }                                                         \
    } while (0)

static const uint8_t HEADER[6] = {0xF0, 0x00, 0x20, 0x3C, 0x7D, 0x01};
#define REQS_MAX 64u

/* the fake host and Digitone: the requests it got (unpacked bodies), what the session was asked, the screen */
struct fake {
    size_t room;
    struct jd2_sx sx;
    uint8_t body[REQS_MAX][48];
    size_t len[REQS_MAX];
    size_t reqs, packets;
    int session[8], sessions;
    int peers, playing, clock_playing, beat_known, screen_takes;
    uint32_t tick16;
    char shown[JLAPP_MSG_MAX];
};

static struct fake s_f;
static struct jlapp s_app;
static struct jlpd2 s_p;
static struct jhd s_diag;

static size_t f_room(void *ctx) { return ((struct fake *)ctx)->room; }

static void f_send(void *ctx, const uint8_t *pk, size_t bytes)
{
    struct fake *f = ctx;
    CHECK(bytes % 4u == 0 && bytes / 4u <= f->room);
    for (size_t i = 0; i < bytes; i += 4u) {
        f->packets++;
        CHECK((pk[i] >> 4) == JLPD2_CABLE);
        if (jd2_sx_feed(&f->sx, pk + i) && f->reqs < REQS_MAX) {
            CHECK(f->sx.n >= 8 && !memcmp(f->sx.buf, HEADER, 6) && f->sx.buf[f->sx.n - 1] == 0xF7);
            f->len[f->reqs] = jd2_unpack7(f->sx.buf + 6, f->sx.n - 7, f->body[f->reqs]);
            f->reqs++;
        }
    }
}

static void f_session(void *ctx, enum jlpd2_session r)
{
    struct fake *f = ctx;
    if (f->sessions < 8)
        f->session[f->sessions++] = (int)r;
}

static int f_peers(void *ctx) { return ((struct fake *)ctx)->peers; }
static int f_playing(void *ctx) { return ((struct fake *)ctx)->playing; }
static int f_clock_playing(void *ctx) { return ((struct fake *)ctx)->clock_playing; }

static int f_beat16(void *ctx, uint32_t now_ms, uint32_t *tick16)
{
    struct fake *f = ctx;
    *tick16 = f->tick16 + now_ms / 125u;
    return f->beat_known;
}

static int f_screen(void *ctx, const char *m)
{
    struct fake *f = ctx;
    if (!f->screen_takes)
        return 0;
    snprintf(f->shown, sizeof f->shown, "%s", m);
    return 1;
}

static void t_setup(int screen)
{
    struct jlpd2_io io = {&s_f, f_room, f_send, f_session, f_peers, f_playing, f_clock_playing, f_beat16, screen ? f_screen : NULL, NULL, NULL, NULL, NULL};
    memset(&s_f, 0, sizeof s_f);
    memset(&s_diag, 0, sizeof s_diag);
    s_f.room = 64;
    s_f.screen_takes = screen;
    jd2_sx_init(&s_f.sx);
    jlapp_init(&s_app, jls_get(JLS_MAJOR));
    jlpd2_init(&s_p, &s_app, &io, &s_diag);
}

/* the commands of the requests since `from` */
static int t_sent(size_t from, uint8_t cmd)
{
    int k = 0;
    for (size_t i = from; i < s_f.reqs; i++)
        k += s_f.len[i] >= 3 && s_f.body[i][2] == cmd;
    return k;
}

/* the last request of that command: its body */
static const uint8_t *t_last(uint8_t cmd)
{
    for (size_t i = s_f.reqs; i-- > 0;)
        if (s_f.len[i] >= 3 && s_f.body[i][2] == cmd)
            return s_f.body[i];
    return NULL;
}

/* the Digitone answers the last request it got (status, no data), as USB-MIDI packets */
static void t_reply(uint8_t cmd, uint8_t status, uint32_t t)
{
    uint8_t body[4], f[64], pk[4];
    size_t n;
    body[0] = (uint8_t)(s_p.jdl.seq >> 8);
    body[1] = (uint8_t)s_p.jdl.seq;
    body[2] = (uint8_t)(cmd | 0x80u);
    body[3] = status;
    memcpy(f, HEADER, sizeof HEADER);
    n = sizeof HEADER + jd2_pack7(body, sizeof body, f + sizeof HEADER);
    f[n++] = 0xF7;
    for (size_t k = 0; jd2_sysex_packet(0, f, n, k, pk); k++)
        jlpd2_rx(&s_p, pk, t);
}

/* a Digitone and a Launchpad; live control asked for and answered */
static void t_live(uint32_t t)
{
    jlpd2_dn2_attach(&s_p);
    jlpd2_lpx_attach(&s_p);
    jlpd2_pump(&s_p, t);
    CHECK(t_sent(0, JDL_CMD_LIVE) == 1);
    t_reply(JDL_CMD_LIVE, 0, t + 5u);
    CHECK(jdl_is_live(&s_p.jdl) && s_app.live_state == JDL_LIVE);
}

static void test_no_digitone_sends_nothing(void)
{
    struct jlapp_act on = {JLAPP_ACT_NOTE_ON, 0, 60, 100, 0, 0, 0};
    t_setup(1);
    jlpd2_pump(&s_p, 1000);
    jlpd2_act(&s_p, &on, 1000);
    CHECK(s_f.packets == 0 && s_f.reqs == 0 && !s_app.dn2_present);
}

/* the Digitone alone (no Launchpad): live control without the note push; TRANSPORT probed once live; none of the Launchpad's requests */
static void test_the_digitone_alone(void)
{
    const uint8_t *b;
    size_t from;
    t_setup(1);
    jlpd2_dn2_attach(&s_p);
    CHECK(s_app.dn2_present && s_diag.dn2_up);
    jlpd2_pump(&s_p, 1000);
    b = t_last(JDL_CMD_LIVE);
    CHECK(b && b[3] == 1 && b[4] == 0);      /* LIVE ON, no push */
    t_reply(JDL_CMD_LIVE, 0, 1005);
    from = s_f.reqs;
    jlpd2_pump(&s_p, 1010);
    CHECK(t_sent(from, JDL_CMD_TRANSPORT) == 1 && t_sent(from, JDL_CMD_TRACK) == 0 && t_sent(from, JDL_CMD_PLAY) == 0 && t_sent(from, JDL_CMD_STEPS) == 0);
}

/* with a Launchpad: LIVE ON with the push; once live the pads' track is selected, PLAY, GRID SPEED and TRANSPORT probed, the scale read */
static void test_live_with_a_launchpad(void)
{
    const uint8_t *b;
    size_t from;
    t_setup(1);
    t_live(1000);
    b = t_last(JDL_CMD_LIVE);
    CHECK(b && b[3] == 1 && b[4] == 1);
    s_app.n.track = 3;
    from = s_f.reqs;
    jlpd2_pump(&s_p, 2010);
    b = t_last(JDL_CMD_TRACK);
    CHECK(t_sent(from, JDL_CMD_TRACK) == 1 && b && b[3] == 3);
    CHECK(t_sent(from, JDL_CMD_PLAY) == 1 && t_sent(from, JDL_CMD_GRID) == 1 && t_sent(from, JDL_CMD_TRANSPORT) == 1 && t_sent(from, JDL_CMD_SCALE) == 1);
    from = s_f.reqs;
    jlpd2_pump(&s_p, 2020);
    CHECK(t_sent(from, JDL_CMD_TRACK) == 0 && t_sent(from, JDL_CMD_PLAY) == 0);   /* once per connection */
}

/* the FM-1 is the Digitone's DAC with a Launchpad too (jlpd2_set_dac): LIVE ON says what 3 with a Launchpad, 2 without, once the Digitone said protocol 15 */
static void t_status15(uint32_t t)
{
    uint8_t body[4 + 31], f[80], pk[4], out[64];
    size_t n;
    jdl_poll(&s_p.jdl, t, out, sizeof out);   /* (a STATUS asked: its answer carries the protocol) */
    memset(body, 0, sizeof body);
    body[0] = (uint8_t)(s_p.jdl.seq >> 8);
    body[1] = (uint8_t)s_p.jdl.seq;
    body[2] = (uint8_t)(JDL_CMD_LIVE | 0x80u);
    body[4 + 0] = 15;                  /* protocol */
    body[4 + 1] = 1;                   /* live */
    body[4 + 2] = 10;
    body[4 + 3] = 64;
    body[4 + 4] = 16;
    memcpy(f, HEADER, sizeof HEADER);
    n = sizeof HEADER + jd2_pack7(body, sizeof body, f + sizeof HEADER);
    f[n++] = 0xF7;
    for (size_t k = 0; jd2_sysex_packet(0, f, n, k, pk); k++)
        jlpd2_rx(&s_p, pk, t + 1u);
}

static void test_the_dac_role(void)
{
    const uint8_t *b;
    size_t from;
    t_setup(1);
    jlpd2_set_dac(&s_p, 1);
    t_live(1000);
    t_status15(1000000);
    CHECK(s_p.jdl.dn2_proto == 15);
    jlpd2_lpx_detach(&s_p, 1000020);   /* asked again: no Launchpad */
    from = s_f.reqs;
    jlpd2_pump(&s_p, 1000030);
    b = t_last(JDL_CMD_LIVE);
    CHECK(t_sent(from, JDL_CMD_LIVE) == 1 && b && b[4] == 2);
    jlpd2_lpx_attach(&s_p);            /* a Launchpad: live control afresh (jdl_restart), the DAC kept by the adapter */
    from = s_f.reqs;
    jlpd2_pump(&s_p, 1000040);
    b = t_last(JDL_CMD_LIVE);
    CHECK(t_sent(from, JDL_CMD_LIVE) == 1 && b && b[4] == 3);
    jlpd2_set_dac(&s_p, 0);
    jdl_reask(&s_p.jdl);
    from = s_f.reqs;
    jlpd2_pump(&s_p, 1000050);
    b = t_last(JDL_CMD_LIVE);
    CHECK(t_sent(from, JDL_CMD_LIVE) == 1 && b && b[4] == 1);   /* Jank's rule */
}

/* the pads' acts become live-control requests; the start / stop button asks the host's session, nothing goes to the Digitone */
static void test_acts(void)
{
    struct jlapp_act on = {JLAPP_ACT_NOTE_ON, 2, 64, 90, 0, 0, 0}, off = {JLAPP_ACT_NOTE_OFF, 2, 64, 0, 0, 0, 0}, tr = {JLAPP_ACT_TRANSPORT, 0, 0, 0, 0, 0, 0};
    const uint8_t *b;
    size_t from;
    t_setup(1);
    t_live(1000);
    from = s_f.reqs;
    jlpd2_act(&s_p, &on, 1100);
    b = t_last(JDL_CMD_PLAY);
    CHECK(t_sent(from, JDL_CMD_PLAY) == 1 && b && b[3] == 2 && b[4] == JDL_PLAY_ON && b[5] == 64 && b[6] == 90);
    jlpd2_act(&s_p, &off, 1110);
    b = t_last(JDL_CMD_PLAY);
    CHECK(t_sent(from, JDL_CMD_PLAY) == 2 && b && b[4] == JDL_PLAY_OFF && b[5] == 64);
    CHECK(s_diag.live_plays == 2);
    from = s_f.reqs;
    jlpd2_act(&s_p, &tr, 1120);
    CHECK(s_f.reqs == from && s_f.sessions == 1 && s_f.session[0] == JLPD2_SESSION_TOGGLE);
}

/* the queue: nothing beyond the clock's reserve; what waits goes out whole when room comes */
static void test_room(void)
{
    struct jlapp_act on = {JLAPP_ACT_NOTE_ON, 0, 60, 100, 0, 0, 0};
    size_t from, pk;
    t_setup(1);
    t_live(1000);
    jlpd2_pump(&s_p, 1010);
    s_f.room = JLPD2_RESERVE;
    from = s_f.reqs;
    pk = s_f.packets;
    jlpd2_act(&s_p, &on, 1100);
    CHECK(s_f.packets == pk && jlo_count(&s_p.out) > 0);
    s_f.room = JLPD2_RESERVE + 1u;    /* one packet at a time */
    jlpd2_pump(&s_p, 1110);
    CHECK(s_f.packets == pk + 1u);
    s_f.room = 64;
    jlpd2_pump(&s_p, 1120);
    CHECK(t_sent(from, JDL_CMD_PLAY) == 1 && jlo_count(&s_p.out) == 0);
}

/* the pad logic's messages: on the host's screen when it shows them (the FM-1: the Digitone's messages on the FM-1's screen only, the User 2026-12-04), else a MESSAGE */
static void test_messages(void)
{
    size_t from;
    t_setup(1);
    t_live(1000);
    from = s_f.reqs;
    jlapp_say(&s_app, "%s", "HELLO");
    jlpd2_deliver_messages(&s_p, 1100);
    CHECK(!strcmp(s_f.shown, "HELLO") && t_sent(from, JDL_CMD_MESSAGE) == 0 && s_diag.live_msgs == 1);
    s_f.screen_takes = 0;
    jlapp_say(&s_app, "%s", "AGAIN");
    jlpd2_deliver_messages(&s_p, 1200);
    CHECK(t_sent(from, JDL_CMD_MESSAGE) == 1);
}

/* the Launchpad goes: live control is asked again without the note push, and the app lets go of the pads it held. (As usb_lp.c did before the move: the release acts come
 * after jdl_reask, when live control is down, so their PLAY OFF requests are not made; the Digitone's own lease rule ends those notes. Reported, not changed here.) */
static void test_launchpad_goes(void)
{
    struct jlx_ev pad = {JLX_PAD, 2, 2, 0, 100};
    struct jlapp_act acts[JLAPP_ACTS_MAX], off[JLAPP_PADS + JLN_TRACKS + 1u];
    size_t n, from;
    const uint8_t *b;
    t_setup(1);
    t_live(1000);
    jlpd2_pump(&s_p, 1010);
    jlapp_tick(&s_app, 1020);
    n = jlapp_on_lpx_acts(&s_app, &pad, acts, JLAPP_ACTS_MAX);
    CHECK(n == 1 && acts[0].kind == JLAPP_ACT_NOTE_ON);
    from = s_f.reqs;
    jlpd2_act(&s_p, &acts[0], 1020);
    CHECK(t_sent(from, JDL_CMD_PLAY) == 1);
    jlpd2_lpx_detach(&s_p, 1030);
    CHECK(!jdl_is_live(&s_p.jdl) && !s_p.lpx_up);
    CHECK(jlapp_release_acts(&s_app, off, sizeof off / sizeof off[0]) == 0);   /* nothing held any more */
    from = s_f.reqs;
    jlpd2_pump(&s_p, 1000040);
    b = t_last(JDL_CMD_LIVE);
    CHECK(t_sent(from, JDL_CMD_LIVE) == 1 && b && b[4] == 0);   /* asked again at once, without the push */
}

/* the Digitone goes: the app goes dark, nothing more is sent, live control starts afresh when it comes back */
static void test_digitone_goes(void)
{
    struct jlapp_act on = {JLAPP_ACT_NOTE_ON, 0, 60, 100, 0, 0, 0};
    size_t pk;
    t_setup(1);
    t_live(1000);
    jlpd2_dn2_detach(&s_p);
    CHECK(!s_app.dn2_present && !jdl_is_live(&s_p.jdl) && s_app.live_state != JDL_LIVE && !s_diag.dn2_up);
    pk = s_f.packets;
    jlpd2_act(&s_p, &on, 1100);
    jlpd2_pump(&s_p, 1200);
    CHECK(s_f.packets == pk);
    jlpd2_dn2_attach(&s_p);
    jlpd2_pump(&s_p, 3000);
    CHECK(s_f.packets > pk && t_last(JDL_CMD_LIVE));
}

/* the Digitone's own transport (a real-time Start) moves the step modes' playhead, and the host's beat is fed to it */
static void test_realtime_and_beat(void)
{
    uint8_t start[4] = {0x0Fu, 0xFAu, 0, 0};
    t_setup(1);
    t_live(1000);
    CHECK(jlpd2_rx(&s_p, start, 1100) == -1);
    s_f.beat_known = 1;
    s_f.tick16 = 40;
    jlpd2_pump(&s_p, 1200);
    CHECK(s_app.beat_ok == 1 && s_app.tick16 == 40u + 1200u / 125u);
}

int main(void)
{
    test_no_digitone_sends_nothing();
    test_the_digitone_alone();
    test_live_with_a_launchpad();
    test_acts();
    test_the_dac_role();
    test_room();
    test_messages();
    test_launchpad_goes();
    test_digitone_goes();
    test_realtime_and_beat();
    printf("test_lpdn2: %d checks, %d failed\n", checks, fails);
    return fails;
}
