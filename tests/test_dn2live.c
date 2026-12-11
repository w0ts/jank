/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests of Jank's side of the Digitone's live control (core/jank_dn2live.c): what it sends and when, how the Digitone's answers move its state, the note push.
 * Exit status: the number of failed checks. */
#include <stdio.h>
#include <string.h>
#include "jank_dn2live.h"
#include "jank_dn2rpc.h"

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

/* a frame from the Digitone: F0 .. header, pack7(u16 seq, cmd byte, status, data), F7 */
static size_t frame(uint8_t *out, uint16_t seq, uint8_t cmd_byte, uint8_t status, const uint8_t *data, size_t n)
{
    uint8_t body[4 + 160];
    size_t k;
    body[0] = (uint8_t)(seq >> 8);
    body[1] = (uint8_t)seq;
    body[2] = cmd_byte;
    body[3] = status;
    if (n)
        memcpy(body + 4, data, n);
    memcpy(out, HEADER, sizeof HEADER);
    k = sizeof HEADER;
    k += jd2_pack7(body, 4 + n, out + k);
    out[k++] = 0xF7;
    return k;
}

/* what a request says: its seq, cmd and arguments */
static size_t request_body(const uint8_t *sx, size_t n, uint8_t *body)
{
    if (n < 8 || memcmp(sx, HEADER, 6) || sx[n - 1] != 0xF7)
        return 0;
    return jd2_unpack7(sx + 6, n - 7, body);
}

static void reply(struct jdl *d, uint8_t cmd, uint8_t status)
{
    uint8_t f[64], notes[JDL_NOTES_MAX * 6];
    size_t n = frame(f, d->seq, (uint8_t)(cmd | 0x80), status, NULL, 0), count;
    struct jdl_note nn[JDL_NOTES_MAX];
    (void)notes;
    CHECK(jdl_input(d, f, n, nn, &count) == JDL_IN_REPLY);
}

static struct jdl live(uint32_t t)
{
    struct jdl d;
    uint8_t out[64];
    jdl_init(&d);
    CHECK(jdl_poll(&d, t, out, sizeof out) > 0);
    reply(&d, JDL_CMD_LIVE, 0);
    CHECK(jdl_is_live(&d));
    return d;
}

static void test_asks_for_live_control_until_answered(void)
{
    struct jdl d;
    uint8_t out[64], body[32];
    size_t n;
    jdl_init(&d);
    CHECK(d.state == JDL_DOWN && !jdl_is_live(&d) && !jdl_can_play(&d));
    n = jdl_poll(&d, 1000, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 5 && body[2] == JDL_CMD_LIVE && body[3] == 1 && body[4] == 1);   /* LIVE ON, push the notes */
    CHECK(d.state == JDL_ASKING);
    CHECK(jdl_poll(&d, 1000 + JDL_ASK_MS - 1u, out, sizeof out) == 0);                      /* not again yet */
    n = jdl_poll(&d, 1000 + JDL_ASK_MS, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 5 && body[2] == JDL_CMD_LIVE && body[3] == 1);   /* asking again: nothing answered */
    CHECK(jdl_track(&d, 5000, 3, out, sizeof out) == 0 && jdl_play(&d, 5000, 3, JDL_PLAY_ON, 60, 100, out, sizeof out) == 0);   /* nothing else until live */
}

/* bit 15 of a request's seq is the transfer's "pause the engine" mark: jank counts 1..0x7FFF and starts again at 1 (2026-12-03: after
 * 32768 requests every poll carried it, and the Digitone showed TRANSFER: ENGINE PAUSED for good) */
static void test_seq_never_sets_the_pause_bit(void)
{
    struct jdl d = live(1000);
    uint8_t out[64], body[16];
    size_t n;
    d.seq = 0x7FFEu;
    n = jdl_track(&d, 2000, 1, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) >= 2 && body[0] == 0x7F && body[1] == 0xFF);
    n = jdl_track(&d, 2100, 2, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) >= 2 && body[0] == 0x00 && body[1] == 0x01);   /* not 0x8000, not 0 */
    CHECK((out[6] & 0x40u) == 0u);                                                            /* the packed head's bit: what the Digitone tests */
    CHECK(jdl_seq_next(0u) == 1u && jdl_seq_next(0x7FFFu) == 1u && jdl_seq_next(0xFFFFu) == 1u);
    CHECK(jdl_seq_after(1u, 0x7FFFu) == 2u && jdl_seq_after(5u, 3u) == 2u);
    CHECK(jdl_seq_after(3u, 5u) > JDL_SEQ_HALF);                                              /* before, not after */
}

static void test_keepalive_while_live(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    size_t n;
    CHECK(jdl_poll(&d, JDL_KEEPALIVE_MS - 1u, out, sizeof out) == 0);
    n = jdl_poll(&d, JDL_KEEPALIVE_MS, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[2] == JDL_CMD_LIVE && body[3] == 0);   /* a LIVE STATUS: any live request keeps the lease */
    reply(&d, JDL_CMD_LIVE, 0);
    CHECK(jdl_poll(&d, JDL_KEEPALIVE_MS + 100u, out, sizeof out) == 0);
    CHECK(jdl_poll(&d, 2u * JDL_KEEPALIVE_MS, out, sizeof out) > 0);
}

static void test_track_and_play_are_requests_and_keep_the_lease(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    size_t n = jdl_track(&d, 3000, 7, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[2] == JDL_CMD_TRACK && body[3] == 7);
    CHECK(jdl_poll(&d, 3000 + JDL_KEEPALIVE_MS - 1u, out, sizeof out) == 0);                 /* the track request was a live request: the keepalive waits */
    CHECK(jdl_poll(&d, 3000 + JDL_KEEPALIVE_MS, out, sizeof out) > 0);
    CHECK(jdl_track(&d, 9000, 16, out, sizeof out) == 0);                                    /* only tracks 0..15 */
    n = jdl_play(&d, 9000, 255, JDL_PLAY_ON, 60, 100, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 7 && body[2] == JDL_CMD_PLAY && body[3] == 255 && body[4] == 1 && body[5] == 60 && body[6] == 100);
    n = jdl_play(&d, 9001, 0, JDL_PLAY_DEFAULT, 0, 0, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 7 && body[3] == 0 && body[4] == 2);         /* the track's own default note */
    n = jdl_play(&d, 9002, 15, JDL_PLAY_OFF, 255, 0, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 7 && body[3] == 15 && body[4] == 0 && body[5] == 255);
    n = jdl_play(&d, 9003, 255, JDL_PLAY_ALL_OFF, 0, 0, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 7 && body[4] == 3);
    CHECK(jdl_play(&d, 9004, 16, JDL_PLAY_ON, 60, 100, out, sizeof out) == 0);               /* bad track */
    CHECK(jdl_play(&d, 9004, 3, (enum jdl_play_op)4, 60, 100, out, sizeof out) == 0);        /* bad op */
}

static void test_play_refused_by_a_digitone_without_it(void)
{
    struct jdl d = live(0);
    uint8_t out[64];
    CHECK(jdl_can_play(&d));
    CHECK(jdl_play(&d, 10, 0, JDL_PLAY_ON, 60, 100, out, sizeof out) > 0);
    reply(&d, JDL_CMD_PLAY, 2);                                                              /* status 2: not understood */
    CHECK(jdl_is_live(&d) && !jdl_can_play(&d));                                             /* still live (track select, the push), but no more PLAY: MIDI then */
    CHECK(jdl_play(&d, 20, 0, JDL_PLAY_ON, 60, 100, out, sizeof out) == 0);
    CHECK(jdl_track(&d, 20, 1, out, sizeof out) > 0);
}

static void test_remote_control_off(void)
{
    struct jdl d;
    uint8_t out[64], body[32];
    size_t n;
    jdl_init(&d);
    jdl_poll(&d, 0, out, sizeof out);
    reply(&d, JDL_CMD_LIVE, 7);
    CHECK(d.state == JDL_REMOTE_OFF && !jdl_is_live(&d));
    CHECK(jdl_poll(&d, JDL_ASK_MS * 2u, out, sizeof out) == 0);                              /* not every second now */
    CHECK(jdl_poll(&d, JDL_IDLE_ASK_MS - 1u, out, sizeof out) == 0);
    n = jdl_poll(&d, JDL_IDLE_ASK_MS, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 5 && body[3] == 1);                         /* LIVE ON again: the owner may have switched it on */
    reply(&d, JDL_CMD_LIVE, 0);
    CHECK(jdl_is_live(&d));
}

static void test_a_digitone_without_live_control(void)
{
    struct jdl d;
    uint8_t out[64];
    jdl_init(&d);
    jdl_poll(&d, 0, out, sizeof out);
    reply(&d, JDL_CMD_LIVE, 2);
    CHECK(d.state == JDL_NO_LIVE && !jdl_is_live(&d) && !jdl_can_play(&d));
    CHECK(jdl_poll(&d, 100, out, sizeof out) == 0 && jdl_poll(&d, JDL_IDLE_ASK_MS, out, sizeof out) > 0);   /* it asks again, seldom */
}

static void test_the_lease_running_out(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    size_t n;
    jdl_track(&d, 100, 2, out, sizeof out);
    reply(&d, JDL_CMD_TRACK, 4);                                                             /* status 4: live control is off */
    CHECK(d.state == JDL_ASKING && !jdl_is_live(&d));
    n = jdl_poll(&d, 101, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 5 && body[2] == JDL_CMD_LIVE && body[3] == 1);   /* LIVE ON at once, not a second later */
}

static void test_a_stranger_and_noise(void)
{
    struct jdl d = live(0);
    struct jdl_note nn[JDL_NOTES_MAX];
    size_t count = 99;
    uint8_t f[64];
    CHECK(jdl_input(&d, (const uint8_t *)"\xF0\x7E\x00\xF7", 4, nn, &count) == JDL_IN_IGNORED && count == 0);
    CHECK(jdl_input(&d, f, 0, nn, &count) == JDL_IN_IGNORED);
    CHECK(jdl_input(&d, f, sizeof f + 200u, nn, &count) == JDL_IN_IGNORED);                  /* too long to be ours */
    {
        size_t n = frame(f, 1, 35 | 0x80, 0, NULL, 0);                                        /* a PEEK reply: not live control */
        CHECK(jdl_input(&d, f, n, nn, &count) == JDL_IN_IGNORED && jdl_is_live(&d));
    }
}

static size_t push_frame(uint8_t *f, unsigned n, const struct jdl_note *notes, uint16_t lost, uint8_t status)
{
    uint8_t data[3 + JDL_NOTES_MAX * 6];
    size_t k = 0;
    data[k++] = (uint8_t)n;
    data[k++] = (uint8_t)(lost >> 8);
    data[k++] = (uint8_t)lost;
    for (unsigned i = 0; i < n && i < JDL_NOTES_MAX; i++) {
        data[k++] = notes[i].track;
        data[k++] = notes[i].step;
        data[k++] = notes[i].note;
        data[k++] = notes[i].vel;
        data[k++] = notes[i].length;
        data[k++] = notes[i].flags;
    }
    return frame(f, 0x1234, 0xAF, status, data, k);
}

static void test_the_note_push(void)
{
    struct jdl d = live(0);
    struct jdl_note in[3] = {{0, 4, 60, 100, 8, 0}, {5, 5, 64, 90, 9, 1}, {15, 127, 36, 127, 1, 12}}, out[JDL_NOTES_MAX];
    uint8_t f[256];
    size_t n, count = 0;
    n = push_frame(f, 3, in, 7, 0);
    CHECK(jdl_input(&d, f, n, out, &count) == JDL_IN_PUSH && count == 3);
    CHECK(out[0].track == 0 && out[0].step == 4 && out[0].note == 60 && out[0].vel == 100 && out[0].length == 8 && out[0].flags == 0);
    CHECK(out[1].track == 5 && out[1].note == 64 && out[1].flags == 1);
    CHECK(out[2].track == 15 && out[2].step == 127 && out[2].note == 36 && out[2].vel == 127 && out[2].flags == 12);
    CHECK(jdl_is_live(&d));                                                                  /* a push is not a reply: the state is as it was */
    n = push_frame(f, 0, in, 0, 0);
    CHECK(jdl_input(&d, f, n, out, &count) == JDL_IN_PUSH && count == 0);                    /* an empty push */
    {
        struct jdl_note full[JDL_NOTES_MAX];
        memset(full, 0, sizeof full);
        full[15].note = 99;
        n = push_frame(f, JDL_NOTES_MAX, full, 0, 0);
        CHECK(jdl_input(&d, f, n, out, &count) == JDL_IN_PUSH && count == JDL_NOTES_MAX && out[15].note == 99);   /* the most a push holds */
    }
    n = push_frame(f, 3, in, 0, 5);
    CHECK(jdl_input(&d, f, n, out, &count) == JDL_IN_IGNORED && count == 0);                 /* a push with a status is not one */
    {
        uint8_t data[3 + 6] = {2, 0, 0, 0, 0, 60, 100, 8, 0};                                /* says 2 notes, holds 1 */
        n = frame(f, 1, 0xAF, 0, data, sizeof data);
        CHECK(jdl_input(&d, f, n, out, &count) == JDL_IN_IGNORED && count == 0);
        data[0] = 17;                                                                          /* more than a push holds */
        n = frame(f, 1, 0xAF, 0, data, sizeof data);
        CHECK(jdl_input(&d, f, n, out, &count) == JDL_IN_IGNORED && count == 0);
        n = frame(f, 1, 0xAF, 0, data, 2);                                                     /* shorter than its own header */
        CHECK(jdl_input(&d, f, n, out, &count) == JDL_IN_IGNORED && count == 0);
    }
}

static void test_the_clock_wrapping(void)
{
    struct jdl d;
    uint8_t out[64];
    jdl_init(&d);
    CHECK(jdl_poll(&d, 0xFFFFFC00u, out, sizeof out) > 0);                                   /* a millisecond clock that is about to wrap */
    reply(&d, JDL_CMD_LIVE, 0);
    CHECK(jdl_poll(&d, 0xFFFFFC00u + JDL_KEEPALIVE_MS - 1u, out, sizeof out) == 0);          /* the wrap is inside the wait: 4 s are not up */
    CHECK(jdl_poll(&d, 0xFFFFFC00u + JDL_KEEPALIVE_MS, out, sizeof out) > 0);                /* and now they are, past the wrap */
}

/* a reply to request number `seq` of command `cmd` with data */
static void reply_to(struct jdl *d, uint16_t seq, uint8_t cmd, uint8_t status, const uint8_t *data, size_t n)
{
    uint8_t f[256];
    struct jdl_note nn[JDL_NOTES_MAX];
    size_t count, k = frame(f, seq, (uint8_t)(cmd | 0x80), status, data, n);
    CHECK(jdl_input(d, f, k, nn, &count) == JDL_IN_REPLY);
}

static void test_reading_the_active_track(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    const uint8_t five[1] = {5}, nine[1] = {9}, big[1] = {16};
    size_t n = jdl_track_read(&d, 100, out, sizeof out);
    CHECK(jdl_can_read_track(&d) && n > 0 && request_body(out, n, body) == 3 && body[2] == JDL_CMD_TRACK);   /* TRACK with no argument */
    CHECK(jdl_take_active(&d) == -1);                                                        /* nothing answered yet */
    reply_to(&d, (uint16_t)(d.seq + 1u), JDL_CMD_TRACK, 0, five, 1);                         /* an answer to another request: not ours */
    CHECK(jdl_take_active(&d) == -1);
    reply_to(&d, d.seq, JDL_CMD_TRACK, 0, five, 1);
    CHECK(jdl_take_active(&d) == 5 && jdl_take_active(&d) == -1);                            /* taken once */
    reply_to(&d, d.seq, JDL_CMD_TRACK, 0, big, 1);                                           /* not a track */
    reply_to(&d, d.seq, JDL_CMD_TRACK, 0, NULL, 0);                                          /* no data */
    CHECK(jdl_take_active(&d) == -1 && jdl_is_live(&d));
    reply_to(&d, d.seq, JDL_CMD_TRACK, 0, nine, 1);
    CHECK(jdl_take_active(&d) == 9);
}

static void test_a_read_sent_before_a_select_is_stale(void)
{
    struct jdl d = live(0);
    uint8_t out[64];
    const uint8_t old_track[1] = {2}, new_track[1] = {7};
    uint16_t read_seq;
    CHECK(jdl_track_read(&d, 100, out, sizeof out) > 0);
    read_seq = d.seq;
    CHECK(jdl_track(&d, 110, 7, out, sizeof out) > 0);                                       /* the Launchpad chose 7 after the read went out */
    reply_to(&d, read_seq, JDL_CMD_TRACK, 0, old_track, 1);                                  /* the read comes back with the track it had */
    CHECK(jdl_take_active(&d) == -1);
    CHECK(jdl_track_read(&d, 200, out, sizeof out) > 0);                                     /* a read sent after the select counts */
    reply_to(&d, d.seq, JDL_CMD_TRACK, 0, new_track, 1);
    CHECK(jdl_take_active(&d) == 7);
}

static void test_the_sequence_wrapping_in_the_stale_rule(void)
{
    struct jdl d = live(0);
    uint8_t out[64];
    const uint8_t t[1] = {4};
    d.seq = 0xFFFC;
    CHECK(jdl_track(&d, 10, 1, out, sizeof out) > 0);                                        /* select 0xFFFD */
    CHECK(jdl_track_read(&d, 20, out, sizeof out) > 0);                                      /* read 0xFFFE: after the select */
    reply_to(&d, d.seq, JDL_CMD_TRACK, 0, t, 1);
    CHECK(jdl_take_active(&d) == 4);
    d.seq = 0xFFFF;                                                                          /* the next requests wrap: read 0x0000 is still after select 0xFFFD */
    CHECK(jdl_track(&d, 30, 1, out, sizeof out) > 0);                                        /* select 0x0000 */
    CHECK(jdl_track_read(&d, 40, out, sizeof out) > 0);                                      /* read 0x0001 */
    reply_to(&d, d.seq, JDL_CMD_TRACK, 0, t, 1);
    CHECK(jdl_take_active(&d) == 4);
}

static void test_a_build_that_cannot_read_the_track(void)
{
    struct jdl d = live(0);
    uint8_t out[64];
    CHECK(jdl_track_read(&d, 10, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_TRACK, 2, NULL, 0);                                          /* status 2: not understood */
    CHECK(jdl_is_live(&d) && !jdl_can_read_track(&d) && jdl_track_read(&d, 20, out, sizeof out) == 0);   /* live control itself is fine: only the read is off */
    CHECK(jdl_can_play(&d) && jdl_track(&d, 30, 3, out, sizeof out) > 0);
}

static void test_a_refused_select_is_not_the_end_of_live_control(void)
{
    struct jdl d = live(0);
    uint8_t out[64];
    CHECK(jdl_track(&d, 10, 3, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_TRACK, 2, NULL, 0);                                          /* a select the Digitone did not like */
    CHECK(jdl_is_live(&d) && jdl_can_read_track(&d));
}

static void test_no_read_unless_live(void)
{
    struct jdl d;
    uint8_t out[64];
    jdl_init(&d);
    CHECK(!jdl_can_read_track(&d) && jdl_track_read(&d, 10, out, sizeof out) == 0);
}

static void test_the_digitones_own_counters(void)
{
    struct jdl d;
    uint8_t out[64];
    /* proto 3, push on, 9 s of lease, ring 64, 16 a push, then u32 made 100, sent 96, lost 4, dropped 2, push messages 30, waited 7, u16 next seq 0x0102 (big-endian) */
    const uint8_t st[31] = {3, 1, 9, 64, 16, 0, 0, 0, 100, 0, 0, 0, 96, 0, 0, 0, 4, 0, 0, 0, 2, 0, 0, 0, 30, 0, 0, 0, 7, 1, 2};
    const uint8_t big[34] = {3, 1, 9, 64, 16, 0, 0, 1, 0, 0, 0, 0, 96, 0, 0, 0, 4, 0, 0, 0, 2, 0, 0, 0, 30, 0, 0, 0, 7, 1, 2, 0xFF, 0xFF, 0xFF};
    jdl_init(&d);
    jdl_poll(&d, 0, out, sizeof out);
    CHECK(!d.st.valid);
    reply_to(&d, d.seq, JDL_CMD_LIVE, 0, st, sizeof st);
    CHECK(d.st.valid && d.st.proto == 3 && d.st.push == 1 && d.st.lease == 9 && d.st.made == 100 && d.st.sent == 96 && d.st.lost == 4 && d.st.dropped == 2 && d.st.msgs == 30 && d.st.waited == 7);
    CHECK(jdl_is_live(&d));
    reply_to(&d, d.seq, JDL_CMD_LIVE, 0, big, sizeof big);          /* a longer status (a later protocol): the first 31 bytes are read the same way */
    CHECK(d.st.made == 256 && d.st.lost == 4);
    reply_to(&d, d.seq, JDL_CMD_LIVE, 0, st, 30);                   /* a short one: not taken, the numbers stay */
    CHECK(d.st.made == 256);
}

static void test_play_is_asked_about_once_when_live(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    size_t n = jdl_probe_play(&d, 10, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 7 && body[2] == JDL_CMD_PLAY && body[3] == 255 && body[4] == 3);   /* all notes off, every track: harmless */
    CHECK(jdl_probe_play(&d, 20, out, sizeof out) == 0);                                     /* once per connection */
    reply_to(&d, d.seq, JDL_CMD_PLAY, 0, NULL, 0);                                           /* a Digitone with PLAY: it stays available */
    CHECK(jdl_can_play(&d));
}

static void test_a_digitone_without_play_is_known_before_the_first_press(void)
{
    struct jdl d = live(0);
    uint8_t out[64];
    CHECK(jdl_can_play(&d));                                                                 /* until asked, PLAY is assumed */
    CHECK(jdl_probe_play(&d, 10, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_PLAY, 2, NULL, 0);                                           /* not understood */
    CHECK(jdl_is_live(&d) && !jdl_can_play(&d));
    CHECK(jdl_play(&d, 20, 0, JDL_PLAY_ON, 48, 100, out, sizeof out) == 0);                  /* the first press never goes out */
}

static void test_play_is_asked_again_on_a_new_connection_and_not_before_live(void)
{
    struct jdl d;
    uint8_t out[64];
    jdl_init(&d);
    CHECK(jdl_probe_play(&d, 0, out, sizeof out) == 0);                                      /* not live: nothing */
    d = live(0);
    CHECK(jdl_probe_play(&d, 10, out, sizeof out) > 0);
    jdl_init(&d);                                                                            /* the Launchpad or Digitone came again */
    jdl_poll(&d, 100, out, sizeof out);
    reply_to(&d, d.seq, JDL_CMD_LIVE, 0, NULL, 0);
    CHECK(jdl_probe_play(&d, 110, out, sizeof out) > 0);
}

/* a STEPS answer for (track, page, pages, length): 16 steps, step i with flags 0x0381 (a note trig) when trigs[i], else 0x0300, note 40 + i, vel 100, len 14 */
static size_t steps_data(uint8_t *data, uint8_t track, uint8_t page, uint8_t pages, uint8_t length, const uint8_t *trigs)
{
    size_t k = 0;
    data[k++] = track;
    data[k++] = page;
    data[k++] = pages;
    data[k++] = length;
    data[k++] = 255;                                                                         /* playing step: not trusted */
    data[k++] = 0;
    data[k++] = track;
    data[k++] = 8;
    for (unsigned i = 0; i < 16; i++) {
        data[k++] = 0x03;
        data[k++] = trigs[i] ? 0x81 : 0x00;
        data[k++] = (uint8_t)(40 + i);
        data[k++] = 100;
        data[k++] = 14;
        data[k++] = trigs[i] ? 1 : 0;
    }
    return k;
}

static void test_reading_a_page_of_steps(void)
{
    struct jdl d = live(0);
    struct jdl_page pg;
    uint8_t out[64], body[32], data[104], trigs[16] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 1};
    size_t n = jdl_steps_read(&d, 10, 3, 1, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 5 && body[2] == JDL_CMD_STEPS && body[3] == 3 && body[4] == 1);
    CHECK(jdl_steps_read(&d, 10, 16, 0, out, sizeof out) == 0 && jdl_steps_read(&d, 10, 0, 8, out, sizeof out) == 0 && jdl_steps_read(&d, 10, 0, 7, out, sizeof out) > 0);   /* only tracks 0..15, pages 0..7 (128 steps) */
    CHECK(!jdl_take_page(&d, &pg));
    reply_to(&d, d.seq, JDL_CMD_STEPS, 0, data, steps_data(data, 3, 1, 4, 64, trigs));
    CHECK(jdl_take_page(&d, &pg) && pg.track == 3 && pg.page == 1 && pg.pages == 4 && pg.length == 64);
    CHECK(pg.step[0].trig == 1 && pg.step[1].trig == 0 && pg.step[4].trig == 1 && pg.step[15].trig == 1);   /* trig = bit 0 of the u16 flags */
    CHECK(pg.step[0].note == 40 && pg.step[15].note == 55 && pg.step[2].vel == 100 && pg.step[2].len == 14 && pg.step[0].notes == 1 && pg.step[1].notes == 0);
    CHECK(!jdl_take_page(&d, &pg));                                                          /* taken once */
    CHECK(jdl_is_live(&d));
}

static void test_a_damaged_steps_answer_is_not_taken(void)
{
    struct jdl d = live(0);
    struct jdl_page pg;
    uint8_t data[104], trigs[16] = {0};
    size_t n = steps_data(data, 3, 1, 4, 64, trigs);
    reply_to(&d, d.seq, JDL_CMD_STEPS, 0, data, n - 1u);                                     /* one byte short */
    CHECK(!jdl_take_page(&d, &pg));
    data[0] = 16;                                                                            /* a track that does not exist */
    reply_to(&d, d.seq, JDL_CMD_STEPS, 0, data, n);
    CHECK(!jdl_take_page(&d, &pg));
    data[0] = 3;
    data[1] = 8;                                                                             /* a page past the last */
    reply_to(&d, d.seq, JDL_CMD_STEPS, 0, data, n);
    CHECK(!jdl_take_page(&d, &pg));
}

static void test_editing_a_step(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    size_t n = jdl_step_edit(&d, 10, 2, 17, JDL_STEP_NOTE, 60, 255, 255, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 9 && body[2] == JDL_CMD_STEP && body[3] == 2 && body[4] == 17 && body[5] == 2 && body[6] == 60 && body[7] == 255 && body[8] == 255);
    n = jdl_step_edit(&d, 11, 0, 0, JDL_STEP_TRIG, 0, 255, 255, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 9 && body[5] == 1);
    n = jdl_step_edit(&d, 12, 15, 127, JDL_STEP_CLEAR, 0, 255, 255, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 9 && body[3] == 15 && body[4] == 127 && body[5] == 0);
    CHECK(jdl_step_edit(&d, 13, 16, 0, JDL_STEP_TRIG, 0, 255, 255, out, sizeof out) == 0);       /* what the Digitone would refuse is not sent */
    CHECK(jdl_step_edit(&d, 13, 0, 128, JDL_STEP_TRIG, 0, 255, 255, out, sizeof out) == 0);
    CHECK(jdl_step_edit(&d, 13, 0, 0, (enum jdl_step_op)5, 0, 255, 255, out, sizeof out) == 0);
    CHECK(jdl_step_edit(&d, 13, 0, 0, JDL_STEP_NOTE, 128, 255, 255, out, sizeof out) == 0);
    CHECK(jdl_step_edit(&d, 13, 0, 0, JDL_STEP_NOTE, 60, 0, 255, out, sizeof out) == 0);         /* velocity 0 is refused by design */
    CHECK(jdl_step_edit(&d, 13, 0, 0, JDL_STEP_NOTE, 60, 128, 255, out, sizeof out) == 0);
    CHECK(jdl_step_edit(&d, 13, 0, 0, JDL_STEP_NOTE, 60, 100, 128, out, sizeof out) == 0);
    CHECK(jdl_step_edit(&d, 13, 0, 0, JDL_STEP_NOTE, 60, 100, 127, out, sizeof out) > 0);
}

/* STEP op 3 (add a note to the step's chord, proposed): the request, and a build without it (status 2 for THAT write) turns it off for good */
static void test_adding_a_chord_note_and_a_build_that_cannot(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    size_t n = jdl_step_edit(&d, 10, 2, 17, JDL_STEP_ADD, 64, 255, 255, out, sizeof out);
    CHECK(d.chord_ok && n > 0 && request_body(out, n, body) == 9 && body[2] == JDL_CMD_STEP && body[3] == 2 && body[4] == 17 && body[5] == 3 && body[6] == 64);
    CHECK(d.chord_seq == d.seq);
    reply_to(&d, d.seq, JDL_CMD_STEP, 5, NULL, 0);                                             /* queue full: that write only */
    CHECK(d.chord_ok && d.step_busy == 1);
    n = jdl_step_edit(&d, 11, 2, 17, JDL_STEP_NOTE, 60, 255, 255, out, sizeof out);            /* an op 2 refused (a bad track, say) is not the chord's */
    reply_to(&d, d.seq, JDL_CMD_STEP, 2, NULL, 0);
    CHECK(d.chord_ok && d.step_refused == 1);
    n = jdl_step_edit(&d, 12, 2, 17, JDL_STEP_REMOVE, 67, 255, 255, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 9 && body[5] == 4 && d.chord_seq == d.seq);
    reply_to(&d, d.seq, JDL_CMD_STEP, 2, NULL, 0);                                             /* the op 4 refused: a build without the chord ops */
    CHECK(!d.chord_ok && jdl_is_live(&d) && d.step_refused == 2);
    CHECK(jdl_step_edit(&d, 13, 2, 17, JDL_STEP_ADD, 67, 255, 255, out, sizeof out) == 0);     /* none goes again; the other ops still do */
    CHECK(jdl_step_edit(&d, 13, 2, 17, JDL_STEP_NOTE, 67, 255, 255, out, sizeof out) > 0);
}

/* A Digitone that has the lpcmd chord ops (dn2-wishes claude/lpcmd; a status 0 to op 3 / 4 shows it) answers status 2 to an ADD on a full chord of 8: that write only, NOT "no chord ops" */
static void test_a_full_chord_is_a_refusal_not_a_missing_build(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    size_t n = jdl_step_edit(&d, 10, 2, 17, JDL_STEP_ADD, 64, 255, 255, out, sizeof out);
    CHECK(n > 0 && d.lpcmd == JDL_LPCMD_UNKNOWN);
    reply_to(&d, d.seq, JDL_CMD_STEP, 0, NULL, 0);                                             /* it was written: this Digitone has them */
    CHECK(d.lpcmd == JDL_LPCMD_YES && d.chord_ok && d.chord_full == 0);
    n = jdl_step_edit(&d, 11, 2, 17, JDL_STEP_ADD, 67, 255, 255, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 9 && body[5] == 3 && body[6] == 67);
    reply_to(&d, d.seq, JDL_CMD_STEP, 2, NULL, 0);                                             /* the chord was full */
    CHECK(d.chord_ok && d.chord_full == 1 && d.step_refused == 1 && jdl_is_live(&d));
    n = jdl_step_edit(&d, 12, 2, 17, JDL_STEP_ADD, 68, 255, 255, out, sizeof out);             /* the next one still goes */
    CHECK(n > 0);
    reply_to(&d, d.seq, JDL_CMD_STEP, 2, NULL, 0);
    CHECK(d.chord_ok && d.chord_full == 2);
    n = jdl_step_edit(&d, 13, 2, 17, JDL_STEP_NOTE, 60, 255, 255, out, sizeof out);            /* an op 2 refused: not the chord's */
    reply_to(&d, d.seq, JDL_CMD_STEP, 2, NULL, 0);
    CHECK(d.chord_ok && d.chord_full == 2 && d.step_refused == 3);
}

/* STEP NOTES (74): the request, the answer (every note of the step), and the two ways it can be refused */
static void test_step_notes_read_and_answer(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32], tail[3 + 3 * 8];
    struct jdl_step_notes sn;
    size_t n = jdl_step_notes_read(&d, 10, 4, 33, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 5 && body[2] == JDL_CMD_STEP_NOTES && body[3] == 4 && body[4] == 33);
    CHECK(jdl_step_notes_read(&d, 11, 16, 0, out, sizeof out) == 0 && jdl_step_notes_read(&d, 11, 0, 128, out, sizeof out) == 0);   /* what it would refuse */
    CHECK(!jdl_take_step_notes(&d, &sn));
    tail[0] = 4; tail[1] = 33; tail[2] = 3;                                                    /* a chord of 3: the main note first; vel / len 255 = the track's */
    tail[3] = 60; tail[4] = 100; tail[5] = 14;
    tail[6] = 64; tail[7] = 255; tail[8] = 255;
    tail[9] = 67; tail[10] = 90; tail[11] = 20;
    reply_to(&d, d.seq, JDL_CMD_STEP_NOTES, 0, tail, 12);
    CHECK(d.lpcmd == JDL_LPCMD_YES && jdl_take_step_notes(&d, &sn) && !jdl_take_step_notes(&d, &sn));
    CHECK(sn.track == 4 && sn.step == 33 && sn.n == 3 && sn.note[0] == 60 && sn.vel[0] == 100 && sn.len[0] == 14 && sn.note[1] == 64 && sn.vel[1] == 255 && sn.len[1] == 255 && sn.note[2] == 67 && sn.len[2] == 20);
    tail[2] = 0;                                                                               /* a step with no trig */
    reply_to(&d, d.seq, JDL_CMD_STEP_NOTES, 0, tail, 3);
    CHECK(jdl_take_step_notes(&d, &sn) && sn.n == 0 && sn.note[0] == 0);
    tail[2] = 8;                                                                               /* a full chord of 8 */
    for (unsigned i = 0; i < 8; i++) {
        tail[3 + 3 * i] = (uint8_t)(50 + i);
        tail[4 + 3 * i] = 100;
        tail[5 + 3 * i] = 14;
    }
    reply_to(&d, d.seq, JDL_CMD_STEP_NOTES, 0, tail, sizeof tail);
    CHECK(jdl_take_step_notes(&d, &sn) && sn.n == 8 && sn.note[7] == 57 && JDL_CHORD_NOTES >= 8u);
    reply_to(&d, d.seq, JDL_CMD_STEP_NOTES, 0, tail, 3 + 3 * 7);                               /* short for its count: dropped */
    CHECK(!jdl_take_step_notes(&d, &sn));
    tail[2] = 9;
    reply_to(&d, d.seq, JDL_CMD_STEP_NOTES, 0, tail, sizeof tail);                             /* 9 notes: not a Digitone chord */
    CHECK(!jdl_take_step_notes(&d, &sn) && d.notes_ok && jdl_is_live(&d));
    reply_to(&d, d.seq, JDL_CMD_STEP_NOTES, 7, NULL, 0);                                       /* REMOTE CONTROL off: the state's business, not a missing command */
    CHECK(d.notes_ok && d.state == JDL_REMOTE_OFF);
}

/* a Digitone that does not know 74 answers 2: that read is never sent again, and with nothing yet known of lpcmd the chord ops go with it (the pads fall back to one note a step) */
static void test_step_notes_refused_by_an_older_build(void)
{
    struct jdl d = live(0);
    uint8_t out[64];
    CHECK(jdl_step_notes_read(&d, 10, 0, 0, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_STEP_NOTES, 2, NULL, 0);
    CHECK(!d.notes_ok && !d.chord_ok && d.lpcmd == JDL_LPCMD_NO && jdl_is_live(&d) && jdl_can_play(&d) && d.step_refused == 1);
    CHECK(jdl_step_notes_read(&d, 11, 0, 0, out, sizeof out) == 0 && jdl_step_edit(&d, 12, 0, 0, JDL_STEP_ADD, 60, 255, 255, out, sizeof out) == 0);
    CHECK(jdl_step_edit(&d, 13, 0, 0, JDL_STEP_NOTE, 60, 255, 255, out, sizeof out) > 0);      /* the one-note STEP still goes */
    d = live(0);                                                                               /* a Digitone that showed it has the ops: a refused read is that request's */
    CHECK(jdl_step_edit(&d, 10, 0, 0, JDL_STEP_ADD, 60, 255, 255, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_STEP, 0, NULL, 0);
    CHECK(jdl_step_notes_read(&d, 11, 0, 0, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_STEP_NOTES, 2, NULL, 0);
    CHECK(d.chord_ok && d.lpcmd == JDL_LPCMD_YES && !d.notes_ok && jdl_is_live(&d));
}

/* STEPS' flags bit 2 is the step's mute (stock's trig mute): 0x0381 a note trig, 0x0385 the same muted */
static void test_steps_give_the_muted_bit(void)
{
    struct jdl d = live(0);
    uint8_t data[8 + 16 * 6] = {0}, out[64];
    struct jdl_page pg;
    CHECK(jdl_steps_read(&d, 10, 1, 0, out, sizeof out) > 0);
    data[0] = 1; data[2] = 1; data[3] = 16;
    for (unsigned i = 0; i < 16; i++) {
        data[8 + i * 6 + 0] = 0x03;
        data[8 + i * 6 + 1] = (i == 3 || i == 7) ? 0x85 : (i == 5 ? 0x84 : 0x81);          /* steps 3 and 7: trig, muted; 5: the bit with no trig; the rest: a trig */
        data[8 + i * 6 + 2] = 60;
    }
    reply_to(&d, d.seq, JDL_CMD_STEPS, 0, data, sizeof data);
    CHECK(jdl_take_page(&d, &pg) && pg.step[0].trig && !pg.step[0].muted && pg.step[3].trig && pg.step[3].muted && pg.step[7].muted && !pg.step[5].trig && pg.step[5].muted == 1);
}

/* STEP MUTE (75): the request, STEP's reply; a status 2 from a build without it turns it off, from a Digitone that has the lpcmd commands it is that write only (a step with no trig) */
static void test_step_mute_request_and_its_refusals(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    size_t n = jdl_step_mute(&d, 10, 2, 17, 1, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 6 && body[2] == JDL_CMD_STEP_MUTE && body[3] == 2 && body[4] == 17 && body[5] == 1 && d.mute_seq == d.seq);
    CHECK(jdl_step_mute(&d, 11, 16, 0, 1, out, sizeof out) == 0 && jdl_step_mute(&d, 11, 0, 128, 1, out, sizeof out) == 0 && jdl_step_mute(&d, 11, 0, 0, 2, out, sizeof out) == 0);
    {
        const uint8_t ans[4] = {2, 17, 1, 0};
        reply_to(&d, d.seq, JDL_CMD_STEP_MUTE, 0, ans, sizeof ans);
    }
    CHECK(d.lpcmd == JDL_LPCMD_YES && d.mute_ok && d.step_refused == 0);
    n = jdl_step_mute(&d, 12, 2, 18, 1, out, sizeof out);                                      /* a step with no trig: 2, that write only */
    reply_to(&d, d.seq, JDL_CMD_STEP_MUTE, 2, NULL, 0);
    CHECK(n > 0 && d.mute_ok && d.mute_refused == 1 && d.step_refused == 1 && jdl_is_live(&d));
    n = jdl_step_mute(&d, 13, 2, 18, 0, out, sizeof out);
    reply_to(&d, d.seq, JDL_CMD_STEP_MUTE, 5, NULL, 0);                                        /* queue full: that write only */
    CHECK(n > 0 && d.mute_ok && d.step_busy == 1);
    d = live(0);                                                                               /* a Digitone not known to have lpcmd: a refusal is "no STEP MUTE" for good */
    CHECK(jdl_step_mute(&d, 10, 2, 17, 1, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_STEP_MUTE, 2, NULL, 0);
    CHECK(!d.mute_ok && d.mute_refused == 0 && d.lpcmd == JDL_LPCMD_UNKNOWN && jdl_is_live(&d) && jdl_can_play(&d));
    CHECK(jdl_step_mute(&d, 11, 2, 17, 1, out, sizeof out) == 0);
    CHECK(jdl_step_edit(&d, 12, 2, 17, JDL_STEP_NOTE, 60, 255, 255, out, sizeof out) > 0 && d.chord_ok);   /* nothing else went with it */
    d = live(0);                                                                               /* a refused STEP NOTES read (the probe) takes it too */
    CHECK(jdl_step_notes_read(&d, 10, 0, 0, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_STEP_NOTES, 2, NULL, 0);
    CHECK(!d.mute_ok && jdl_step_mute(&d, 11, 2, 17, 1, out, sizeof out) == 0);
    d = live(0);
    reply_to(&d, 0, JDL_CMD_STEP_MUTE, 4, NULL, 0);                                            /* not live: live control's business */
    CHECK(d.mute_ok && !jdl_is_live(&d));
}

/* GRID SPEED (73): reads and sets, the answers (only a READ's is taken), the probe, and a build without it */
static void test_grid_speed_read_set_and_the_probe(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    struct jdl_grid g;
    const uint8_t at_1_8_pattern[4] = {3, 1, 4, 0}, at_1_32_track[4] = {3, 3, 0, 1}, other[4] = {3, 255, 3, 1};
    size_t n = jdl_probe_grid(&d, 10, 3, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[2] == JDL_CMD_GRID && body[3] == 3 && d.grid_probed);
    CHECK(jdl_probe_grid(&d, 11, 3, out, sizeof out) == 0);                           /* once per connection */
    CHECK(jdl_grid_read(&d, 12, 16, out, sizeof out) == 0 && jdl_grid_set(&d, 12, 16, 0, out, sizeof out) == 0 && jdl_grid_set(&d, 12, 0, 4, out, sizeof out) == 0);
    reply_to(&d, d.seq, JDL_CMD_GRID, 0, at_1_8_pattern, sizeof at_1_8_pattern);        /* the answer to the probe (a read): taken */
    CHECK(d.lpcmd == JDL_LPCMD_YES && jdl_take_grid(&d, &g) && g.track == 3 && g.grid == 1 && g.speed == 4 && g.mode == 0 && !jdl_take_grid(&d, &g));
    n = jdl_grid_set(&d, 13, 3, 2, out, sizeof out);                                   /* a set: track, grid */
    CHECK(n > 0 && request_body(out, n, body) == 5 && body[2] == JDL_CMD_GRID && body[3] == 3 && body[4] == 2);
    reply_to(&d, d.seq, JDL_CMD_GRID, 0, at_1_8_pattern, sizeof at_1_8_pattern);        /* its answer still shows the OLD value: not taken */
    CHECK(!jdl_take_grid(&d, &g));
    n = jdl_grid_read(&d, 14, 3, out, sizeof out);                                     /* so the host reads again */
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[3] == 3);
    reply_to(&d, d.seq, JDL_CMD_GRID, 0, at_1_32_track, sizeof at_1_32_track);
    CHECK(jdl_take_grid(&d, &g) && g.grid == 3 && g.speed == 0 && g.mode == 1);
    n = jdl_grid_read(&d, 15, 3, out, sizeof out);
    reply_to(&d, d.seq, JDL_CMD_GRID, 0, other, sizeof other);                          /* another speed: 255 */
    CHECK(jdl_take_grid(&d, &g) && g.grid == 255 && g.speed == 3 && n > 0);
    n = jdl_grid_read(&d, 16, 3, out, sizeof out);
    reply_to(&d, (uint16_t)(d.seq + 1u), JDL_CMD_GRID, 0, other, sizeof other);         /* not the read's number: not taken */
    reply_to(&d, d.seq, JDL_CMD_GRID, 0, other, 3);                                    /* short: dropped */
    {
        const uint8_t bad[4] = {3, 1, 4, 2};
        reply_to(&d, d.seq, JDL_CMD_GRID, 0, bad, sizeof bad);                         /* a mode that is neither: dropped */
    }
    CHECK(!jdl_take_grid(&d, &g) && jdl_is_live(&d));
    n = jdl_grid_set(&d, 17, 3, 0, out, sizeof out);
    reply_to(&d, d.seq, JDL_CMD_GRID, 5, NULL, 0);                                     /* queue full: that set only */
    CHECK(n > 0 && d.grid_busy == 1 && d.grid_ok && jdl_is_live(&d));
    n = jdl_grid_set(&d, 18, 3, 0, out, sizeof out);
    reply_to(&d, d.seq, JDL_CMD_GRID, 2, NULL, 0);                                     /* a Digitone that has the commands: a refusal is that request's */
    CHECK(n > 0 && d.grid_ok && d.grid_refused == 1 && d.lpcmd == JDL_LPCMD_YES && jdl_is_live(&d));
    reply_to(&d, d.seq, JDL_CMD_GRID, 7, NULL, 0);                                     /* REMOTE CONTROL off: the state's business */
    CHECK(d.grid_ok && d.state == JDL_REMOTE_OFF);
}

static void test_grid_speed_refused_by_an_older_build_takes_the_lpcmd_commands_with_it(void)
{
    struct jdl d = live(0);
    uint8_t out[64];
    CHECK(jdl_probe_grid(&d, 10, 0, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_GRID, 2, NULL, 0);                                     /* the probe is refused: no lpcmd on this Digitone */
    CHECK(d.lpcmd == JDL_LPCMD_NO && !d.grid_ok && !d.chord_ok && !d.notes_ok && !d.mute_ok && jdl_is_live(&d) && jdl_can_play(&d));
    CHECK(jdl_grid_read(&d, 11, 0, out, sizeof out) == 0 && jdl_grid_set(&d, 11, 0, 1, out, sizeof out) == 0 && jdl_step_notes_read(&d, 11, 0, 0, out, sizeof out) == 0);
    CHECK(jdl_step_mute(&d, 11, 0, 0, 1, out, sizeof out) == 0 && jdl_step_edit(&d, 11, 0, 0, JDL_STEP_ADD, 60, 255, 255, out, sizeof out) == 0);
    CHECK(jdl_step_edit(&d, 11, 0, 0, JDL_STEP_NOTE, 60, 255, 255, out, sizeof out) > 0 && jdl_steps_read(&d, 11, 0, 0, out, sizeof out) > 0);   /* the old commands go as ever */
    d = live(0);                                                                       /* a set refused before any probe answer: the same */
    CHECK(jdl_grid_set(&d, 10, 0, 1, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_GRID, 2, NULL, 0);
    CHECK(d.lpcmd == JDL_LPCMD_NO && !d.grid_ok && !d.chord_ok && !d.mute_ok && !d.notes_ok);
}

static void test_steps_need_live_control(void)
{
    struct jdl d;
    uint8_t out[64];
    jdl_init(&d);
    CHECK(jdl_steps_read(&d, 0, 0, 0, out, sizeof out) == 0 && jdl_step_edit(&d, 0, 0, 0, JDL_STEP_TRIG, 0, 255, 255, out, sizeof out) == 0);
}

static void test_a_refused_or_full_step_request_changes_nothing_else(void)
{
    struct jdl d = live(0);
    uint8_t out[64];
    CHECK(jdl_step_edit(&d, 10, 0, 0, JDL_STEP_TRIG, 0, 255, 255, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_STEP, 5, NULL, 0);                                           /* 16 writes already waiting */
    CHECK(d.step_busy == 1 && jdl_is_live(&d));
    reply_to(&d, d.seq, JDL_CMD_STEP, 2, NULL, 0);                                           /* refused */
    CHECK(d.step_refused == 1 && jdl_is_live(&d) && jdl_can_play(&d));
    reply_to(&d, d.seq, JDL_CMD_STEPS, 2, NULL, 0);                                          /* a page that does not exist */
    CHECK(d.step_refused == 2 && jdl_is_live(&d));
    reply_to(&d, d.seq, JDL_CMD_STEP, 4, NULL, 0);                                           /* live control itself ended: that is the state's business */
    CHECK(!jdl_is_live(&d));
}

static void test_a_message_for_the_digitones_screen(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[40];
    size_t n = jdl_message(&d, 10, "KEY C#", 10, out, sizeof out);
    CHECK(jdl_can_message(&d) && n > 0 && request_body(out, n, body) == 3 + 1 + 6 && body[2] == JDL_CMD_MESSAGE && body[3] == 10 && memcmp(body + 4, "KEY C#", 6) == 0);
    n = jdl_message(&d, 11, "TWENTY CHARACTERS 20", 0, out, sizeof out);          /* the longest: 20 characters, duration 0 = the Digitone's default */
    CHECK(n > 0 && request_body(out, n, body) == 3 + 1 + 20 && body[3] == 0 && memcmp(body + 4, "TWENTY CHARACTERS 20", 20) == 0);
    CHECK(jdl_message(&d, 12, "TWENTY ONE CHARACTERS", 0, out, sizeof out) == 0);   /* 21: the Digitone would refuse it */
    CHECK(jdl_message(&d, 12, "", 0, out, sizeof out) == 0 && jdl_message(&d, 12, NULL, 0, out, sizeof out) == 0);
    CHECK(jdl_message(&d, 12, "TAB\tHERE", 0, out, sizeof out) == 0 && jdl_message(&d, 12, "\xC3\xA9", 0, out, sizeof out) == 0);   /* outside 0x20..0x7e */
    CHECK(jdl_message(&d, 12, " ~", 0, out, sizeof out) > 0);                      /* the edges of the range are fine */
    CHECK(jdl_message(&d, 13, "SHORT", 5, out, 8) == 0);                           /* no room: nothing */
}

static void test_a_message_needs_live_control_and_a_digitone_that_has_it(void)
{
    struct jdl d;
    uint8_t out[64];
    jdl_init(&d);
    CHECK(!jdl_can_message(&d) && jdl_message(&d, 0, "HI", 0, out, sizeof out) == 0);   /* not live */
    d = live(0);
    CHECK(jdl_message(&d, 10, "HI", 0, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_MESSAGE, 0, NULL, 0);                                  /* shown: nothing changes */
    CHECK(jdl_can_message(&d) && jdl_is_live(&d));
    CHECK(jdl_message(&d, 20, "HI", 0, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_MESSAGE, 2, NULL, 0);                                  /* a Digitone build without MESSAGE (stage 4): never again */
    CHECK(!jdl_can_message(&d) && jdl_is_live(&d) && jdl_can_play(&d) && jdl_message(&d, 30, "HI", 0, out, sizeof out) == 0);
    d = live(0);
    CHECK(jdl_message(&d, 10, "HI", 0, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_MESSAGE, 4, NULL, 0);                                  /* the lease ran out: live control asked for again, MESSAGE not given up */
    CHECK(!jdl_is_live(&d) && d.msg_ok);
}

static void test_a_debug_log_line(void)
{
    struct jdl d;
    uint8_t out[JDL_DEBUG_SX_MAX], body[64], line[JDL_DEBUG_MAX + 1];
    size_t n;
    for (size_t i = 0; i < sizeof line; i++)
        line[i] = (uint8_t)(0xF0u + i);                                                /* binary: top bits set */
    CHECK(JDL_CMD_DEBUG_LOG != 77u);                                                    /* 77 is MOVE on the Digitone's link (a sample move) */
    jdl_init(&d);
    CHECK(!jdl_can_debug_log(&d) && jdl_debug_log(&d, 0, line, 4, out, sizeof out) == 0);   /* not live */
    d = live(0);
    n = jdl_debug_log(&d, 10, line, JDL_DEBUG_MAX, out, sizeof out);               /* the longest fits JDL_DEBUG_SX_MAX */
    CHECK(n > 0 && n <= JDL_DEBUG_SX_MAX && request_body(out, n, body) == 3 + JDL_DEBUG_MAX && body[2] == JDL_CMD_DEBUG_LOG && memcmp(body + 3, line, JDL_DEBUG_MAX) == 0);
    CHECK(jdl_debug_log(&d, 11, line, JDL_DEBUG_MAX + 1, out, sizeof out) == 0);   /* 41: the Digitone would refuse it */
    CHECK(jdl_debug_log(&d, 11, line, 0, out, sizeof out) == 0 && jdl_debug_log(&d, 11, NULL, 4, out, sizeof out) == 0);
    CHECK(jdl_debug_log(&d, 11, line, 4, out, 8) == 0);                            /* no room */
    CHECK(jdl_debug_log(&d, 12, line, 4, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_DEBUG_LOG, 0, NULL, 0);                               /* kept: nothing changes */
    CHECK(jdl_can_debug_log(&d) && jdl_is_live(&d));
    CHECK(jdl_debug_log(&d, 13, line, 4, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_DEBUG_LOG, 2, NULL, 0);                               /* a Digitone build without it: never again, live control stays */
    CHECK(!jdl_can_debug_log(&d) && jdl_is_live(&d) && jdl_can_message(&d) && jdl_debug_log(&d, 14, line, 4, out, sizeof out) == 0);
}

/* a MIXER answer: mute tracks 1 and 3, solo track 16, active track 5; track i: VOL 10 + i, PAN 64 + i, DEL 20 + i, REV 30 + i, CHR 40 + i, LEVEL 50 + i */
static size_t mixer_data(uint8_t *data)
{
    size_t k = 0;
    const uint32_t mute = 0x5u, solo = 0x8000u;
    for (int s = 24; s >= 0; s -= 8)
        data[k++] = (uint8_t)(mute >> s);
    for (int s = 24; s >= 0; s -= 8)
        data[k++] = (uint8_t)(solo >> s);
    data[k++] = 5;
    data[k++] = 16;
    for (uint8_t i = 0; i < 16; i++) {
        data[k++] = (uint8_t)(10 + i);
        data[k++] = (uint8_t)(64 + i);
        data[k++] = (uint8_t)(20 + i);
        data[k++] = (uint8_t)(30 + i);
        data[k++] = (uint8_t)(40 + i);
        data[k++] = (uint8_t)(50 + i);
    }
    return k;
}

static void test_reading_the_mixer(void)
{
    struct jdl d = live(0);
    struct jdl_mixer m;
    uint8_t out[64], body[32], data[110];
    size_t n = jdl_mixer_read(&d, 10, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 3 && body[2] == JDL_CMD_MIXER);               /* no arguments */
    CHECK(!jdl_take_mixer(&d, &m));
    CHECK(mixer_data(data) == 106);
    reply_to(&d, d.seq, JDL_CMD_MIXER, 0, data, 106);
    CHECK(jdl_take_mixer(&d, &m) && m.mute == 5u && m.solo == 0x8000u && m.active == 5);
    CHECK(m.t[0].vol == 10 && m.t[0].pan == 64 && m.t[0].del == 20 && m.t[0].rev == 30 && m.t[0].chr == 40 && m.t[0].level == 50);
    CHECK(m.t[15].vol == 25 && m.t[15].pan == 79 && m.t[15].level == 65);
    CHECK(!jdl_take_mixer(&d, &m) && jdl_is_live(&d));                                         /* taken once */
}

static void test_a_damaged_or_refused_mixer_answer_is_not_taken(void)
{
    struct jdl d = live(0);
    struct jdl_mixer m;
    uint8_t data[110];
    mixer_data(data);
    reply_to(&d, d.seq, JDL_CMD_MIXER, 0, data, 105);                                          /* one byte short */
    CHECK(!jdl_take_mixer(&d, &m));
    data[8] = 16;                                                                              /* an active track that does not exist */
    reply_to(&d, d.seq, JDL_CMD_MIXER, 0, data, 106);
    CHECK(!jdl_take_mixer(&d, &m));
    data[8] = 5;
    data[9] = 8;                                                                               /* a different number of tracks: not what this reads */
    reply_to(&d, d.seq, JDL_CMD_MIXER, 0, data, 106);
    CHECK(!jdl_take_mixer(&d, &m));
    reply_to(&d, d.seq, JDL_CMD_MIXER, 2, NULL, 0);                                            /* refused: live control itself is fine */
    CHECK(!jdl_take_mixer(&d, &m) && jdl_is_live(&d) && jdl_can_play(&d));
    reply_to(&d, d.seq, JDL_CMD_MIXER, 7, NULL, 0);                                            /* REMOTE CONTROL turned off: that is the state's business */
    CHECK(!jdl_is_live(&d));
}

static void test_no_mixer_read_unless_live(void)
{
    struct jdl d;
    uint8_t out[64];
    jdl_init(&d);
    CHECK(jdl_mixer_read(&d, 0, out, sizeof out) == 0);
}

/* a LIVE STATUS of protocol `proto` (so that SCALE knows whether the root bytes are there) */
static void status_of_protocol(struct jdl *d, uint8_t proto)
{
    uint8_t st[31] = {0};
    st[0] = proto;
    st[1] = 1;
    st[2] = 10;
    st[3] = 64;
    st[4] = 16;
    jdl_poll(d, 1000000, (uint8_t[64]){0}, 64);
    reply_to(d, d->seq, JDL_CMD_LIVE, 0, st, sizeof st);
}

static void test_reading_the_scale_with_the_cheap_poll(void)
{
    struct jdl d = live(0);
    struct jdl_scale s;
    uint8_t out[64], body[32], data[24];
    size_t n = jdl_scale_read(&d, 10, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 6 && body[2] == JDL_CMD_SCALE && body[3] == 255 && body[4] == 35 && body[5] == 1);   /* the active track, the last name, short */
    CHECK(!jdl_take_scale(&d, &s));
    status_of_protocol(&d, 4);                                                   /* stage 5: no root bytes */
    data[0] = 0; data[1] = 6; data[2] = 1; data[3] = 36; data[4] = 35; data[5] = 1;
    data[6] = 5; data[7] = 'L'; data[8] = 'o'; data[9] = 'c'; data[10] = 'r'; data[11] = '.';   /* names from data[6]: a length byte, not a root */
    reply_to(&d, d.seq, JDL_CMD_SCALE, 0, data, 12);
    CHECK(jdl_take_scale(&d, &s) && s.track == 0 && s.index == 6 && s.per_track == 1 && !s.has_root);
    CHECK(!jdl_take_scale(&d, &s) && jdl_is_live(&d));                           /* taken once */
}

static void test_the_root_comes_with_protocol_five(void)
{
    struct jdl d = live(0);
    struct jdl_scale s;
    uint8_t data[24];
    status_of_protocol(&d, 5);
    data[0] = 3; data[1] = 20; data[2] = 0; data[3] = 36; data[4] = 35; data[5] = 1;
    data[6] = 9; data[7] = 2;                                                    /* root A, key mode 2; the name follows from data[8] */
    data[8] = 4; data[9] = 'T'; data[10] = 'e'; data[11] = 's'; data[12] = 't';
    reply_to(&d, d.seq, JDL_CMD_SCALE, 0, data, 13);
    CHECK(jdl_take_scale(&d, &s) && s.index == 20 && s.per_track == 0 && s.has_root && s.root == 9 && s.key_mode == 2);
    data[6] = 12;                                                                /* a root that does not exist: not taken as one */
    reply_to(&d, d.seq, JDL_CMD_SCALE, 0, data, 13);
    CHECK(jdl_take_scale(&d, &s) && !s.has_root);
    reply_to(&d, d.seq, JDL_CMD_SCALE, 0, data, 7);                              /* the header only, no root bytes at all: the scale still counts */
    CHECK(jdl_take_scale(&d, &s) && s.index == 20 && !s.has_root);
}

static void test_a_damaged_or_refused_scale_answer(void)
{
    struct jdl d = live(0);
    struct jdl_scale s;
    uint8_t data[24] = {0, 36, 0, 36, 35, 1, 0, 0};
    reply_to(&d, d.seq, JDL_CMD_SCALE, 0, data, 5);                              /* shorter than its header */
    CHECK(!jdl_take_scale(&d, &s));
    reply_to(&d, d.seq, JDL_CMD_SCALE, 0, data, 8);                              /* a scale index of 36: not one */
    CHECK(!jdl_take_scale(&d, &s));
    reply_to(&d, d.seq, JDL_CMD_SCALE, 2, NULL, 0);                              /* a build without SCALE: it is not asked again, live control is fine */
    CHECK(!d.scale_ok && jdl_is_live(&d) && jdl_can_play(&d));
    CHECK(jdl_scale_read(&d, 1, (uint8_t[64]){0}, 64) == 0);
}

static void test_setting_the_scale(void)
{
    struct jdl d = live(0);
    struct jdl_scale s;
    uint8_t out[64], body[32], data[8];
    size_t n = jdl_scale_set(&d, 10, 11, 9, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 6 && body[2] == JDL_CMD_SCALE_SET && body[3] == 255 && body[4] == 11 && body[5] == 9);   /* the active track, scale 11, root A */
    n = jdl_scale_set(&d, 11, 0, JDL_ROOT_UNCHANGED, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 6 && body[4] == 0 && body[5] == 255);   /* Chromatic, the root as it is */
    CHECK(jdl_scale_set(&d, 12, 36, 0, out, sizeof out) == 0);                   /* what the Digitone would refuse is not sent */
    CHECK(jdl_scale_set(&d, 12, 5, 12, out, sizeof out) == 0);
    CHECK(jdl_scale_set(&d, 12, 5, 254, out, sizeof out) == 0);
    data[0] = 0; data[1] = 11; data[2] = 9;
    reply_to(&d, d.seq, JDL_CMD_SCALE_SET, 0, data, 3);                          /* its answer: scale 11, root 9 */
    CHECK(jdl_take_scale(&d, &s) && s.index == 11 && s.has_root && s.root == 9);
    reply_to(&d, d.seq, JDL_CMD_SCALE_SET, 2, NULL, 0);                          /* an older build: no more writes, nothing else changes */
    CHECK(!d.scale_set_ok && d.scale_ok && jdl_is_live(&d));
    CHECK(jdl_scale_set(&d, 20, 1, 0, out, sizeof out) == 0);
}

static void test_a_refused_write_on_a_build_that_has_scale_set_is_not_the_end_of_it(void)
{
    struct jdl d = live(0);
    uint8_t out[64];
    status_of_protocol(&d, 5);                                                   /* stage 6: SCALE SET exists */
    CHECK(jdl_scale_set(&d, 10, 3, 0, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_SCALE_SET, 2, NULL, 0);                          /* refused: the screen shows a pattern that is not the playing one */
    CHECK(d.scale_set_ok && d.scale_set_refused == 1 && jdl_is_live(&d));
    CHECK(jdl_scale_set(&d, 20, 4, 0, out, sizeof out) > 0);                     /* the next write may still go */
    reply_to(&d, d.seq, JDL_CMD_SCALE_SET, 2, NULL, 0);
    CHECK(d.scale_set_ok && d.scale_set_refused == 2);
    d = live(0);
    status_of_protocol(&d, 4);                                                   /* stage 5: no SCALE SET: status 2 means that */
    reply_to(&d, d.seq, JDL_CMD_SCALE_SET, 2, NULL, 0);
    CHECK(!d.scale_set_ok && d.scale_set_refused == 0);
}

static void test_setting_a_mixer_value_and_the_mute_mask(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    size_t n = jdl_mixer_set(&d, 10, 3, JDL_MIX_PAN, 100, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 6 && body[2] == JDL_CMD_MIXER_SET && body[3] == 3 && body[4] == 1 && body[5] == 100);
    n = jdl_mixer_set(&d, 11, 255, JDL_MIX_LEVEL, 0, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 6 && body[3] == 255 && body[4] == 5 && body[5] == 0);       /* the active track, LEVEL, 0 */
    CHECK(jdl_mixer_set(&d, 12, 16, JDL_MIX_VOL, 1, out, sizeof out) == 0);                                  /* what the Digitone would refuse is not sent */
    CHECK(jdl_mixer_set(&d, 12, 0, (enum jdl_mix_param)6, 1, out, sizeof out) == 0);
    CHECK(jdl_mixer_set(&d, 12, 0, JDL_MIX_VOL, 128, out, sizeof out) == 0);
    n = jdl_mute_set(&d, 13, 0, 0x8005u, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 6 && body[2] == JDL_CMD_MUTE_SET && body[3] == 0 && body[4] == 0x80 && body[5] == 0x05);   /* mute, tracks 1, 3 and 16 */
    n = jdl_mute_set(&d, 14, 1, 0, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 6 && body[3] == 1 && body[4] == 0 && body[5] == 0);          /* solo: no track */
    CHECK(jdl_mute_set(&d, 15, 2, 1, out, sizeof out) == 0);
    CHECK(jdl_mixer_set(&d, 16, 0, JDL_MIX_VOL, 5, out, 8) == 0);                                            /* no room: nothing */
    /* LIVE ERASE (44 sub 3, a u16 mask of tracks, big-endian; the Digitone's own answer to the Delete button, dn2-wishes) */
    n = jdl_erase(&d, 17, 1u << 5, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 6 && body[2] == JDL_CMD_LIVE && body[3] == 3 && body[4] == 0x00 && body[5] == 0x20);   /* track 6 */
    n = jdl_erase(&d, 18, 1u << 15, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 6 && body[3] == 3 && body[4] == 0x80 && body[5] == 0x00);   /* track 16 */
    n = jdl_erase(&d, 19, 0, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 6 && body[3] == 3 && body[4] == 0 && body[5] == 0);          /* let go: all off */
    CHECK(jdl_erase(&d, 20, 1, out, 8) == 0);                                                                /* no room: nothing */
}

static void test_erase_needs_live_control(void)
{
    struct jdl d;
    uint8_t out[64];
    jdl_init(&d);
    CHECK(jdl_erase(&d, 1, 1, out, sizeof out) == 0);              /* not live: nothing is sent */
}

static void test_the_mixer_writes_stop_on_a_build_without_them_but_not_on_one_that_has_them(void)
{
    struct jdl d = live(0);
    uint8_t out[64];
    status_of_protocol(&d, 4);                                                   /* stage 5: no mixer writes */
    CHECK(jdl_mixer_set(&d, 10, 0, JDL_MIX_VOL, 5, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_MIXER_SET, 2, NULL, 0);
    CHECK(!d.mix_set_ok && d.mix_set_refused == 0 && jdl_is_live(&d));
    CHECK(jdl_mixer_set(&d, 11, 0, JDL_MIX_VOL, 5, out, sizeof out) == 0 && jdl_mute_set(&d, 11, 0, 1, out, sizeof out) == 0);   /* neither goes any more */
    d = live(0);
    status_of_protocol(&d, 5);                                                   /* stage 6 */
    CHECK(jdl_mute_set(&d, 10, 0, 1, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_MUTE_SET, 5, NULL, 0);                           /* 16 writes waiting: this one refused */
    CHECK(d.mix_set_ok && d.mix_set_refused == 1);
    reply_to(&d, d.seq, JDL_CMD_MIXER_SET, 2, NULL, 0);                          /* refused at the pass */
    CHECK(d.mix_set_ok && d.mix_set_refused == 2 && jdl_is_live(&d));
    reply_to(&d, d.seq, JDL_CMD_MIXER_SET, 0, NULL, 0);                          /* done */
    CHECK(d.mix_set_ok && d.mix_set_refused == 2);
}

/* RECORD (58, dn2-wishes stage 7): the request, the refusals that do not end live control, and the record byte of LIVE STATUS protocol 6 (73 bytes, byte 72) */
static void test_record(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[16], st[73] = {0};
    size_t n;
    n = jdl_record(&d, 10, 1, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[2] == JDL_CMD_RECORD && body[3] == 1);              /* arm */
    n = jdl_record(&d, 11, 0, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[3] == 0);                                           /* off */
    n = jdl_record(&d, 12, 255, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[3] == 255);                                         /* read */
    CHECK(jdl_record(&d, 13, 2, out, sizeof out) == 0);                                                        /* a value the Digitone would refuse */
    CHECK(jdl_record(&d, 14, 1, out, 4) == 0);                                                                 /* no room: nothing */
    reply_to(&d, d.seq, JDL_CMD_RECORD, 6, NULL, 0);                                                           /* GRID or STEP RECORDING is on */
    CHECK(d.record_ok && d.record_busy == 1 && jdl_is_live(&d));
    reply_to(&d, d.seq, JDL_CMD_RECORD, 0, (uint8_t[]){1}, 1);                                                 /* the value asked */
    CHECK(d.record_ok && d.record_busy == 1 && jdl_is_live(&d));
    reply_to(&d, d.seq, JDL_CMD_RECORD, 2, NULL, 0);                                                           /* a build without RECORD */
    CHECK(!d.record_ok && jdl_is_live(&d));                                                                    /* live control is fine */
    CHECK(jdl_record(&d, 20, 1, out, sizeof out) == 0);                                                        /* none is sent any more */
    d = live(0);
    status_of_protocol(&d, 5);
    CHECK(!d.st.rec_valid && d.st.rec_bits == 0);                                                              /* protocol 5: no record byte */
    st[0] = 6;
    st[1] = 1;
    st[2] = 10;
    st[72] = JDL_REC_ARMED | JDL_REC_GRID;
    jdl_poll(&d, 2000000, (uint8_t[64]){0}, 64);
    reply_to(&d, d.seq, JDL_CMD_LIVE, 0, st, sizeof st);
    CHECK(d.st.proto == 6 && d.st.rec_valid && d.st.rec_bits == (JDL_REC_ARMED | JDL_REC_GRID));
    st[72] = JDL_REC_RECORDING;
    jdl_poll(&d, 3000000, (uint8_t[64]){0}, 64);
    reply_to(&d, d.seq, JDL_CMD_LIVE, 0, st, sizeof st);
    CHECK(d.st.rec_valid && d.st.rec_bits == JDL_REC_RECORDING);
    st[0] = 6;
    jdl_poll(&d, 4000000, (uint8_t[64]){0}, 64);
    reply_to(&d, d.seq, JDL_CMD_LIVE, 0, st, 72);                                                              /* a protocol 6 answer too short for the byte */
    CHECK(!d.st.rec_valid);
    d = live(0);
    jdl_init(&d);
    CHECK(jdl_record(&d, 1, 1, out, sizeof out) == 0);                                                         /* not live: nothing */
}

/* PATTERNS (51, the Digitone's stage 4): the request per bank or for the playing pattern's bank, the answer, a damaged one, a build without it */
static void test_reading_the_patterns(void)
{
    struct jdl d = live(0);
    struct jdl_patterns p;
    uint8_t out[64], body[16];
    size_t n = jdl_patterns_read(&d, 10, 3, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[2] == JDL_CMD_PATTERNS && body[3] == 3);            /* bank D */
    n = jdl_patterns_read(&d, 11, JDL_BANK_PLAYING, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[3] == 255);                                         /* the playing pattern's bank */
    CHECK(jdl_patterns_read(&d, 12, 8, out, sizeof out) == 0);                                                 /* no bank I */
    CHECK(!jdl_take_patterns(&d, &p));
    reply_to(&d, d.seq, JDL_CMD_PATTERNS, 0, (uint8_t[]){2, 37, 0x80, 0x21}, 4);                                /* bank C, C06 playing, C01 C06 C16 hold trigs */
    CHECK(jdl_take_patterns(&d, &p) && p.bank == 2 && p.playing == 37 && p.mask == 0x8021u);
    CHECK(!jdl_take_patterns(&d, &p));                                                                         /* taken once */
    reply_to(&d, d.seq, JDL_CMD_PATTERNS, 0, (uint8_t[]){2, 37, 0x80}, 3);                                     /* one byte short */
    reply_to(&d, d.seq, JDL_CMD_PATTERNS, 0, (uint8_t[]){8, 37, 0, 0}, 4);                                     /* a bank that does not exist */
    reply_to(&d, d.seq, JDL_CMD_PATTERNS, 0, (uint8_t[]){2, 128, 0, 0}, 4);                                    /* a pattern that does not exist */
    CHECK(!jdl_take_patterns(&d, &p));
    reply_to(&d, d.seq, JDL_CMD_PATTERNS, 2, NULL, 0);                                                         /* refused: that read stops, live control is fine */
    CHECK(!d.patterns_ok && jdl_is_live(&d) && jdl_can_play(&d) && d.pattern_ok);
    CHECK(jdl_patterns_read(&d, 20, 0, out, sizeof out) == 0);
    jdl_init(&d);
    CHECK(jdl_patterns_read(&d, 1, 0, out, sizeof out) == 0);                                                  /* not live: nothing */
}

/* PATTERN (60, provisional): cue, jump, read; the answer; the refusal of a build without it (as RECORD's) */
static void test_selecting_a_pattern(void)
{
    struct jdl d = live(0);
    struct jdl_pattern p;
    uint8_t out[64], body[16];
    size_t n = jdl_pattern(&d, 10, 17, JDL_PATTERN_CUE, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 5 && body[2] == JDL_CMD_PATTERN && body[3] == 17 && body[4] == 0);   /* B02, cued */
    n = jdl_pattern(&d, 11, 127, JDL_PATTERN_JUMP, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 5 && body[3] == 127 && body[4] == 1);
    n = jdl_pattern(&d, 12, 99, JDL_PATTERN_READ, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 5 && body[3] == 0 && body[4] == 255);                         /* a read: the pattern byte is 0 */
    CHECK(jdl_pattern(&d, 13, 128, JDL_PATTERN_CUE, out, sizeof out) == 0 && jdl_pattern(&d, 13, 1, 2, out, sizeof out) == 0);   /* what the Digitone would refuse */
    reply_to(&d, d.seq, JDL_CMD_PATTERN, 0, (uint8_t[]){5, 17}, 2);
    CHECK(jdl_take_pattern(&d, &p) && p.playing == 5 && p.next == 17 && !jdl_take_pattern(&d, &p));
    reply_to(&d, d.seq, JDL_CMD_PATTERN, 0, (uint8_t[]){17, 255}, 2);                                          /* nothing cued */
    CHECK(jdl_take_pattern(&d, &p) && p.playing == 17 && p.next == JDL_NO_PATTERN);
    reply_to(&d, d.seq, JDL_CMD_PATTERN, 0, (uint8_t[]){17, 200}, 2);                                          /* damaged: not taken */
    reply_to(&d, d.seq, JDL_CMD_PATTERN, 0, (uint8_t[]){17}, 1);
    CHECK(!jdl_take_pattern(&d, &p));
    reply_to(&d, d.seq, JDL_CMD_PATTERN, 2, NULL, 0);                                                          /* a build without PATTERN */
    CHECK(!d.pattern_ok && d.patterns_ok && jdl_is_live(&d));                                                  /* live control and the reads go on */
    CHECK(jdl_pattern(&d, 20, 3, JDL_PATTERN_CUE, out, sizeof out) == 0 && jdl_patterns_read(&d, 20, 0, out, sizeof out) > 0);
    jdl_init(&d);                                                                                              /* live control asked for afresh: tried again */
    CHECK(d.pattern_ok && jdl_pattern(&d, 21, 3, JDL_PATTERN_CUE, out, sizeof out) == 0);                      /* (not live yet) */
}

/* TRANSPORT (61, stage 8, provisional): the ops, the answer, the probe once per connection, the refusal (as RECORD's) */
static void test_transport(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[16];
    size_t n = jdl_transport(&d, 10, JDL_TR_PLAY, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[2] == JDL_CMD_TRANSPORT && body[3] == 1);
    n = jdl_transport(&d, 11, JDL_TR_STOP, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[3] == 0);
    n = jdl_transport(&d, 12, JDL_TR_PAUSE, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[3] == 2);
    CHECK(jdl_transport(&d, 13, 3, out, sizeof out) == 0);                                                     /* no op 3 */
    CHECK(jdl_take_transport(&d) == -1);
    reply_to(&d, d.seq, JDL_CMD_TRANSPORT, 0, (uint8_t[]){JDL_TR_PAUSED}, 1);
    CHECK(jdl_take_transport(&d) == JDL_TR_PAUSED && jdl_take_transport(&d) == -1);                           /* once */
    reply_to(&d, d.seq, JDL_CMD_TRANSPORT, 0, (uint8_t[]){7}, 1);                                              /* not a state */
    CHECK(jdl_take_transport(&d) == -1);
    n = jdl_probe_transport(&d, 20, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[3] == 255 && jdl_probe_transport(&d, 21, out, sizeof out) == 0);   /* a read, once */
    reply_to(&d, d.seq, JDL_CMD_TRANSPORT, 2, NULL, 0);                                                        /* a build without it */
    CHECK(!d.transport_ok && jdl_is_live(&d) && jdl_transport(&d, 30, JDL_TR_PLAY, out, sizeof out) == 0);
    jdl_init(&d);
    CHECK(d.transport_ok && !d.transport_probed && jdl_probe_transport(&d, 1, out, sizeof out) == 0);          /* afresh, but not before live */
}

/* CHAIN (59, stage 8, provisional): SET's bytes (2..64 patterns, the longest request there is), CLEAR, READ, the answer, a full queue, a build without it */
static void test_chain(void)
{
    struct jdl d = live(0);
    struct jdl_chain c;
    uint8_t out[128], body[96], pats[JDL_CHAIN_MAX + 1], data[JDL_CHAIN_HEAD + 3];
    size_t n = jdl_chain_set(&d, 10, (const uint8_t[]){0, 17, 127}, 3, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 8 && body[2] == JDL_CMD_CHAIN && body[3] == 0 && body[4] == 3 && body[5] == 0 && body[6] == 17 && body[7] == 127);
    for (unsigned i = 0; i <= JDL_CHAIN_MAX; i++)
        pats[i] = (uint8_t)i;
    n = jdl_chain_set(&d, 11, pats, JDL_CHAIN_MAX, out, sizeof out);                                           /* 64: 66 argument bytes */
    CHECK(n > 0 && n <= 96u && request_body(out, n, body) == 3u + 2u + JDL_CHAIN_MAX && body[4] == 64 && body[3 + 2 + 63] == 63);
    CHECK(jdl_chain_set(&d, 12, pats, JDL_CHAIN_MAX + 1u, out, sizeof out) == 0 && jdl_chain_set(&d, 12, pats, 1, out, sizeof out) == 0);   /* 2..64 only */
    pats[1] = 128;
    CHECK(jdl_chain_set(&d, 12, pats, 2, out, sizeof out) == 0);                                               /* no pattern 128 */
    n = jdl_chain_clear(&d, 13, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[3] == 1);
    n = jdl_chain_read(&d, 14, 8, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 5 && body[3] == 255 && body[4] == 8);
    data[0] = 1;                                                                                               /* mode 1, 5 patterns, at the 2nd (position 1), from the 1st: 3 of them */
    data[1] = 0;
    data[2] = 5;
    data[3] = 0;
    data[4] = 1;
    data[5] = 0;
    data[6] = 3;
    data[7] = 4;
    data[8] = 9;
    data[9] = 120;
    reply_to(&d, d.seq, JDL_CMD_CHAIN, 0, data, sizeof data);
    CHECK(jdl_take_chain(&d, &c) && c.mode == 1 && c.count == 5 && c.pos == 1 && c.first == 0 && c.k == 3 && !jdl_take_chain(&d, &c));
    CHECK(c.member[0] == 0x10 && c.member[1] == 0x02 && c.member[15] == 0x01);                                  /* patterns 4, 9, 120 */
    reply_to(&d, d.seq, JDL_CMD_CHAIN, 0, data, sizeof data - 1u);                                             /* k says 3, 2 are there */
    CHECK(!jdl_take_chain(&d, &c));
    reply_to(&d, d.seq, JDL_CMD_CHAIN, 5, NULL, 0);                                                            /* the queue is full: that request only */
    CHECK(d.chain_ok && d.chain_busy == 1 && jdl_is_live(&d));
    reply_to(&d, d.seq, JDL_CMD_CHAIN, 2, NULL, 0);                                                            /* a build without CHAIN */
    CHECK(!d.chain_ok && jdl_is_live(&d) && jdl_chain_read(&d, 20, 0, out, sizeof out) == 0 && jdl_chain_clear(&d, 20, out, sizeof out) == 0);
}

/* PATTERN's stage-8 answer: playing, next (255 = the same), mode, running, jump armed */
static void test_the_pattern_answer_of_stage_8(void)
{
    struct jdl d = live(0);
    struct jdl_pattern p;
    reply_to(&d, d.seq, JDL_CMD_PATTERN, 0, (uint8_t[]){5, 255, 2, 1, 1}, 5);
    CHECK(jdl_take_pattern(&d, &p) && p.playing == 5 && p.next == JDL_NO_PATTERN && p.mode == 2 && p.running == 1 && p.armed == 1);
}

/* a LIVE STATUS of protocol `proto`, `len` bytes, with the protocol-7 bytes filled */
static void status7(struct jdl *d, uint32_t t, uint8_t proto, size_t len)
{
    uint8_t st[JDL_P7_COUNTERS_BYTES] = {0};
    st[0] = proto;
    st[1] = 1;
    st[2] = 10;
    st[72] = JDL_REC_ARMED;
    st[73] = JDL_TR_PLAYING;           /* transport */
    st[74] = 37;                       /* playing C06 */
    st[75] = 40;                       /* next C09 */
    st[76] = 1;                        /* mode */
    st[78] = 4;                        /* chain count 4 */
    st[80] = 2;                        /* chain position 2 */
    st[84] = 9;                        /* writes applied 9 */
    st[88] = 1;                        /* refused 1 */
    jdl_poll(d, t, (uint8_t[64]){0}, 64);
    reply_to(d, d->seq, JDL_CMD_LIVE, 0, st, len);
}

/* LIVE STATUS protocol 7 (stage 8, provisional): the 73 bytes, then transport, playing, next, mode, chain count and position, two counters; 5 and 6 as before; the status asked
 * every 250 ms once it says 7 */
static void test_the_status_of_protocol_7(void)
{
    struct jdl d = live(0);
    struct jdl_live7 s;
    uint8_t out[64];
    status7(&d, 5000, 7, JDL_P7_COUNTERS_BYTES);
    CHECK(d.st.proto == 7 && d.st.rec_valid && d.st.rec_bits == JDL_REC_ARMED);                               /* protocol 6's byte as before */
    CHECK(jdl_take_live7(&d, &s) && !jdl_take_live7(&d, &s));
    CHECK(s.transport == JDL_TR_PLAYING && s.playing == 37 && s.next == 40 && s.mode == 1 && s.chain_count == 4 && s.chain_pos == 2);
    CHECK(s.counters && s.applied == 9 && s.refused == 1);
    status7(&d, 10000, 7, JDL_P7_BYTES);                                                                       /* without the counters */
    CHECK(jdl_take_live7(&d, &s) && !s.counters && s.chain_count == 4);
    status7(&d, 15000, 7, JDL_P7_BYTES - 1u);                                                                  /* too short for the chain position: no protocol-7 part */
    CHECK(!d.st.p7_valid && !jdl_take_live7(&d, &s) && d.st.rec_valid);
    status7(&d, 20000, 6, JDL_P7_COUNTERS_BYTES);                                                              /* protocol 6, long: the bytes are not read */
    CHECK(!d.st.p7_valid && !jdl_take_live7(&d, &s) && d.st.rec_valid);
    CHECK(jdl_poll(&d, 20000 + JDL_STATUS_FAST_MS, out, sizeof out) == 0);                                     /* protocol 6: every 4 s */
    status7(&d, 30000, 7, JDL_P7_BYTES);
    CHECK(jdl_poll(&d, 30000 + JDL_STATUS_FAST_MS - 1u, out, sizeof out) == 0);
    CHECK(jdl_poll(&d, 30000 + JDL_STATUS_FAST_MS, out, sizeof out) > 0);                                      /* protocol 7: every 250 ms */
    jdl_pattern(&d, 30000 + 2u * JDL_STATUS_FAST_MS - 10u, 1, JDL_PATTERN_CUE, out, sizeof out);               /* (another request does not delay it) */
    CHECK(jdl_poll(&d, 30000 + 2u * JDL_STATUS_FAST_MS, out, sizeof out) > 0);
}

static void test_the_scale_needs_live_control(void)
{
    struct jdl d;
    uint8_t out[64];
    jdl_init(&d);
    CHECK(jdl_scale_read(&d, 0, out, sizeof out) == 0 && jdl_scale_set(&d, 0, 1, 0, out, sizeof out) == 0);
}

/* the loop selector's PAGES (67, provisional): `u8 mask` -> `u8 mask`; the mask also trails STEPS (byte 104) and LIVE STATUS (byte 116 of 117); an old build sends neither: mask 0 */
static void test_pages_request_and_answer(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32], m = 0;
    size_t n = jdl_pages(&d, 10, 0x06, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 4 && body[2] == JDL_CMD_PAGES && body[3] == 0x06);
    CHECK(JDL_CMD_PAGES == 67u && jdl_pages(&d, 11, 0, out, sizeof out) > 0);                  /* mask 0 clears the loop */
    CHECK(jdl_pages(&d, 12, 0x10, out, sizeof out) > 0);                                        /* a full u8 is sent (jank only asks for pages it knows) */
    CHECK(!jdl_take_pages(&d, &m));
    reply_to(&d, d.seq, JDL_CMD_PAGES, 0, (const uint8_t[]){0x06}, 1);
    CHECK(jdl_take_pages(&d, &m) && m == 0x06 && !jdl_take_pages(&d, &m));                     /* taken once */
    reply_to(&d, d.seq, JDL_CMD_PAGES, 5, NULL, 0);                                            /* queue full: that request only */
    CHECK(d.pages_busy == 1 && d.pages_ok && jdl_is_live(&d) && !jdl_take_pages(&d, &m));
    reply_to(&d, d.seq, JDL_CMD_PAGES, 2, NULL, 0);                                            /* a build without PAGES: once, then none */
    CHECK(!d.pages_ok && jdl_is_live(&d) && jdl_pages(&d, 20, 1, out, sizeof out) == 0);
}

static void test_pages_need_live_control(void)
{
    struct jdl d;
    uint8_t out[64];
    jdl_init(&d);
    CHECK(jdl_pages(&d, 0, 1, out, sizeof out) == 0);
}

static void test_the_loop_mask_trails_steps_and_an_old_build_sends_none(void)
{
    struct jdl d = live(0);
    struct jdl_page pg;
    uint8_t data[110], trigs[16] = {0}, out[64];
    size_t k = steps_data(data, 2, 0, 4, 64, trigs);
    jdl_steps_read(&d, 10, 2, 0, out, sizeof out);
    CHECK(k == 104u);
    reply_to(&d, d.seq, JDL_CMD_STEPS, 0, data, k);                                            /* an old build: 104 bytes, no mask */
    CHECK(jdl_take_page(&d, &pg) && pg.loop_mask == 0 && pg.pages == 4);
    data[k] = 0x06;
    reply_to(&d, d.seq, JDL_CMD_STEPS, 0, data, k + 1u);                                       /* a new one: the byte after the steps */
    CHECK(jdl_take_page(&d, &pg) && pg.loop_mask == 0x06 && pg.step[15].note == 55 && pg.length == 64);   /* (the steps are where they were) */
    data[k] = 0xF3;
    reply_to(&d, d.seq, JDL_CMD_STEPS, 0, data, k + 1u);                                       /* kept as reported: a full u8 */
    CHECK(jdl_take_page(&d, &pg) && pg.loop_mask == 0xF3);
}

static void test_the_loop_mask_in_live_status(void)
{
    struct jdl d = live(0);
    struct jdl_live7 s;
    uint8_t st[JDL_LOOP_STATUS_BYTES] = {0};
    st[0] = 9;
    st[1] = 1;
    st[2] = 10;
    st[73] = JDL_TR_PLAYING;
    st[JDL_LOOP_BYTE] = 0xC4;
    jdl_poll(&d, 5000, (uint8_t[64]){0}, 64);
    reply_to(&d, d.seq, JDL_CMD_LIVE, 0, st, JDL_LOOP_STATUS_BYTES);
    CHECK(jdl_take_live7(&d, &s) && s.counters && s.loop_valid && s.loop_mask == 0xC4);   /* a full u8: 8 pages */
    jdl_poll(&d, 10000, (uint8_t[64]){0}, 64);
    reply_to(&d, d.seq, JDL_CMD_LIVE, 0, st, JDL_LOOP_STATUS_BYTES - 1u);                       /* protocol 8's 116 bytes: no mask, 0 */
    CHECK(jdl_take_live7(&d, &s) && s.counters && !s.loop_valid && s.loop_mask == 0);
}

/* LOOP (68) and LENGTH (69), the loop selector v2 (steps): requests, echoes, refusals; STEPS grows to 107 bytes, LIVE STATUS to protocol 10's 119 */
static void test_loop_request_and_answer_in_steps(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32], s = 0, l = 0;
    size_t n = jdl_loop(&d, 10, 16, 32, out, sizeof out);
    CHECK(JDL_CMD_LOOP == 68u && n > 0 && request_body(out, n, body) == 5 && body[2] == JDL_CMD_LOOP && body[3] == 16 && body[4] == 32);
    CHECK(jdl_loop(&d, 11, 0, 0, out, sizeof out) > 0);                                        /* len 0 clears the loop */
    CHECK(jdl_loop(&d, 12, 127, 1, out, sizeof out) > 0 && jdl_loop(&d, 13, 0, 128, out, sizeof out) > 0 && jdl_loop(&d, 13, 64, 64, out, sizeof out) > 0);
    CHECK(jdl_loop(&d, 14, 128, 1, out, sizeof out) == 0 && jdl_loop(&d, 14, 0, 129, out, sizeof out) == 0 && jdl_loop(&d, 14, 100, 64, out, sizeof out) == 0);   /* what the Digitone would refuse */
    CHECK(!jdl_take_loop(&d, &s, &l));
    reply_to(&d, d.seq, JDL_CMD_LOOP, 0, (const uint8_t[]){16, 32}, 2);
    CHECK(jdl_take_loop(&d, &s, &l) && s == 16 && l == 32 && !jdl_take_loop(&d, &s, &l));      /* taken once */
    reply_to(&d, d.seq, JDL_CMD_LOOP, 5, NULL, 0);                                             /* queue full: that request only */
    CHECK(d.loop_busy == 1 && d.loop_ok && jdl_is_live(&d) && !jdl_take_loop(&d, &s, &l));
    reply_to(&d, d.seq, JDL_CMD_LOOP, 4, NULL, 0);                                             /* live control off: not a build without LOOP */
    CHECK(d.loop_ok);
    reply_to(&d, d.seq, JDL_CMD_LOOP, 2, NULL, 0);                                             /* a build without LOOP: once, then none */
    CHECK(!d.loop_ok && jdl_loop(&d, 20, 1, 1, out, sizeof out) == 0 && d.length_ok);
}

static void test_length_request_and_answer(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32], t = 0, l = 0;
    size_t n = jdl_length(&d, 10, JDL_LENGTH_ALL, 48, out, sizeof out);
    CHECK(JDL_CMD_LENGTH == 69u && n > 0 && request_body(out, n, body) == 5 && body[2] == JDL_CMD_LENGTH && body[3] == 255 && body[4] == 48);
    CHECK(jdl_length(&d, 11, 15, 128, out, sizeof out) > 0 && jdl_length(&d, 12, 0, 1, out, sizeof out) > 0);
    CHECK(jdl_length(&d, 13, 16, 48, out, sizeof out) == 0 && jdl_length(&d, 13, 0, 0, out, sizeof out) == 0 && jdl_length(&d, 13, 0, 129, out, sizeof out) == 0);
    reply_to(&d, d.seq, JDL_CMD_LENGTH, 0, (const uint8_t[]){255, 48}, 2);
    CHECK(jdl_take_length(&d, &t, &l) && t == 255 && l == 48 && !jdl_take_length(&d, &t, &l));
    reply_to(&d, d.seq, JDL_CMD_LENGTH, 5, NULL, 0);
    CHECK(d.length_busy == 1 && d.length_ok);
    reply_to(&d, d.seq, JDL_CMD_LENGTH, 2, NULL, 0);
    CHECK(!d.length_ok && jdl_length(&d, 20, 255, 32, out, sizeof out) == 0 && d.loop_ok && jdl_is_live(&d));
}

static void test_loop_and_length_need_live_control(void)
{
    struct jdl d;
    uint8_t out[64];
    jdl_init(&d);
    CHECK(jdl_loop(&d, 0, 0, 8, out, sizeof out) == 0 && jdl_length(&d, 0, 255, 32, out, sizeof out) == 0);
}

static void test_the_loop_in_steps_trails_steps_at_105_and_106(void)
{
    struct jdl d = live(0);
    struct jdl_page pg;
    uint8_t data[110], trigs[16] = {0}, out[64];
    size_t k = steps_data(data, 2, 0, 8, 128, trigs);
    jdl_steps_read(&d, 10, 2, 0, out, sizeof out);
    reply_to(&d, d.seq, JDL_CMD_STEPS, 0, data, k);                                            /* 104 bytes: none */
    CHECK(jdl_take_page(&d, &pg) && pg.loop_start == 0 && pg.loop_len == 0 && pg.pages == 8 && pg.length == 128);
    data[k] = 0x06;
    reply_to(&d, d.seq, JDL_CMD_STEPS, 0, data, k + 1u);                                       /* 105: the mask (as v1), no loop in steps */
    CHECK(jdl_take_page(&d, &pg) && pg.loop_mask == 0x06 && pg.loop_start == 0 && pg.loop_len == 0);
    data[k + 1u] = 40;
    data[k + 2u] = 24;
    reply_to(&d, d.seq, JDL_CMD_STEPS, 0, data, k + 2u);                                       /* 106 bytes: still none (read as none) */
    CHECK(jdl_take_page(&d, &pg) && pg.loop_len == 0);
    reply_to(&d, d.seq, JDL_CMD_STEPS, 0, data, k + 3u);                                       /* 107: start 40, 24 steps; the mask and the steps where they were */
    CHECK(JDL_STEPS_LOOP_BYTES == k + 3u && jdl_take_page(&d, &pg) && pg.loop_mask == 0x06 && pg.loop_start == 40 && pg.loop_len == 24 && pg.step[15].note == 55);
    reply_to(&d, d.seq, JDL_CMD_STEPS, 0, data, k + 4u);                                       /* (a longer answer reads the same) */
    CHECK(jdl_take_page(&d, &pg) && pg.loop_start == 40 && pg.loop_len == 24);
}

static void test_the_loop_in_steps_in_live_status_protocol_10(void)
{
    struct jdl d = live(0);
    struct jdl_live7 s;
    uint8_t st[JDL_LOOP2_STATUS_BYTES] = {0};
    st[0] = 10;
    st[1] = 1;
    st[2] = 10;
    st[73] = JDL_TR_PLAYING;
    st[JDL_LOOP_BYTE] = 0x0C;
    st[JDL_LOOP_START_BYTE] = 32;
    st[JDL_LOOP_LEN_BYTE] = 16;
    jdl_poll(&d, 5000, (uint8_t[64]){0}, 64);
    reply_to(&d, d.seq, JDL_CMD_LIVE, 0, st, JDL_LOOP2_STATUS_BYTES);
    CHECK(JDL_LOOP2_STATUS_BYTES == 119u && JDL_LOOP_START_BYTE == 117u && JDL_LOOP_LEN_BYTE == 118u);
    CHECK(jdl_take_live7(&d, &s) && s.loop_valid && s.loop_mask == 0x0C && s.loop_start == 32 && s.loop_len == 16);
    jdl_poll(&d, 10000, (uint8_t[64]){0}, 64);
    reply_to(&d, d.seq, JDL_CMD_LIVE, 0, st, JDL_LOOP_STATUS_BYTES);                           /* protocol 9's 117 bytes: the mask, no loop in steps */
    CHECK(jdl_take_live7(&d, &s) && s.loop_valid && s.loop_mask == 0x0C && s.loop_start == 0 && s.loop_len == 0);
    jdl_poll(&d, 15000, (uint8_t[64]){0}, 64);
    reply_to(&d, d.seq, JDL_CMD_LIVE, 0, st, JDL_LOOP_STATUS_BYTES - 1u);                       /* protocol 8's 116 bytes: nothing */
    CHECK(jdl_take_live7(&d, &s) && !s.loop_valid && s.loop_len == 0);
}

/* ---- the request rate (the Digitone parses SysEx inside its USB interrupt: every request costs it audio CPU). A "not live" answer to any request made LIVE ON,
 * request, "not live", LIVE ON ... at the USB round-trip speed (measured on the host: one request per 1 ms pass) ---- */
#define RATE_SECONDS 60u

struct rate { uint32_t total, live_on, per_sec[RATE_SECONDS], max_sec; };

static void rate_count(struct rate *r, uint32_t t_ms, size_t n, int is_on)
{
    if (!n)
        return;
    r->total++;
    r->live_on += is_on;
    r->per_sec[t_ms / 1000u]++;
    if (r->per_sec[t_ms / 1000u] > r->max_sec)
        r->max_sec = r->per_sec[t_ms / 1000u];
}

static void test_rate_poll_alone_answered_and_not(void)
{
    uint8_t out[64], body[32];
    for (int answering = 0; answering < 2; answering++) {
        struct jdl d;
        struct rate r = {0};
        jdl_init(&d);
        for (uint32_t t = 0; t < RATE_SECONDS * 1000u; t++) {
            size_t n = jdl_poll(&d, t, out, sizeof out);
            rate_count(&r, t, n, 0);
            if (n && answering && request_body(out, n, body))
                reply(&d, body[2], 0);
        }
        CHECK(r.max_sec <= (answering ? 4u : 1u));                        /* unanswered: LIVE ON once a second; answered: the status, 4 a second without protocol 7 (every 4 s) */
    }
}

static void test_rate_a_not_live_answer_to_everything_is_no_loop(void)
{
    struct jdl d;
    struct rate r = {0};
    uint8_t out[64], body[32];
    jdl_init(&d);
    for (uint32_t t = 0; t < RATE_SECONDS * 1000u; t++) {
        size_t n = jdl_poll(&d, t, out, sizeof out);
        rate_count(&r, t, n, 1);
        if (n && request_body(out, n, body)) {
            reply(&d, body[2], 0);                                         /* LIVE ON answered ... */
            n = jdl_track_read(&d, t, out, sizeof out);                    /* ... then a read answered "not live" (the lease lapsed): LIVE ON again */
            rate_count(&r, t, n, 0);
            if (n)
                reply(&d, JDL_CMD_TRACK, 4);
        }
    }
    CHECK(r.live_on <= 8u + RATE_SECONDS);                                 /* 20, 40, ... 640 ms in the first seconds, then once a second */
    CHECK(r.max_sec <= 14u);                                               /* (LIVE ON plus the caller's read each time) */
    CHECK(r.per_sec[RATE_SECONDS - 1u] <= 2u);
}

static void test_rate_lapse_after_a_long_live_stretch_is_asked_at_once(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    size_t n;
    jdl_track(&d, 100, 2, out, sizeof out);
    reply(&d, JDL_CMD_TRACK, 4);                                           /* a lapse */
    CHECK(jdl_poll(&d, 100u + JDL_REASK_MS, out, sizeof out) > 0);         /* LIVE ON after the first wait only */
    reply(&d, JDL_CMD_LIVE, 0);
    CHECK(jdl_poll(&d, 100u + JDL_REASK_MS + JDL_KEEPALIVE_MS, out, sizeof out) > 0);   /* (the keepalive, and relive is reset) */
    jdl_track(&d, 6000, 2, out, sizeof out);
    reply(&d, JDL_CMD_TRACK, 4);
    n = jdl_poll(&d, 6000u + JDL_REASK_MS, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) && body[2] == JDL_CMD_LIVE && body[3] == 1);
}

static void test_rate_no_write_or_user_read_waits_for_anything(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    size_t n;
    n = jdl_step_edit(&d, 1000, 2, 5, JDL_STEP_TRIG, 60, 100, 14, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) && body[2] == JDL_CMD_STEP);
    n = jdl_steps_read(&d, 1000, 2, 0, out, sizeof out);                   /* a read in the same millisecond as the write */
    CHECK(n > 0 && request_body(out, n, body) && body[2] == JDL_CMD_STEPS);
    n = jdl_mixer_set(&d, 1000, 2, JDL_MIX_VOL, 90, out, sizeof out);
    CHECK(n > 0);
    n = jdl_mixer_read(&d, 1000, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) && body[2] == JDL_CMD_MIXER);
    n = jdl_track(&d, 1000, 3, out, sizeof out);                           /* a select and its read, together */
    CHECK(n > 0);
    n = jdl_track_read(&d, 1000, out, sizeof out);
    CHECK(n > 0);
}

/* the request-rate record: classes, answers by status, timeouts, requests a second */
static void test_stat_counts_classes_statuses_and_timeouts(void)
{
    struct jdl d = live(0);
    uint8_t out[JDL_JANK_PAGE_SX_MAX];
    CHECK(d.stat.cls[0] == 1);                                       /* the LIVE ON that brought it up */
    CHECK(jdl_steps_read(&d, 10, 0, 0, out, sizeof out) > 0 && d.stat.cls[1] == 1);
    CHECK(jdl_mixer_read(&d, 10, out, sizeof out) > 0 && d.stat.cls[2] == 1);
    CHECK(jdl_scale_read(&d, 10, out, sizeof out) > 0 && d.stat.cls[3] == 1);
    CHECK(jdl_probe_jank(&d, 10, out, sizeof out) > 0 && d.stat.cls[7] == 1);   /* JANK OPEN (stage 9's own send) counts too: other */
    CHECK(jdl_stat_total(&d.stat) == 5);
    reply(&d, JDL_CMD_LIVE, 0);                                      /* answers to the last request's seq: status 0 */
    CHECK(d.stat.st[0] >= 1);
    d.seq = 77;
    CHECK(jdl_mixer_read(&d, 20, out, sizeof out) > 0);
    reply(&d, JDL_CMD_MIXER, 2);
    CHECK(d.stat.st[1] == 1);
    d.seq = 78;
    CHECK(jdl_mixer_read(&d, 30, out, sizeof out) > 0);
    reply(&d, JDL_CMD_MIXER, 5);
    CHECK(d.stat.st[3] == 1);
    CHECK(d.stat.timeouts == 0);
    (void)jdl_poll(&d, 30 + JDL_STAT_TIMEOUT_MS + 5000u, out, sizeof out);   /* the others never got an answer */
    CHECK(d.stat.timeouts >= 3);
}

static void test_stat_per_second_figures(void)
{
    struct jdl d;
    uint8_t out[64];
    jdl_init(&d);
    d.state = JDL_LIVE;
    for (uint32_t t = 0; t < 3000u; t += 100u)                       /* 10 a second for 3 s */
        CHECK(jdl_mixer_read(&d, t, out, sizeof out) > 0);
    (void)jdl_poll(&d, 3000u, out, sizeof out);
    CHECK(d.stat.last == 10 && d.stat.peak == 10);
    CHECK(jdl_stat_mean10x10(&d.stat) == 30);                        /* 30 requests in the 10 s window: 3 a second = 30 */
    (void)jdl_poll(&d, 20000u, out, sizeof out);                     /* a long quiet: the last second 0, the mean over the 10 s falls to 0, the peak stays */
    CHECK(d.stat.last == 0 && d.stat.peak == 10 && jdl_stat_mean10x10(&d.stat) == 0);
}

/* ---- protocol 11: the change signals (LIVE STATUS 124 bytes: 119 edit counter, 120 active track, 121 mute / solo counter, 122 loop counter, 123 UI pattern);
 * protocol 12 adds byte 124, the mixer counter (125 bytes) ---- */

static uint8_t status11_fad;                                            /* byte 124 of status11's answer (protocol 12) */

/* a LIVE STATUS of `proto`, `len` bytes with the signal bytes set; asked and answered at `t` */
static void status11(struct jdl *d, uint32_t t, uint8_t proto, size_t len, uint8_t edit, uint8_t trk, uint8_t mix, uint8_t loop, uint8_t pat)
{
    uint8_t st[125] = {0};
    st[0] = proto;
    st[1] = 1;
    st[2] = 10;
    st[119] = edit;
    st[120] = trk;
    st[121] = mix;
    st[122] = loop;
    st[123] = pat;
    jdl_poll(d, t, (uint8_t[64]){0}, 64);
    st[124] = status11_fad;
    reply_to(d, d->seq, JDL_CMD_LIVE, 0, st, len);
}

static void test_protocol_11_signals_are_read_and_the_first_status_is_the_baseline(void)
{
    struct jdl d = live(0);
    status11(&d, 300, 11, 124, 7, 3, 9, 2, 40);
    CHECK(jdl_proto11(&d) && d.st.p7.p11_valid);
    CHECK(d.st.p7.edit == 7 && d.st.p7.active_trk == 3 && d.st.p7.mix == 9 && d.st.p7.loopc == 2 && d.st.p7.pat == 40);
    CHECK(jdl_take_changes(&d) == 0);                                   /* the baseline: not a change */
    status11(&d, 600, 11, 124, 7, 3, 9, 2, 40);
    CHECK(jdl_take_changes(&d) == 0);                                   /* nothing moved */
    status11(&d, 900, 11, 124, 8, 3, 9, 2, 40);
    CHECK(jdl_take_changes(&d) == JDL_CHG_STEPS);                       /* edit counter */
    CHECK(jdl_take_changes(&d) == 0);                                   /* taken once */
    status11(&d, 1200, 11, 124, 8, 3, 10, 2, 40);
    CHECK(jdl_take_changes(&d) == JDL_CHG_MIX);                         /* mute / solo counter: no STEPS read */
    status11(&d, 1500, 11, 124, 8, 3, 10, 3, 40);
    CHECK(jdl_take_changes(&d) == JDL_CHG_STEPS);                       /* loop / length counter */
    status11(&d, 1800, 11, 124, 8, 3, 10, 3, 41);
    CHECK(jdl_take_changes(&d) == JDL_CHG_STEPS);                       /* pattern switch */
    status11(&d, 2100, 11, 124, 9, 3, 11, 3, 41);
    CHECK(jdl_take_changes(&d) == (JDL_CHG_STEPS | JDL_CHG_MIX));
}

static void test_protocol_11_needs_124_bytes_and_protocol_11(void)
{
    struct jdl d = live(0);
    status11(&d, 300, 11, 119, 1, 2, 3, 4, 5);                          /* a 119-byte answer claiming 11: no signals */
    CHECK(!jdl_proto11(&d) && jdl_take_changes(&d) == 0);
    status11(&d, 600, 10, 124, 1, 2, 3, 4, 5);                          /* protocol 10: ignored even if long */
    CHECK(!jdl_proto11(&d) && jdl_take_changes(&d) == 0);
    status11(&d, 900, 10, 124, 2, 2, 3, 4, 5);
    CHECK(jdl_take_changes(&d) == 0 && jdl_take_active(&d) < 0);
    CHECK(jdl_fallback_ms(&d, 1000, 5000) == 1000);
    status11(&d, 1200, 11, 124, 2, 2, 3, 4, 5);
    CHECK(jdl_fallback_ms(&d, 1000, 5000) == 5000);
    status11(&d, 1500, 10, 119, 2, 2, 3, 4, 5);                         /* a Digitone that went back to an older build: baseline dropped */
    CHECK(!jdl_proto11(&d));
    status11(&d, 1800, 11, 124, 9, 2, 3, 4, 5);
    CHECK(jdl_take_changes(&d) == 0);                                   /* a new baseline, not a change */
}

static void test_protocol_11_gives_the_active_track_and_a_select_is_not_overridden_by_an_older_status(void)
{
    struct jdl d = live(0);
    uint8_t out[64], st[124] = {0};
    uint16_t asked;
    status11(&d, 300, 11, 124, 0, 6, 0, 0, 0);
    CHECK(jdl_take_active(&d) == 6);
    CHECK(jdl_take_active(&d) < 0);                                     /* once */
    jdl_poll(&d, 600, out, sizeof out);                                 /* a status is asked ... */
    asked = d.seq;
    CHECK(jdl_track(&d, 650, 2, out, sizeof out) > 0);                  /* ... then the pads select a track ... */
    st[0] = 11;
    st[120] = 6;
    reply_to(&d, asked, JDL_CMD_LIVE, 0, st, 124);                      /* ... its answer is older than the select: the old track is not taken */
    CHECK(jdl_take_active(&d) < 0);
    status11(&d, 900, 11, 124, 0, 2, 0, 0, 0);
    CHECK(jdl_take_active(&d) == 2);
    status11(&d, 1200, 11, 124, 0, 200, 0, 0, 0);                       /* out of range: not a track */
    CHECK(jdl_take_active(&d) < 0);
}

/* The users' policy (firmware usb_lp.c live_pump, the steps / mixer / FOLLOW / scale part) run on a clock: 1 ms steps, a Digitone that answers LIVE requests only. */
struct sim {
    struct jdl d;
    uint32_t page_ms, mixer_ms, scale_ms, read_ms;
    uint32_t follow_reads, steps_pages;
    uint8_t proto, edit, mix, fad, answer, chg_mix;
    uint8_t lpcmd_pump;                                                 /* the pump also does what usb_lp.c does for the lpcmd commands: the one GRID probe of a connection */
    size_t len;
};

static void sim_init(struct sim *s, uint8_t proto, size_t len, uint8_t answer)
{
    memset(s, 0, sizeof *s);
    jdl_init(&s->d);
    s->proto = proto;
    s->len = len;
    s->answer = answer;
    s->page_ms = s->mixer_ms = s->scale_ms = s->read_ms = 1000;
}

/* one pass at time t */
static void sim_pass(struct sim *s, uint32_t t)
{
    uint8_t sx[300];
    size_t n = jdl_poll(&s->d, t, sx, sizeof sx);
    unsigned chg;
    int due;
    if (n && s->answer) {                                               /* the Digitone answers every LIVE request: ON and STATUS (the long status) */
        uint8_t body[16], st[125] = {0};
        CHECK(request_body(sx, n, body) > 0);
        st[0] = s->proto;
        st[1] = 1;
        st[2] = 10;
        st[119] = s->edit;
        st[120] = 4;
        st[121] = s->mix;
        st[124] = s->fad;
        reply_to(&s->d, s->d.seq, JDL_CMD_LIVE, 0, st, s->len);
    }
    if (!jdl_is_live(&s->d))
        return;
    if (s->lpcmd_pump)
        jdl_probe_grid(&s->d, t, 0, sx, sizeof sx);                     /* (the Launchpad is up; once per connection) */
    chg = jdl_take_changes(&s->d);
    due = (chg & JDL_CHG_STEPS) != 0;
    s->chg_mix |= (uint8_t)((chg & JDL_CHG_MIX) != 0);
    if (t - s->page_ms >= jdl_fallback_ms(&s->d, 1000u, JDL_STEPS_FALLBACK_MS))
        due = 1;
    if (due) {
        for (uint8_t p = 0; p < 2; p++)
            s->steps_pages += jdl_steps_read(&s->d, t, 4, p, sx, sizeof sx) != 0;
        s->page_ms = t;
    }
    if (s->chg_mix || t - s->mixer_ms >= jdl_mixer_fallback_ms(&s->d, 300u)) {
        s->chg_mix = 0;
        jdl_mixer_read(&s->d, t, sx, sizeof sx);
        s->mixer_ms = t;
    }
    if (!jdl_proto11(&s->d) && t - s->read_ms >= 250u) {                /* FOLLOW: the separate request, only without protocol 11 */
        s->follow_reads += jdl_track_read(&s->d, t, sx, sizeof sx) != 0;
        s->read_ms = t;
    }
    if (t - s->scale_ms >= 1000u) {
        jdl_scale_read(&s->d, t, sx, sizeof sx);
        s->scale_ms = t;
    }
}

static void sim_run(struct sim *s, uint32_t from, uint32_t to)
{
    for (uint32_t t = from; t < to; t++)
        sim_pass(s, t);
}

static void test_protocol_11_quiet_digitone_drops_to_the_fallback_rates(void)
{
    struct sim s;
    uint32_t c0[JDL_STAT_CLASSES], tot0, total;
    sim_init(&s, 11, 124, 1);
    sim_run(&s, 0, 2000);                                               /* connect, baseline */
    memcpy(c0, s.d.stat.cls, sizeof c0);
    tot0 = jdl_stat_total(&s.d.stat);
    s.follow_reads = 0;
    sim_run(&s, 2000, 62000);                                           /* 60 s, nothing changes */
    total = jdl_stat_total(&s.d.stat) - tot0;
    CHECK(s.d.stat.cls[0] - c0[0] >= 235 && s.d.stat.cls[0] - c0[0] <= 245);   /* LIVE STATUS 4 a second */
    CHECK(s.d.stat.cls[1] - c0[1] <= 2 * 13);                           /* STEPS: two pages every 5 s */
    CHECK(s.d.stat.cls[2] - c0[2] <= 31);                               /* MIXER every 2 s */
    CHECK(s.follow_reads == 0);                                         /* no FOLLOW request */
    printf("  quiet protocol 11, 60 s: %u requests (%u LIVE, %u STEPS, %u MIXER, %u SCALE, %u FOLLOW)\n", (unsigned)total, (unsigned)(s.d.stat.cls[0] - c0[0]),
           (unsigned)(s.d.stat.cls[1] - c0[1]), (unsigned)(s.d.stat.cls[2] - c0[2]), (unsigned)(s.d.stat.cls[3] - c0[3]), (unsigned)s.follow_reads);
    CHECK(total <= 6 * 60);                                             /* at most about 6 a second in all */
}

/* the lpcmd commands add ONE request a connection (the GRID probe) and none in the quiet state: the same 60 s as above, with and without them, count the same */
static void test_the_lpcmd_commands_add_no_request_to_the_quiet_state(void)
{
    struct sim a, b;
    uint32_t tot_a0, tot_b0, grid_reads;
    sim_init(&a, 11, 124, 1);
    sim_init(&b, 11, 124, 1);
    b.lpcmd_pump = 1;
    sim_run(&a, 0, 2000);
    sim_run(&b, 0, 2000);
    tot_a0 = jdl_stat_total(&a.d.stat);
    tot_b0 = jdl_stat_total(&b.d.stat);
    CHECK(tot_b0 == tot_a0 + 1 && b.d.grid_probed && !a.d.grid_probed);            /* the probe: one request in the connect window */
    sim_run(&a, 2000, 62000);
    sim_run(&b, 2000, 62000);
    grid_reads = jdl_stat_total(&b.d.stat) - tot_b0;
    CHECK(jdl_stat_total(&a.d.stat) - tot_a0 == grid_reads);                         /* 60 s, nothing changes: the same total */
    printf("  quiet protocol 11, 60 s: %u requests without / %u with the lpcmd pump (the one GRID probe came before: %u -> %u at 2 s)\n", (unsigned)(jdl_stat_total(&a.d.stat) - tot_a0),
           (unsigned)grid_reads, (unsigned)tot_a0, (unsigned)tot_b0);
}

static void test_protocol_11_an_edit_reads_once_at_the_status_answer(void)
{
    struct sim s;
    sim_init(&s, 11, 124, 1);
    sim_run(&s, 0, 20000);
    for (uint32_t round = 0; round < 3; round++) {
        uint32_t from = 20000u + round * 6000u, before;
        sim_run(&s, from, from + 1000);
        before = s.steps_pages;
        s.edit++;                                                       /* an edit on the Digitone */
        for (uint32_t t = from + 1000; t < from + 1000 + 251; t++) {    /* within one status period (250 ms) ... */
            sim_pass(&s, t);
            if (s.steps_pages != before)
                break;
        }
        CHECK(s.steps_pages == before + 2);                             /* ... one read of the two pages */
        sim_run(&s, from + 1251, from + 1900);
        CHECK(s.steps_pages == before + 2);                             /* and no repeat for the same change */
        sim_run(&s, from + 1900, from + 6000);
    }
}

static void test_protocol_11_a_mute_change_reads_the_mixer_not_the_steps(void)
{
    struct sim s;
    uint32_t steps, mixer;
    sim_init(&s, 11, 124, 1);
    sim_run(&s, 0, 10000);
    sim_run(&s, 10000, 12100);                                          /* past a fallback read of both */
    steps = s.d.stat.cls[1];
    mixer = s.d.stat.cls[2];
    s.mix++;
    sim_run(&s, 12100, 12300);                                          /* the next status is within 250 ms; the fallbacks are 2 s and 5 s away */
    CHECK(s.d.stat.cls[2] == mixer + 1);
    CHECK(s.d.stat.cls[1] == steps);
}

static void test_protocol_12_reads_the_mixer_counter_and_11_is_unchanged(void)
{
    struct jdl d = live(0);
    status11_fad = 5;
    status11(&d, 300, 12, 125, 7, 3, 9, 2, 40);
    CHECK(jdl_proto11(&d) && jdl_proto12(&d) && d.st.p7.p12_valid && d.st.p7.fad == 5);
    CHECK(jdl_take_changes(&d) == 0);                                   /* the baseline */
    status11_fad = 6;
    status11(&d, 600, 12, 125, 7, 3, 9, 2, 40);
    CHECK(jdl_take_changes(&d) == JDL_CHG_MIX);                         /* the mixer counter: MIXER, not STEPS */
    CHECK(jdl_take_changes(&d) == 0);
    status11(&d, 900, 12, 125, 7, 3, 9, 2, 40);
    CHECK(jdl_take_changes(&d) == 0);                                   /* the same counter */
    status11_fad = 7;
    status11(&d, 1200, 12, 125, 8, 3, 10, 2, 40);
    CHECK(jdl_take_changes(&d) == (JDL_CHG_STEPS | JDL_CHG_MIX));
    CHECK(jdl_mixer_fallback_ms(&d, 300u) == JDL_MIXER_FALLBACK12_MS);
    status11_fad = 200;                                                 /* protocol 12 with 124 bytes: no byte 124 */
    status11(&d, 1500, 12, 124, 8, 3, 10, 2, 40);
    CHECK(jdl_proto11(&d) && !jdl_proto12(&d) && jdl_take_changes(&d) == 0);
    CHECK(jdl_mixer_fallback_ms(&d, 300u) == JDL_MIXER_FALLBACK_MS);
    status11_fad = 1;                                                   /* protocol 11 with 125 bytes: byte 124 is not read */
    status11(&d, 1800, 11, 125, 8, 3, 10, 2, 40);
    CHECK(jdl_proto11(&d) && !jdl_proto12(&d) && !d.st.p7.p12_valid);
    status11_fad = 2;
    status11(&d, 2100, 11, 125, 8, 3, 10, 2, 40);
    CHECK(jdl_take_changes(&d) == 0);                                   /* a protocol 11 Digitone: its counter is ignored */
    status11_fad = 0;
    status11(&d, 2400, 10, 125, 8, 3, 10, 2, 40);
    CHECK(!jdl_proto11(&d) && !jdl_proto12(&d) && jdl_mixer_fallback_ms(&d, 300u) == 300u);
    status11_fad = 3;                                                   /* back on protocol 12: a new baseline, not a change */
    status11(&d, 2700, 12, 125, 8, 3, 10, 2, 40);
    CHECK(jdl_take_changes(&d) == 0);
}

static void test_protocol_12_quiet_reads_the_mixer_only_on_the_5_s_fallback(void)
{
    struct sim s;
    uint32_t c0[JDL_STAT_CLASSES];
    sim_init(&s, 12, 125, 1);
    sim_run(&s, 0, 2000);
    memcpy(c0, s.d.stat.cls, sizeof c0);
    sim_run(&s, 2000, 62000);                                           /* 60 s, nothing changes */
    CHECK(s.d.stat.cls[2] - c0[2] >= 11 && s.d.stat.cls[2] - c0[2] <= 13);     /* MIXER every 5 s: 12 in 60 s, no extra read */
    CHECK(s.d.stat.cls[1] - c0[1] <= 2 * 13);
    CHECK(s.follow_reads == 0);
}

static void test_protocol_12_a_counter_change_reads_the_mixer_once_within_a_pass(void)
{
    struct sim s;
    uint32_t steps, mixer;
    sim_init(&s, 12, 125, 1);
    sim_run(&s, 0, 10000);
    sim_run(&s, 10000, 12100);
    steps = s.d.stat.cls[1];
    mixer = s.d.stat.cls[2];
    s.fad++;                                                            /* a fader moved on the Digitone */
    for (uint32_t t = 12100; t < 12100 + 251; t++) {                    /* within one status period: the answer and the read in the same pass */
        sim_pass(&s, t);
        if (s.d.stat.cls[2] != mixer)
            break;
    }
    CHECK(s.d.stat.cls[2] == mixer + 1);
    sim_run(&s, 12351, 12900);
    CHECK(s.d.stat.cls[2] == mixer + 1);                                /* once for the change */
    CHECK(s.d.stat.cls[1] == steps);                                    /* STEPS not read */
}

static void test_protocol_10_digitone_keeps_the_old_rates(void)
{
    struct sim s;
    uint32_t steps0, mixer0;
    sim_init(&s, 10, 119, 1);
    sim_run(&s, 0, 2000);
    steps0 = s.d.stat.cls[1];
    mixer0 = s.d.stat.cls[2];
    s.follow_reads = 0;
    sim_run(&s, 2000, 62000);
    CHECK(!jdl_proto11(&s.d));
    CHECK(s.d.stat.cls[1] - steps0 >= 2 * 59 && s.d.stat.cls[1] - steps0 <= 2 * 61);     /* STEPS two pages a second */
    CHECK(s.d.stat.cls[2] - mixer0 >= 190 && s.d.stat.cls[2] - mixer0 <= 205);           /* MIXER every 300 ms */
    CHECK(s.follow_reads >= 235 && s.follow_reads <= 245);                               /* FOLLOW every 250 ms */
    CHECK(jdl_take_changes(&s.d) == 0);
}

static void test_protocol_11_unanswered_digitone_sends_only_the_retries(void)
{
    struct sim s;
    sim_init(&s, 11, 124, 0);
    sim_run(&s, 0, 60000);
    CHECK(!jdl_is_live(&s.d));
    CHECK(s.d.stat.cls[1] == 0 && s.d.stat.cls[2] == 0 && s.follow_reads == 0);          /* nothing but LIVE ON */
    CHECK(jdl_stat_total(&s.d.stat) <= 70);                                              /* backed off to one a second */
}


/* ---- protocol 14: the track cue (LIVE STATUS 131 bytes: 125 cue mode on, 126 mode, 127..128 the mask, big-endian, 129 knob A, 130 knob B) and CUE SET (76) ---- */

/* a LIVE STATUS of `proto`, `len` bytes (up to 131) with the cue bytes set; asked and answered at `t` */
static void status14(struct jdl *d, uint32_t t, uint8_t proto, size_t len, uint8_t mode, uint16_t mask)
{
    uint8_t st[131] = {0};
    st[0] = proto;
    st[1] = 1;
    st[2] = 10;
    st[125] = mode != 0;
    st[126] = mode;
    st[127] = (uint8_t)(mask >> 8);
    st[128] = (uint8_t)mask;
    st[129] = 100;
    st[130] = 64;
    jdl_poll(d, t, (uint8_t[64]){0}, 64);
    reply_to(d, d->seq, JDL_CMD_LIVE, 0, st, len);
}

static void test_protocol_14_reads_the_cue_from_byte_125(void)
{
    struct jdl d = live(0);
    status14(&d, 300, 14, 131, 1, 0x0204u);                              /* (a mask of two bits is read as it comes) */
    CHECK(jdl_proto14(&d) && d.st.p7.p14_valid && d.st.p7.cue_mode == JDL_CUE_DIM && d.st.p7.cue_mask == 0x0204u && !d.st.p7.cue_ack);
    status14(&d, 600, 14, 131, 2, 0x8000u);
    CHECK(d.st.p7.cue_mode == JDL_CUE_BRIGHT && d.st.p7.cue_mask == 0x8000u);
    status14(&d, 900, 14, 131, 0, 0);
    CHECK(jdl_proto14(&d) && d.st.p7.cue_mode == JDL_CUE_OFF && d.st.p7.cue_mask == 0);
    status14(&d, 1200, 14, 130, 2, 0x0001u);                             /* protocol 14 with 127 bytes: not read */
    CHECK(!jdl_proto14(&d) && d.st.p7.p12_valid);
}

static void test_protocol_12_has_no_cue_and_nothing_is_sent(void)
{
    struct jdl d = live(0);
    uint8_t out[64];
    status14(&d, 300, 13, 131, 2, 0x0001u);                              /* protocol 12 with the bytes there anyway: not read */
    CHECK(jdl_proto12(&d) && !jdl_proto14(&d) && !d.st.p7.p14_valid);
    CHECK(jdl_cue_set(&d, 400, JDL_CUE_DIM, 0x0001u, out, sizeof out) == 0);
    status14(&d, 700, 11, 131, 2, 0x0001u);
    CHECK(!jdl_proto14(&d) && jdl_cue_set(&d, 800, JDL_CUE_DIM, 1, out, sizeof out) == 0);
    status14(&d, 1000, 14, 131, 1, 1);
    CHECK(jdl_proto14(&d));
    status14(&d, 1300, 13, 125, 0, 0);                                   /* the Digitone falls back to 12: the cue is gone */
    CHECK(!jdl_proto14(&d) && jdl_cue_set(&d, 1400, JDL_CUE_OFF, 0, out, sizeof out) == 0);
}

static void test_cue_set_request_bytes_and_one_request_per_call(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    unsigned before;
    size_t n;
    CHECK(jdl_cue_set(&d, 5, JDL_CUE_DIM, 0x0001u, out, sizeof out) == 0);    /* no status yet: no protocol 14 known */
    status14(&d, 300, 14, 131, 0, 0);
    before = d.stat.cls[6];
    n = jdl_cue_set(&d, 400, JDL_CUE_DIM, 0x0400u, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 6 && body[2] == JDL_CMD_CUE_SET && body[2] == 76 && body[3] == 1 && body[4] == 0x04 && body[5] == 0x00);   /* DIM, track 11 */
    CHECK(d.stat.cls[6] == before + 1u);
    n = jdl_cue_set(&d, 410, JDL_CUE_BRIGHT, 0x8000u, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 6 && body[3] == 2 && body[4] == 0x80 && body[5] == 0x00);   /* BRIGHT, track 16 */
    n = jdl_cue_set(&d, 420, JDL_CUE_OFF, 0, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 6 && body[3] == 0 && body[4] == 0 && body[5] == 0);
    CHECK(jdl_cue_set(&d, 430, 3, 1, out, sizeof out) == 0);              /* a mode over 2: not sent */
    CHECK(jdl_cue_set(&d, 430, JDL_CUE_DIM, 0x0003u, out, sizeof out) == 0);   /* two bits: not sent */
    CHECK(jdl_cue_set(&d, 430, JDL_CUE_DIM, 0x8001u, out, sizeof out) == 0);
    CHECK(jdl_cue_set(&d, 430, JDL_CUE_DIM, 1, out, 8) == 0);             /* no room: nothing */
    d.state = JDL_ASKING;
    CHECK(jdl_cue_set(&d, 440, JDL_CUE_DIM, 1, out, sizeof out) == 0);    /* not live: nothing */
}

static void test_cue_set_reply_is_the_state_after_and_marks_an_ack(void)
{
    struct jdl d = live(0);
    struct jdl_live7 l7;
    uint8_t out[64], rep[6] = {1, 2, 0x00, 0x08, 90, 50};
    status14(&d, 300, 14, 131, 0, 0);
    CHECK(jdl_take_live7(&d, &l7));                                       /* the status's own */
    CHECK(jdl_cue_set(&d, 400, JDL_CUE_BRIGHT, 0x0008u, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_CUE_SET, 0, rep, 6);
    CHECK(jdl_take_live7(&d, &l7) && l7.p14_valid && l7.cue_ack && l7.cue_active == 1 && l7.cue_mode == JDL_CUE_BRIGHT && l7.cue_mask == 0x0008u && l7.cue_vol == 90 && l7.cue_bal == 50);
    CHECK(!jdl_take_live7(&d, &l7) && d.cue_set_refused == 0 && jdl_is_live(&d));
    status14(&d, 700, 14, 131, 2, 0x0008u);                               /* the next status: not an ack again */
    CHECK(jdl_take_live7(&d, &l7) && !l7.cue_ack && l7.cue_mask == 0x0008u);
    reply_to(&d, d.seq, JDL_CMD_CUE_SET, 0, rep, 5);                      /* a short reply is not taken */
    CHECK(!jdl_take_live7(&d, &l7));
    rep[1] = 3;
    reply_to(&d, d.seq, JDL_CMD_CUE_SET, 0, rep, 6);                      /* a mode over 2 is not taken */
    CHECK(!jdl_take_live7(&d, &l7));
}

static void test_cue_set_status_2_4_5_are_not_retried(void)
{
    struct jdl d = live(0);
    uint8_t out[64], body[32];
    unsigned sent;
    status14(&d, 300, 14, 131, 0, 0);
    CHECK(jdl_cue_set(&d, 400, JDL_CUE_DIM, 1, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_CUE_SET, 2, NULL, 0);                     /* bad argument: that request only, live control is fine */
    CHECK(d.cue_set_refused == 1 && jdl_is_live(&d) && jdl_proto14(&d));
    CHECK(jdl_take_changes(&d) == 0);
    sent = d.stat.cls[6];
    {
        size_t m = jdl_poll(&d, 420, out, sizeof out);
        CHECK(m == 0 || (request_body(out, m, body) > 0 && body[2] != JDL_CMD_CUE_SET));   /* nothing sends the cue again */
    }
    CHECK(d.stat.cls[6] == sent);
    CHECK(jdl_cue_set(&d, 500, JDL_CUE_DIM, 2, out, sizeof out) > 0);     /* the User's next press is a new request */
    reply_to(&d, d.seq, JDL_CMD_CUE_SET, 5, NULL, 0);                     /* queue full */
    CHECK(d.cue_set_refused == 2 && jdl_is_live(&d));
    CHECK(jdl_cue_set(&d, 600, JDL_CUE_DIM, 2, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_CUE_SET, 4, NULL, 0);                     /* not live: live control's usual: LIVE ON again, the cue is not resent */
    CHECK(!jdl_is_live(&d) && d.cue_set_refused == 2);
    sent = d.stat.cls[6];
    for (uint32_t t = 700; t < 4000; t += 100) {
        size_t n = jdl_poll(&d, t, out, sizeof out);
        CHECK(n == 0 || (request_body(out, n, body) > 0 && body[2] != JDL_CMD_CUE_SET));
    }
    CHECK(d.stat.cls[6] == sent);
}

static void test_cue_set_reply_to_a_digitone_that_answers_2_does_not_stop_the_mixer_writes(void)
{
    struct jdl d = live(0);
    uint8_t out[64];
    status14(&d, 300, 14, 131, 0, 0);
    CHECK(jdl_cue_set(&d, 400, JDL_CUE_DIM, 1, out, sizeof out) > 0);
    reply_to(&d, d.seq, JDL_CMD_CUE_SET, 2, NULL, 0);
    CHECK(d.mix_set_ok && d.state == JDL_LIVE && jdl_mute_set(&d, 410, 0, 1, out, sizeof out) > 0);
}

/* protocol 15 (dn2-wishes live-control.md, "LIVE ON's role bit"): LIVE ON `44 {1, what}`: bit 0 the note push (jank with a Launchpad), bit 1 jank is the audio DAC
 * (no Launchpad). The Digitone from protocol 15 on counts live control as on only while what != 0, so jank alone must send 2 there; an older Digitone answers bit 1
 * with status 2, so it is sent only once a LIVE STATUS has said protocol >= 15. What the Digitone said is kept across jdl_restart (a Launchpad coming or going) and
 * forgotten when the Digitone goes. */
static uint8_t live_on_what(struct jdl *d, uint32_t t)
{
    uint8_t out[64], body[32];
    size_t n = jdl_poll(d, t, out, sizeof out);
    CHECK(n > 0 && request_body(out, n, body) == 5 && body[2] == JDL_CMD_LIVE && body[3] == 1);
    return body[4];
}

static void test_the_dac_role_is_declared_from_protocol_15(void)
{
    struct jdl d;
    jdl_init(&d);
    jdl_want_push(&d, 0);
    CHECK(live_on_what(&d, 1000) == 0);                          /* the protocol is not known yet: as before (an older Digitone takes no bit 1) */
    reply(&d, JDL_CMD_LIVE, 0);
    CHECK(jdl_is_live(&d));
    status_of_protocol(&d, 15);
    CHECK(d.dn2_proto == 15);
    jdl_reask(&d);
    CHECK(live_on_what(&d, 2000000) == 2);                       /* protocol 15, no Launchpad: jank is the DAC */
    jdl_want_push(&d, 1);
    jdl_reask(&d);
    CHECK(live_on_what(&d, 3000000) == 1);                       /* a Launchpad: the note push, no DAC bit */
    jdl_want_push(&d, 0);
    jdl_reask(&d);
    CHECK(live_on_what(&d, 4000000) == 2);                       /* the Launchpad left: asked again, the DAC role */
    jdl_restart(&d);                                             /* a Launchpad plugged in: live control afresh, what the Digitone said kept */
    CHECK(d.dn2_proto == 15 && d.state == JDL_DOWN);
    jdl_want_push(&d, 0);
    CHECK(live_on_what(&d, 5000000) == 2);                       /* (no waiting for another status) */
    jdl_init(&d);                                                /* the Digitone went: forgotten */
    CHECK(d.dn2_proto == 0);
    jdl_want_push(&d, 0);
    CHECK(live_on_what(&d, 6000000) == 0);
}

/* a host that is the DAC with a Launchpad too (the FM-1, jdl_want_dac): what 3 with the push, 2 without; nothing new before protocol 15; jdl_restart turns it off */
static void test_the_dac_with_a_launchpad(void)
{
    struct jdl d;
    jdl_init(&d);
    jdl_want_dac(&d, 1);
    CHECK(live_on_what(&d, 1000) == 1);                          /* the protocol not known yet: the push only */
    reply(&d, JDL_CMD_LIVE, 0);
    status_of_protocol(&d, 15);
    jdl_reask(&d);
    CHECK(live_on_what(&d, 2000000) == 3);                       /* a Launchpad and the DAC */
    jdl_want_push(&d, 0);
    jdl_reask(&d);
    CHECK(live_on_what(&d, 3000000) == 2);                       /* no Launchpad: the DAC */
    jdl_want_push(&d, 1);
    jdl_want_dac(&d, 0);
    jdl_reask(&d);
    CHECK(live_on_what(&d, 4000000) == 1);                       /* Jank's rule again */
    jdl_want_dac(&d, 1);
    jdl_restart(&d);
    CHECK(!d.dac && d.dn2_proto == 15);
    status_of_protocol(&d, 14);
    jdl_want_dac(&d, 1);
    jdl_reask(&d);
    CHECK(live_on_what(&d, 5000000) == 1);                       /* protocol 14: no bit 1 */
}

static void test_an_older_digitone_gets_no_dac_bit(void)
{
    struct jdl d;
    jdl_init(&d);
    jdl_want_push(&d, 0);
    live_on_what(&d, 1000);
    reply(&d, JDL_CMD_LIVE, 0);
    status_of_protocol(&d, 14);
    CHECK(d.dn2_proto == 14);
    jdl_reask(&d);
    CHECK(live_on_what(&d, 2000000) == 0);                       /* protocol 14: bit 1 would be status 2, read as "no live control" */
    jdl_want_push(&d, 1);
    jdl_reask(&d);
    CHECK(live_on_what(&d, 3000000) == 1);
}

/* protocol 17 (dn2-wishes 1.1.0, LC_DACVOL): jank with a DAC says "my DAC follows VOL" (bit 3) with its DAC role, once the Digitone said protocol >= 17; then the DAC's
 * level is VOL (byte 129). A Digitone that refuses the bit (status 2) gets LIVE ON again at once without it, and the bit is not sent again on that connection */
static void test_the_dac_follows_vol_from_protocol_17(void)
{
    struct jdl d;
    jdl_init(&d);
    jdl_want_push(&d, 0);
    jdl_want_dacvol(&d, 1);
    CHECK(live_on_what(&d, 1000) == 0 && jdl_cue_vol(&d) == 127);   /* the protocol not known yet: nothing new; VOL unknown reads full */
    reply(&d, JDL_CMD_LIVE, 0);
    status14(&d, 1500000, 16, 131, 0, 0);
    jdl_reask(&d);
    CHECK(live_on_what(&d, 2000000) == 2);                       /* protocol 16: the DAC role only */
    reply(&d, JDL_CMD_LIVE, 0);
    CHECK(jdl_is_live(&d) && !jdl_dacvol_on(&d));
    status14(&d, 2500000, 17, 131, 0, 0);                         /* (byte 129 = 100) */
    CHECK(live_on_what(&d, 2500001) == 10);                      /* protocol 17 learnt while live: LIVE ON again at once, the DAC role and "my DAC follows VOL" */
    CHECK(!jdl_dacvol_on(&d));                                   /* not before the Digitone took it */
    reply(&d, JDL_CMD_LIVE, 0);
    CHECK(jdl_dacvol_on(&d) && jdl_cue_vol(&d) == 100);
    jdl_want_push(&d, 1);                                        /* a Launchpad: no DAC role, so no bit 3 either */
    jdl_reask(&d);
    CHECK(live_on_what(&d, 4000000) == 1 && !jdl_dacvol_on(&d));
    reply(&d, JDL_CMD_LIVE, 0);
    CHECK(!jdl_dacvol_on(&d));
    jdl_want_push(&d, 0);
    jdl_want_dacvol(&d, 0);                                      /* a board without a DAC: the role only */
    jdl_reask(&d);
    CHECK(live_on_what(&d, 5000000) == 2);
    /* a Digitone that says 17 but refuses the bit: LIVE ON again at once without it, live control on, the bit never again */
    jdl_want_dacvol(&d, 1);
    jdl_reask(&d);
    CHECK(live_on_what(&d, 6000000) == 10);
    reply(&d, JDL_CMD_LIVE, 2);
    CHECK(d.dacvol_refused && !jdl_is_live(&d) && !jdl_dacvol_on(&d));
    CHECK(live_on_what(&d, 6000001) == 2);                       /* at once, without the bit */
    reply(&d, JDL_CMD_LIVE, 0);
    CHECK(jdl_is_live(&d) && !jdl_dacvol_on(&d));
    jdl_reask(&d);
    CHECK(live_on_what(&d, 7000000) == 2);
    reply(&d, JDL_CMD_LIVE, 0);
    {
        uint8_t o[64], b[32];
        size_t k = jdl_poll(&d, 7000001, o, sizeof o);
        CHECK(k == 0 || !(request_body(o, k, b) >= 4 && b[2] == JDL_CMD_LIVE && b[3] == 1));   /* refused: no LIVE ON again for it (a status may go) */
    }
    jdl_init(&d);                                                /* the Digitone went: forgotten */
    CHECK(!d.dacvol_refused && !d.dacvol);
}

int main(void)
{
    test_seq_never_sets_the_pause_bit();
    test_stat_counts_classes_statuses_and_timeouts();
    test_stat_per_second_figures();
    test_rate_poll_alone_answered_and_not();
    test_rate_a_not_live_answer_to_everything_is_no_loop();
    test_rate_lapse_after_a_long_live_stretch_is_asked_at_once();
    test_rate_no_write_or_user_read_waits_for_anything();
    test_pages_request_and_answer();
    test_pages_need_live_control();
    test_the_loop_mask_trails_steps_and_an_old_build_sends_none();
    test_the_dac_role_is_declared_from_protocol_15();
    test_an_older_digitone_gets_no_dac_bit();
    test_the_dac_follows_vol_from_protocol_17();
    test_the_dac_with_a_launchpad();
    test_the_loop_mask_in_live_status();
    test_loop_request_and_answer_in_steps();
    test_length_request_and_answer();
    test_loop_and_length_need_live_control();
    test_the_loop_in_steps_trails_steps_at_105_and_106();
    test_the_loop_in_steps_in_live_status_protocol_10();
    test_erase_needs_live_control();
    test_record();
    test_reading_the_patterns();
    test_selecting_a_pattern();
    test_transport();
    test_chain();
    test_the_pattern_answer_of_stage_8();
    test_the_status_of_protocol_7();
    test_reading_the_scale_with_the_cheap_poll();
    test_the_root_comes_with_protocol_five();
    test_a_damaged_or_refused_scale_answer();
    test_setting_the_scale();
    test_a_refused_write_on_a_build_that_has_scale_set_is_not_the_end_of_it();
    test_setting_a_mixer_value_and_the_mute_mask();
    test_the_mixer_writes_stop_on_a_build_without_them_but_not_on_one_that_has_them();
    test_the_scale_needs_live_control();
    test_reading_the_mixer();
    test_a_damaged_or_refused_mixer_answer_is_not_taken();
    test_no_mixer_read_unless_live();
    test_a_message_for_the_digitones_screen();
    test_a_message_needs_live_control_and_a_digitone_that_has_it();
    test_a_debug_log_line();
    test_reading_a_page_of_steps();
    test_a_damaged_steps_answer_is_not_taken();
    test_editing_a_step();
    test_step_notes_read_and_answer();
    test_step_notes_refused_by_an_older_build();
    test_steps_give_the_muted_bit();
    test_step_mute_request_and_its_refusals();
    test_grid_speed_read_set_and_the_probe();
    test_grid_speed_refused_by_an_older_build_takes_the_lpcmd_commands_with_it();
    test_a_full_chord_is_a_refusal_not_a_missing_build();
    test_adding_a_chord_note_and_a_build_that_cannot();
    test_steps_need_live_control();
    test_a_refused_or_full_step_request_changes_nothing_else();
    test_play_is_asked_about_once_when_live();
    test_a_digitone_without_play_is_known_before_the_first_press();
    test_play_is_asked_again_on_a_new_connection_and_not_before_live();
    test_the_digitones_own_counters();
    test_reading_the_active_track();
    test_a_read_sent_before_a_select_is_stale();
    test_the_sequence_wrapping_in_the_stale_rule();
    test_a_build_that_cannot_read_the_track();
    test_a_refused_select_is_not_the_end_of_live_control();
    test_no_read_unless_live();
    test_asks_for_live_control_until_answered();
    test_keepalive_while_live();
    test_track_and_play_are_requests_and_keep_the_lease();
    test_play_refused_by_a_digitone_without_it();
    test_remote_control_off();
    test_a_digitone_without_live_control();
    test_the_lease_running_out();
    test_a_stranger_and_noise();
    test_the_note_push();
    test_the_clock_wrapping();
    test_protocol_11_signals_are_read_and_the_first_status_is_the_baseline();
    test_protocol_11_needs_124_bytes_and_protocol_11();
    test_protocol_11_gives_the_active_track_and_a_select_is_not_overridden_by_an_older_status();
    test_protocol_11_quiet_digitone_drops_to_the_fallback_rates();
    test_the_lpcmd_commands_add_no_request_to_the_quiet_state();
    test_protocol_11_an_edit_reads_once_at_the_status_answer();
    test_protocol_11_a_mute_change_reads_the_mixer_not_the_steps();
    test_protocol_12_reads_the_mixer_counter_and_11_is_unchanged();
    test_protocol_12_quiet_reads_the_mixer_only_on_the_5_s_fallback();
    test_protocol_12_a_counter_change_reads_the_mixer_once_within_a_pass();
    test_protocol_10_digitone_keeps_the_old_rates();
    test_protocol_11_unanswered_digitone_sends_only_the_retries();
    test_protocol_14_reads_the_cue_from_byte_125();
    test_protocol_12_has_no_cue_and_nothing_is_sent();
    test_cue_set_request_bytes_and_one_request_per_call();
    test_cue_set_reply_is_the_state_after_and_marks_an_ack();
    test_cue_set_status_2_4_5_are_not_retried();
    test_cue_set_reply_to_a_digitone_that_answers_2_does_not_stop_the_mixer_writes();
    printf("test_dn2live: %d checks, %d failed\n", checks, fails);
    return fails;
}
