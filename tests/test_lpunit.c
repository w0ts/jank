/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests of jank's Launchpad core built as another unit builds it (docs/launchpad.md, "Using the core on another unit"): tests/lpunit_unity.c, the FM-1's file set as
 * one unit, its own scales (tests/lpunit/), the clips page. tests/run.sh builds it with the FM-1's configuration (JLN_TRACKS 15, JLCL_TRACKS 4, Record, no Delete) and
 * with 4 tracks; the checks follow the configuration. Exit status: the number of failed checks. */
#include <stdio.h>
#include <string.h>
#if JLAPP_UNIT_RT                      /* the run-time core (jank_lpunit.h JLAPP_UNIT_RT), built apart by tests/run.sh, driving the FM-1's descriptor: the same checks */
#include "jank_lpapp_int.h"            /* (jlapp_say: the unity build sees it too) */
#include "jank_lpscales.h"
#include "lprt_fm1.h"
#else
#include "lpunit_unity.c"
#endif

static int fails, checks;
#define CHECK(c)                                                  \
    do {                                                          \
        checks++;                                                 \
        if (!(c)) {                                               \
            printf("FAIL %s:%d: %s\n", __func__, __LINE__, #c);   \
            fails++;                                              \
        }                                                         \
    } while (0)

#define TOP_UP 0u
#define TOP_DOWN 1u
#define TOP_LEFT 2u
#define TOP_RIGHT 3u
#define TOP_NOTE 5u

static struct jlapp t_fresh(void)
{
    struct jlapp a;
    jlapp_init(&a, jls_get(JLS_MAJOR));
    jlapp_set_live(&a, JDL_LIVE, 1, 1);
    jlapp_tick(&a, 1000);
    return a;
}

static size_t t_ev(struct jlapp *a, uint8_t kind, uint8_t x, uint8_t y, uint8_t idx, uint8_t v, struct jlapp_act out[2])
{
    struct jlx_ev e = {kind, y, x, idx, v};
    memset(out, 0, 2 * sizeof *out);
    return jlapp_on_lpx_acts(a, &e, out, 2);
}

static size_t t_pad(struct jlapp *a, uint8_t x, uint8_t y, uint8_t v, struct jlapp_act out[2]) { return t_ev(a, JLX_PAD, x, y, 0, v, out); }

static size_t t_button(struct jlapp *a, uint8_t kind, uint8_t idx, uint8_t v)
{
    struct jlapp_act o[2];
    return t_ev(a, kind, 0, 0, idx, v, o);
}

static uint8_t t_colour(const struct jlapp *a, uint8_t x, uint8_t y)
{
    struct jlx_frame f;
    jlapp_frame(a, &f);
    return f.led[JLX_PAD0 + y * 8u + x].color;
}

static const char *t_msg(struct jlapp *a)
{
    static char m[JLAPP_MSG_MAX];
    if (!jlapp_take_message(a, m, sizeof m))
        m[0] = 0;
    return m;
}

/* the track a pad of the bottom rows stands for: 1-8 in the upper of two rows (one row up to 8 tracks) */
static unsigned t_track(uint8_t x, uint8_t y) { return (JLAPP_TRACK_ROWS - 1u - y) * 8u + x; }

static void test_the_configuration(void)
{
    CHECK(JLAPP_CLIPS == 1 && JLCL_SLOTS == 16u && JLCL_TRACKS <= 7u && JLN_TRACKS <= 16u);
    CHECK(JLAPP_TRACK_ROWS == (JLN_TRACKS > 8u ? 2u : 1u) && JLMX_BANKS == JLAPP_TRACK_ROWS);
    CHECK(jls_count() == 16u && jls_get(JLS_MINOR) && !strcmp(jls_get(JLS_MINOR)->name, "MIN") && jls_mask(JLS_MAJOR) == 0xAB5u);
    CHECK(!JLN_NO_TRACK(JLN_TRACKS - 1u) && JLN_NO_TRACK(JLN_TRACKS) == (JLN_TRACKS < 16u));   /* (constant 0 with 16) */
}

/* the track pads (TRIGGER and SELECT) and the select overlay: the unit's tracks, the rest dark and doing nothing */
static void test_track_pads_stop_at_the_units_tracks(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    a.track_pads = JLAPP_TRACKS_TRIGGER;
    for (uint8_t y = 0; y < JLAPP_TRACK_ROWS; y++)
        for (uint8_t x = 0; x < 8u; x++) {
            unsigned t = t_track(x, y);
            size_t n = t_pad(&a, x, y, 100, o);
            if (t < JLN_TRACKS) {
                CHECK(n == 1 && o[0].kind == JLAPP_ACT_TRACK_ON && o[0].track == t);
                CHECK(t_colour(&a, x, y) == JLAPP_COLOR_TRIG_PLAYING);
                CHECK(t_pad(&a, x, y, 0, o) == 1 && o[0].kind == JLAPP_ACT_TRACK_OFF && o[0].track == t);
                CHECK(t_colour(&a, x, y) == (t == 0 ? JLAPP_COLOR_TRIG_CURRENT : JLAPP_COLOR_TRIG_IDLE));
            } else {
                CHECK(n == 0 && a.track_held == 0 && t_colour(&a, x, y) == 0);
                CHECK(t_pad(&a, x, y, 0, o) == 0);
            }
        }
    a.track_pads = JLAPP_TRACKS_SELECT;
    for (uint8_t y = 0; y < JLAPP_TRACK_ROWS; y++)
        for (uint8_t x = 0; x < 8u; x++) {
            unsigned t = t_track(x, y), before = a.n.track;
            size_t n = t_pad(&a, x, y, 100, o);
            if (t < JLN_TRACKS)
                CHECK(a.n.track == t && n == (t != before) && (!n || (o[0].kind == JLAPP_ACT_SELECT && o[0].track == t)));
            else
                CHECK(n == 0 && a.n.track == before && t_colour(&a, x, y) == 0);
            CHECK(t_pad(&a, x, y, 0, o) == 0);
        }
    /* right to the last track: the right arrow dims there; the overlay shows the tracks, dark past them */
    a = t_fresh();
    for (unsigned i = 0; i < 20u; i++)
        t_button(&a, JLX_TOP, TOP_RIGHT, 127), t_button(&a, JLX_TOP, TOP_RIGHT, 0);
    {
        struct jlx_frame f;
        jlapp_frame(&a, &f);
        CHECK(a.n.track == JLN_TRACKS - 1u && f.led[JLX_TOP0 + TOP_RIGHT].color == JLAPP_COLOR_ARROW_OFF);
        for (uint8_t y = 0; y < JLAPP_TRACK_ROWS; y++)
            for (uint8_t x = 0; x < 8u; x++)
                CHECK((f.led[JLX_PAD0 + y * 8u + x].color == 0) == (t_track(x, y) >= JLN_TRACKS));
    }
    CHECK(JLAPP_TRACK_ROWS == 1u || t_colour(&a, 0, JLAPP_TRACK_ROWS) != 0);   /* (above the overlay: notes) */
}

/* the scale page: its track rows select the unit's tracks; its scales are the unit's 16, one page pad */
static void test_the_scale_page(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    t_button(&a, JLX_TOP, TOP_NOTE, 127);
    for (uint8_t y = 0; y < JLAPP_TRACK_ROWS; y++)
        for (uint8_t x = 0; x < 8u; x++) {
            unsigned t = t_track(x, y), before = a.n.track;
            size_t n = t_pad(&a, x, y, 100, o);
            if (t < JLN_TRACKS) {
                CHECK(a.n.track == t && n == (t != before ? 1u : 0u) && t_colour(&a, x, y) == JLAPP_COLOR_TRACK_CURRENT);
            } else {
                CHECK(n == 0 && a.n.track == before && t_colour(&a, x, y) == 0);
            }
        }
    CHECK(t_colour(&a, 0, 4) == JLAPP_AMBER && t_colour(&a, 1, 4) == 0 && t_colour(&a, 2, 4) == 0);   /* one page pad: 16 scales */
    CHECK(t_colour(&a, 1, 3) == JLAPP_BLUE && t_colour(&a, 0, 3) == JLAPP_BLUE_THIRD);                 /* MAJ (1) is on, CHR (0) off */
    CHECK(t_pad(&a, 2, 6, 100, o) == 1 && o[0].kind == JLAPP_ACT_SCALE && o[0].note == JLS_MINOR && o[0].vel == 9);   /* the relative scale: A MIN, the unit's index */
    CHECK(!strcmp(t_msg(&a), "A MIN"));
    CHECK(t_pad(&a, 7, 2, 100, o) == 1 && o[0].note == 15 && !strcmp(t_msg(&a), "SCALE DIMWH"));
    CHECK(t_pad(&a, 1, 4, 100, o) == 0 && !strcmp(t_msg(&a), ""));             /* no second page */
}

/* the drum step quadrant: the unit's tracks, the rest dark and doing nothing */
static void test_the_drum_quadrant(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    t_button(&a, JLX_TOP, 6, 127);
    t_button(&a, JLX_TOP, 6, 127);
    CHECK(a.mode == JLAPP_MODE_STEP && a.step_kind == JLST_DRUM);
    for (uint8_t y = 0; y < 4u; y++)
        for (uint8_t x = 0; x < 4u; x++) {
            unsigned t = (3u - y) * 4u + x, before = a.n.track;
            size_t n = t_pad(&a, x, y, 100, o);
            if (t < JLN_TRACKS) {
                CHECK(a.n.track == t && n == (t != before ? 2u : 1u) && o[n - 1u].kind == JLAPP_ACT_TRACK_ON && o[n - 1u].track == t);
                CHECK(t_colour(&a, x, y) == JLST_COLOR_TRACK_PLAYING);
                CHECK(t_pad(&a, x, y, 0, o) == 1 && o[0].kind == JLAPP_ACT_TRACK_OFF);
                CHECK(t_colour(&a, x, y) == JLST_COLOR_TRACK_CURRENT);
            } else {
                CHECK(n == 0 && a.n.track == before && t_colour(&a, x, y) == 0 && t_pad(&a, x, y, 0, o) == 0);
            }
        }
}

static void t_mixer(struct jlapp *a)
{
    struct jdl_mixer m;
    memset(&m, 0, sizeof m);
    for (unsigned t = 0; t < JDL_TRACKS; t++)
        m.t[t].level = m.t[t].pan = 64;
    t_button(a, JLX_TOP, 7, 127);
    jlapp_on_mixer(a, &m);
}

/* the mixer: one bank of 8 per 8 tracks (8 + 7 for 15), columns and mute / solo pads past the last track dark and doing nothing */
static void test_the_mixer(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    struct jlx_frame f;
    t_mixer(&a);
    t_msg(&a);
    jlapp_frame(&a, &f);
    CHECK(a.mode == JLAPP_MODE_MIXER && f.led[JLX_TOP0 + TOP_UP].color == JLAPP_COLOR_ARROW_OFF);
    CHECK(f.led[JLX_TOP0 + TOP_DOWN].color == (JLMX_BANKS > 1u ? JLAPP_COLOR_ARROW_ON : JLAPP_COLOR_ARROW_OFF));
    for (unsigned b = 0; b < JLMX_BANKS; b++) {
        for (uint8_t x = 0; x < 8u; x++) {
            unsigned t = b * 8u + x;
            size_t n = t_pad(&a, x, 2, 100, o);                    /* the overview's mute row */
            if (t < JLN_TRACKS) {
                CHECK(n == 1 && o[0].kind == JLAPP_ACT_MUTE && (unsigned)(o[0].note | o[0].step << 8) == 1u << t && t_colour(&a, x, 7) == JLMX_COLOR_VOL);
                t_pad(&a, x, 2, 100, o);           /* back */
            } else {
                CHECK(n == 0 && t_colour(&a, x, 7) == 0 && t_colour(&a, x, 2) == 0);
            }
        }
        t_button(&a, JLX_TOP, TOP_DOWN, 127);
        if (b + 1u < JLMX_BANKS) {
            char want[JLAPP_MSG_MAX];
            snprintf(want, sizeof want, "TRACKS 9-%u", (unsigned)JLN_TRACKS);
            CHECK(!strcmp(t_msg(&a), want));
        } else {
            CHECK(!strcmp(t_msg(&a), ""));                         /* no bank further */
        }
    }
    t_button(&a, JLX_SIDE, 5, 127);                                /* scene 6: mute, solo and cue, the 6 lower rows (y 5 .. 0): mute 1-8, 9-16, solo 1-8, 9-16, cue 1-8, 9-16 */
    CHECK(a.mix.view == JLMX_MUTE);
    for (uint8_t y = 0; y < 6u; y++)
        for (uint8_t x = 0; x < 8u; x++) {
            unsigned t = (y & 1u ? 0u : 8u) + x;
            unsigned group = (5u - y) / 2u;                        /* 0 mute, 1 solo, 2 cue */
            size_t n = t_pad(&a, x, y, 100, o);
            if (group < 2u) {
                CHECK(n == (t < JLN_TRACKS ? 1u : 0u) && (t < JLN_TRACKS) == (t_colour(&a, x, y) != 0));
                if (n)
                    CHECK(o[0].kind == JLAPP_ACT_MUTE && o[0].op == (group == 1u) && (unsigned)(o[0].note | o[0].step << 8) == 1u << t);
                if (n)
                    t_pad(&a, x, y, 100, o);                       /* back */
            } else {
                CHECK(n == 0 && (t < JLN_TRACKS) == (t_colour(&a, x, y) != 0));   /* a cue pad: the first tap is only remembered */
            }
        }
}

static struct jlcl_track t_clip(uint8_t playing, uint8_t queued, uint16_t filled)
{
    struct jlcl_track c = {playing, queued, filled};
    return c;
}

/* the clips page: the unit's tracks in columns, 16 slots in two halves of 8, the scenes on the right, lights from the unit's news */
static void test_the_clips_page(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    struct jlcl_track c[JLCL_TRACKS];
    struct jlx_frame f;
    memset(c, 0, sizeof c);
    for (unsigned t = 0; t < JLCL_TRACKS; t++)
        c[t] = t_clip(JLCL_NONE, JLCL_NONE, 0);
    jlapp_frame(&a, &f);
    t_button(&a, JLX_TOP, 4, 127);
    t_button(&a, JLX_TOP, 4, 0);                                   /* a short press: the page */
    CHECK(a.mode == JLAPP_MODE_SESSION && !strcmp(t_msg(&a), "SESSION SLOTS 1-8"));
    for (uint8_t y = 0; y < 8u; y++)
        for (uint8_t x = 0; x < 8u; x++)
            CHECK(t_colour(&a, x, y) == 0);                        /* nothing playing yet (jlapp_init: none) */
    c[0] = t_clip(2, JLCL_NONE, 1u << 0 | 1u << 2 | 1u << 9);
    if (JLCL_TRACKS > 1u)
        c[1] = t_clip(JLCL_NONE, 5, 1u << 5);
    if (JLCL_TRACKS > 2u)
        c[2] = t_clip(3, JLCL_STOP, 1u << 3);
    jlapp_on_clips(&a, c, 1u << 0 | 1u << 9);
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_PAD0 + 5 * 8 + 0].color == JLCL_COLOR_PLAYING && f.led[JLX_PAD0 + 5 * 8 + 0].mode == JLX_PULSE);   /* slot 3 of track 1 plays */
    CHECK(f.led[JLX_PAD0 + 7 * 8 + 0].color == JLCL_COLOR_FILLED && f.led[JLX_PAD0 + 7 * 8 + 0].mode == JLX_STATIC);
    CHECK(f.led[JLX_PAD0 + 6 * 8 + 0].color == 0);
    CHECK(JLCL_TRACKS < 2u || (f.led[JLX_PAD0 + 2 * 8 + 1].color == JLCL_COLOR_PLAYING && f.led[JLX_PAD0 + 2 * 8 + 1].mode == JLX_FLASH && f.led[JLX_PAD0 + 2 * 8 + 1].alt == 0));
    CHECK(JLCL_TRACKS < 3u || (f.led[JLX_PAD0 + 4 * 8 + 2].color == JLCL_COLOR_PLAYING && f.led[JLX_PAD0 + 4 * 8 + 2].mode == JLX_FLASH));   /* a stop queued */
    CHECK(f.led[JLX_PAD0 + 7 * 8 + 7].color == JLCL_COLOR_SCENE && f.led[JLX_PAD0 + 6 * 8 + 7].color == 0);
    for (uint8_t y = 0; y < 8u; y++)
        for (uint8_t x = JLCL_TRACKS; x < 7u; x++)
            CHECK(f.led[JLX_PAD0 + y * 8u + x].color == 0);        /* no track there */
    CHECK(f.led[JLX_TOP0 + TOP_UP].color == JLAPP_COLOR_ARROW_OFF && f.led[JLX_TOP0 + TOP_DOWN].color == JLAPP_COLOR_ARROW_ON);
    /* presses: a slot, the playing slot (a stop), a scene, a column with no track, a release */
    CHECK(t_pad(&a, 0, 3, 100, o) == 1 && o[0].kind == JLAPP_ACT_CLIP && o[0].track == 0 && o[0].note == 4 && o[0].vel == 0 && !strcmp(t_msg(&a), "TRACK 1 CLIP 5"));
    CHECK(t_pad(&a, 0, 3, 0, o) == 0);
    CHECK(t_pad(&a, 0, 5, 100, o) == 1 && o[0].kind == JLAPP_ACT_CLIP && o[0].note == JLCL_NONE && !strcmp(t_msg(&a), "TRACK 1 STOP"));
    t_pad(&a, 0, 5, 0, o);
    CHECK(t_pad(&a, 7, 6, 100, o) == 1 && o[0].kind == JLAPP_ACT_SCENE && o[0].note == 1 && !strcmp(t_msg(&a), "SCENE 2"));
    t_pad(&a, 7, 6, 0, o);
    CHECK(JLCL_TRACKS > 6u || t_pad(&a, 6, 0, 100, o) == 0);
    CHECK(JLCL_TRACKS < 4u || (t_pad(&a, JLCL_TRACKS - 1u, 0, 100, o) == 1 && o[0].track == JLCL_TRACKS - 1u && o[0].note == 7));
    /* down: slots and scenes 9-16 */
    t_button(&a, JLX_TOP, TOP_DOWN, 127);
    CHECK(JLAPP_SESS_HALF(&a) == 1 && !strcmp(t_msg(&a), "SLOTS 9-16"));
    t_button(&a, JLX_TOP, TOP_DOWN, 127);
    CHECK(!strcmp(t_msg(&a), ""));
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_PAD0 + 6 * 8 + 0].color == JLCL_COLOR_FILLED && f.led[JLX_PAD0 + 6 * 8 + 7].color == JLCL_COLOR_SCENE);   /* slot 10, scene 10 */
    CHECK(f.led[JLX_PAD0 + 5 * 8 + 0].color == 0 && f.led[JLX_PAD0 + 7 * 8 + 7].color == 0);
    CHECK(f.led[JLX_TOP0 + TOP_UP].color == JLAPP_COLOR_ARROW_ON && f.led[JLX_TOP0 + TOP_DOWN].color == JLAPP_COLOR_ARROW_OFF);
    CHECK(t_pad(&a, 0, 0, 100, o) == 1 && o[0].note == 15 && !strcmp(t_msg(&a), "TRACK 1 CLIP 16"));
    t_pad(&a, 0, 0, 0, o);
    CHECK(t_pad(&a, 7, 7, 100, o) == 1 && o[0].kind == JLAPP_ACT_SCENE && o[0].note == 8);
    t_pad(&a, 7, 7, 0, o);
    t_button(&a, JLX_TOP, TOP_UP, 127);
    CHECK(JLAPP_SESS_HALF(&a) == 0 && !strcmp(t_msg(&a), "SLOTS 1-8"));
    /* the scene buttons on the page: start / stop only, the unit's transport */
    CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_START_STOP, 127, o) == 1 && o[0].kind == JLAPP_ACT_TRANSPORT && !strcmp(t_msg(&a), "START"));
    jlapp_set_transport(&a, 1);
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_START_STOP].color == JLAPP_GREEN && f.led[JLX_SIDE0 + JLAPP_SIDE_DELETE].color == 0);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_UNDO].color == 0 && f.led[JLX_SIDE0 + JLAPP_SIDE_REDO].color == 0);   /* (the page keeps UNDO and REDO dark too) */
    jlapp_set_undo(&a, 1, 1);
    CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_UNDO, 127, o) == 0 && t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_REDO, 127, o) == 0);   /* nor do they act there */
    t_button(&a, JLX_TOP, 4, 127);
    t_button(&a, JLX_TOP, 4, 0);
    CHECK(a.mode == JLAPP_MODE_NOTE && !strcmp(t_msg(&a), "SESSION OFF"));
}

/* a note held when the page opens still ends there */
static void test_a_note_held_into_the_clips_page_ends(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    CHECK(t_pad(&a, 0, 3, 100, o) == 1 && o[0].kind == JLAPP_ACT_NOTE_ON);
    t_button(&a, JLX_TOP, 4, 127);
    t_button(&a, JLX_TOP, 4, 0);
    CHECK(a.mode == JLAPP_MODE_SESSION && t_pad(&a, 0, 3, 0, o) == 1 && o[0].kind == JLAPP_ACT_NOTE_OFF);
}

/* a unit without Record or Delete (JLAPP_RECORD 0, JLAPP_ERASE 0): the button dark, doing nothing, each by its own switch */
static void test_record_and_delete_absent(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    struct jlx_frame f;
    if (!JLAPP_ERASE) {
        CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_DELETE, 127, o) == 0 && t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_DELETE, 0, o) == 0 && !a.erase_on);
        jlapp_frame(&a, &f);
        CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_DELETE].color == 0);
    }
    if (!JLAPP_RECORD) {
        CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_RECORD, 127, o) == 0 && !strcmp(t_msg(&a), ""));
        jlapp_frame(&a, &f);
        CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == 0);
    }
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_START_STOP].color == JLAPP_GREEN_THIRD);
}

/* Delete on the FM-1 (the User 2026-11-29: "we need it on fm1 too"): scene 4 held asks for JLAPP_ACT_ERASE (track, vel 1), let go ends it (vel 0), PINK held / PINK_THIRD, in Note mode and the step
 * modes; the mixer's scene 4 is a view; the page keeps it dark */
static void test_delete_present(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    struct jlx_frame f;
    if (!JLAPP_ERASE)
        return;
    a.n.track = 2;
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_DELETE].color == JLAPP_PINK_THIRD);
    CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_DELETE, 127, o) == 1 && o[0].kind == JLAPP_ACT_ERASE && o[0].track == 2 && o[0].vel == 1 && a.erase_on);
    CHECK(!strcmp(t_msg(&a), JLAPP_TXT_DELETE));                                          /* the unit's own text: the FM-1's long one in its 32-character buffer, else the Digitone's 19 */
    CHECK(JLAPP_MSG_MAX > 21u ? !strcmp(JLAPP_TXT_DELETE, "DELETE NOTE UNDER PLAYHEAD") : !strcmp(JLAPP_TXT_DELETE, "DEL NOTE UNDER HEAD"));
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_DELETE].color == JLAPP_PINK);
    CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_DELETE, 0, o) == 1 && o[0].kind == JLAPP_ACT_ERASE && o[0].track == 2 && o[0].vel == 0 && !a.erase_on);
    t_button(&a, JLX_TOP, 6, 127);                                                        /* the step mode */
    CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_DELETE, 127, o) == 1 && o[0].vel == 1);
    CHECK(t_pad(&a, 0, 7, 100, o) == 0);                                                  /* (steps are not read: nothing to toggle) */
    t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_DELETE, 0, o);
    t_button(&a, JLX_TOP, 7, 127);                                                        /* the mixer: scene 4 is a view, not Delete */
    CHECK(a.mode == JLAPP_MODE_MIXER && t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_DELETE, 127, o) == 0 && !a.erase_on);
}

/* UNDO and REDO (the User 2026-11-29: "undo redo of course (on the scene button)", "we use top ones"): scenes 1 and 2 in Note and the step modes; the act only when the unit has a level, else EMPTY;
 * AMBER_THIRD / LIGHT_BLUE_THIRD lit, bright for JLAPP_UNDO_FLASH_MS after a press that did something; the mixer's scenes are views and the page keeps them dark */
static void test_undo_redo(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    struct jlx_frame f;
    jlapp_frame(&a, &f);
    if (!JLAPP_UNDO) {
        CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_UNDO].color == 0 && f.led[JLX_SIDE0 + JLAPP_SIDE_REDO].color == 0);
        jlapp_set_undo(&a, 1, 1);
        CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_UNDO, 127, o) == 0 && !strcmp(t_msg(&a), ""));
        return;
    }
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_UNDO].color == JLAPP_COLOR_UNDO_DIM && f.led[JLX_SIDE0 + JLAPP_SIDE_REDO].color == JLAPP_COLOR_REDO_DIM);
    CHECK(JLAPP_COLOR_UNDO_DIM == 11u && JLAPP_COLOR_UNDO == 9u && JLAPP_COLOR_REDO == 37u && JLAPP_COLOR_REDO_DIM == 39u);
    t_msg(&a);
    CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_UNDO, 127, o) == 0 && !strcmp(t_msg(&a), "EMPTY"));   /* nothing to undo: no act, no flash */
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_UNDO].color == JLAPP_COLOR_UNDO_DIM);
    CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_REDO, 127, o) == 0 && !strcmp(t_msg(&a), "EMPTY"));
    jlapp_set_undo(&a, 1, 0);
    jlapp_tick(&a, 2000);
    CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_UNDO, 127, o) == 1 && o[0].kind == JLAPP_ACT_UNDO && !strcmp(t_msg(&a), "UNDO"));
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_UNDO].color == JLAPP_COLOR_UNDO && f.led[JLX_SIDE0 + JLAPP_SIDE_REDO].color == JLAPP_COLOR_REDO_DIM);   /* the flash */
    jlapp_tick(&a, 2000 + JLAPP_UNDO_FLASH_MS);
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_UNDO].color == JLAPP_COLOR_UNDO_DIM);
    CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_UNDO, 0, o) == 0);                          /* a release is nothing */
    CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_REDO, 127, o) == 1 && o[0].kind == JLAPP_ACT_REDO && !strcmp(t_msg(&a), "REDO"));   /* (an undo made a redo level) */
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_REDO].color == JLAPP_COLOR_REDO);
    t_button(&a, JLX_TOP, 6, 127);                                                        /* the step modes have them too */
    jlapp_set_undo(&a, 1, 1);
    CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_UNDO, 127, o) == 1 && o[0].kind == JLAPP_ACT_UNDO);
    t_button(&a, JLX_TOP, 7, 127);                                                        /* the mixer: scenes are views */
    CHECK(a.mode == JLAPP_MODE_MIXER && t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_UNDO, 127, o) == 0);
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_UNDO].color != JLAPP_COLOR_UNDO_DIM || a.mix.view == 0);
}

/* Record HELD on a unit that draws the ring itself (the FM-1, JLAPP_RECHOLD_UNIT): 0.7 s after the press the ring starts (JLAPP_ACT_REC_RING vel 1: the unit undoes the arm and draws the panel's ring), 1.3 s later the clear
 * (JLAPP_ACT_REC_CLEAR, once); let go before: the ring is cancelled (vel 0) and nothing is cleared; a tap only arms. Else (the Digitone's way: a MESSAGE bar and STEP clears) the same timing from the message */
static size_t t_pump(struct jlapp *a, uint32_t t, struct jlapp_act *o)
{
    jlapp_tick(a, t);
    memset(o, 0, JLMX_SLIDES * sizeof *o);
    return jlapp_pump_acts(a, o, JLMX_SLIDES);
}
static void test_record_held(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2], p[JLMX_SLIDES];
    uint32_t t;
    if (!JLAPP_RECORD || !JLAPP_RECHOLD)
        return;
    a.n.track = 1;
    CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_RECORD, 127, o) == 1 && o[0].kind == JLAPP_ACT_RECORD && o[0].vel == 1);   /* the press arms at once, on both units */
    for (t = 1020; t < 1700; t += 20)
        CHECK(t_pump(&a, t, p) == 0);
    if (JLAPP_RECHOLD_UNIT) {
        CHECK(t_pump(&a, 1700, p) == 1 && p[0].kind == JLAPP_ACT_REC_RING && p[0].vel == 1 && p[0].track == 1);
        for (t = 1720; t < 3000; t += 20)
            CHECK(t_pump(&a, t, p) == 0);
        CHECK(t_pump(&a, 3000, p) == 1 && p[0].kind == JLAPP_ACT_REC_CLEAR && p[0].track == 1);
        CHECK(t_pump(&a, 3020, p) == 0 && t_pump(&a, 6000, p) == 0);                     /* once: held on, nothing more */
        CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_RECORD, 0, o) == 0);                   /* the release after the clear: nothing to cancel */
        /* let go with the ring filling: cancelled */
        t_pump(&a, 7000, p);
        CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_RECORD, 127, o) == 1);
        CHECK(t_pump(&a, 7700, p) == 1 && p[0].kind == JLAPP_ACT_REC_RING && p[0].vel == 1);
        CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_RECORD, 0, o) == 1 && o[0].kind == JLAPP_ACT_REC_RING && o[0].vel == 0 && o[0].track == 1);
        for (t = 7720; t < 11000; t += 20)
            CHECK(t_pump(&a, t, p) == 0);
        /* a tap: no ring */
        CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_RECORD, 127, o) == 1);
        CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_RECORD, 0, o) == 0);
        for (t = 11020; t < 14000; t += 20)
            CHECK(t_pump(&a, t, p) == 0);
        /* the Launchpad goes away with the ring filling: cancelled by the release acts */
        t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_RECORD, 127, o);
        CHECK(t_pump(&a, 14800, p) == 1 && p[0].kind == JLAPP_ACT_REC_RING && p[0].vel == 1);
        {
            struct jlapp_act r[JLAPP_PADS + JLN_TRACKS + 1u];
            size_t n = jlapp_release_acts(&a, r, sizeof r / sizeof r[0]), i, rings = 0;
            for (i = 0; i < n; i++)
                rings += r[i].kind == JLAPP_ACT_REC_RING && r[i].vel == 0;
            CHECK(rings == 1);
        }
    } else {
        CHECK(t_pump(&a, 1700, p) == 1 && p[0].kind == JLAPP_ACT_RECORD && p[0].vel == 0);   /* the Digitone's: the arm undone by RECORD, the ring a message bar */
        CHECK(!strncmp(t_msg(&a), "CLEAR T2 ", 9));
    }
}

/* The FM-1's Record (the User 2026-11-29: "just like the DN2's"): arms and disarms through JLAPP_ACT_RECORD, lit RED when armed or recording, from the unit's own state
 * (jlapp_set_record each pass); on the pages the Digitone has it on (Note, the step modes, the scale page, the colour chart), not the mixer or the clips page */
static void test_record_present(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    struct jlx_frame f;
    if (!JLAPP_RECORD)
        return;
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED_THIRD);                 /* off: dim red */
    CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_RECORD, 127, o) == 1 && o[0].kind == JLAPP_ACT_RECORD && o[0].vel == 1 && !strcmp(t_msg(&a), "RECORD ON"));
    t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_RECORD, 0, o);
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED);
    jlapp_tick(&a, 1000u + JLAPP_RECORD_HOLD_MS);
    jlapp_set_record(&a, 1, 1, 0, 0);                                                     /* the unit's own state: not armed (its REC key, or a refusal): the light follows */
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED_THIRD && !a.record_on);
    jlapp_set_record(&a, 1, 1, JDL_REC_ARMED, 0);                                         /* armed from the panel */
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED);
    CHECK(t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_RECORD, 127, o) == 1 && o[0].vel == 0);     /* a press while armed: off */
    jlapp_tick(&a, 5000);
    jlapp_set_record(&a, 1, 1, JDL_REC_RECORDING, 0);                                     /* recording */
    CHECK(a.record_on);
    t_button(&a, JLX_TOP, 4, 127);                                                        /* the Session (clips) page: no Record, dark */
    t_button(&a, JLX_TOP, 4, 0);
    CHECK(a.mode == JLAPP_MODE_SESSION && t_ev(&a, JLX_SIDE, 0, 0, JLAPP_SIDE_RECORD, 127, o) == 0);
    jlapp_frame(&a, &f);
    CHECK(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == 0);
}

/* the arrows to track t (from wherever the current one is) */
static void t_to_track(struct jlapp *a, unsigned t)
{
    for (unsigned guard = 0; a->n.track != t && guard < 20u; guard++) {
        uint8_t arrow = a->n.track < t ? TOP_RIGHT : TOP_LEFT;
        t_button(a, JLX_TOP, arrow, 127);
        t_button(a, JLX_TOP, arrow, 0);
    }
}

/* The step mode follows the current track with the parts and lanes layout (the User 2026-11-29: "we autoswitch the stepseq based on the current track ... no tapping on custom"): the drum
 * track and its lanes are DRUM (the yellow lane quadrant), a part MELODIC (the keyboard), by the arrows, a lane pad and the FM-1's panel (follow); the first frame already shows it; Custom only
 * enters the step mode, no message. Without the layout (the Digitone) Custom still toggles. */
static void test_the_step_mode_follows_the_track(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    uint8_t keyboard_pad;
    if (JLN_TRACKS < JLN_LANE0 + JLN_LANES)
        return;
    jlapp_set_lane_layout(&a, 1);
    t_msg(&a);
    t_button(&a, JLX_TOP, 6, 127);
    CHECK(a.mode == JLAPP_MODE_STEP && a.step_kind == JLST_MELODIC && !strcmp(t_msg(&a), ""));   /* the part's mode, nothing said */
    keyboard_pad = t_colour(&a, 0, 0);
    CHECK(keyboard_pad != JLST_COLOR_TRACK_IDLE);
    t_button(&a, JLX_TOP, 6, 127);                                                        /* Custom again: unchanged */
    CHECK(a.mode == JLAPP_MODE_STEP && a.step_kind == JLST_MELODIC && !strcmp(t_msg(&a), ""));
    t_button(&a, JLX_TOP, TOP_RIGHT, 127);                                                /* the arrows: P1 -> P2 -> P3 stay melodic, the drum track is DRUM, in the first frame after the press */
    t_button(&a, JLX_TOP, TOP_RIGHT, 0);
    t_button(&a, JLX_TOP, TOP_RIGHT, 127);
    t_button(&a, JLX_TOP, TOP_RIGHT, 0);
    CHECK(a.n.track == 2 && a.step_kind == JLST_MELODIC && t_colour(&a, 0, 0) == keyboard_pad);
    t_button(&a, JLX_TOP, TOP_RIGHT, 127);
    t_button(&a, JLX_TOP, TOP_RIGHT, 0);
    CHECK(a.n.track == JLN_DRUM_TRACK && a.step_kind == JLST_DRUM && t_colour(&a, 0, 0) == JLST_COLOR_TRACK_IDLE);
    t_msg(&a);
    t_button(&a, JLX_TOP, 6, 127);
    CHECK(a.mode == JLAPP_MODE_STEP && a.step_kind == JLST_DRUM && !strcmp(t_msg(&a), ""));
    CHECK(t_pad(&a, 1, 1, 100, o) == 2 && a.n.track == JLN_LANE0 + 5u && a.step_kind == JLST_DRUM);   /* a lane pad: still the lanes */
    t_pad(&a, 1, 1, 0, o);
    t_button(&a, JLX_TOP, TOP_LEFT, 127);                                                 /* the arrows from a lane: the part before the drum track, melodic */
    t_button(&a, JLX_TOP, TOP_LEFT, 0);
    CHECK(a.n.track == JLN_DRUM_TRACK - 1u && a.step_kind == JLST_MELODIC && t_colour(&a, 0, 0) == keyboard_pad);
    /* the FM-1's panel with FOLLOW on: the track changes under the Launchpad, in the step mode */
    a.follow = 1;
    jlapp_tick(&a, 5000);
    jlapp_on_active_track(&a, JLN_DRUM_TRACK);
    CHECK(a.n.track == JLN_DRUM_TRACK && a.step_kind == JLST_DRUM && t_colour(&a, 0, 0) == JLST_COLOR_TRACK_IDLE);
    jlapp_tick(&a, 9000);
    jlapp_on_active_track(&a, 1);
    CHECK(a.n.track == 1 && a.step_kind == JLST_MELODIC && t_colour(&a, 0, 0) == keyboard_pad);
    /* the layout off: Custom toggles melodic / drum as ever, and says so */
    {
        struct jlapp b = t_fresh();
        t_msg(&b);
        t_button(&b, JLX_TOP, 6, 127);
        CHECK(b.step_kind == JLST_MELODIC && !strcmp(t_msg(&b), "MELODIC STEP"));
        t_button(&b, JLX_TOP, 6, 127);
        CHECK(b.step_kind == JLST_DRUM && !strcmp(t_msg(&b), "DRUM STEP"));
        t_button(&b, JLX_TOP, TOP_RIGHT, 127);                                            /* (the track does not change it) */
        CHECK(b.step_kind == JLST_DRUM);
    }
}

/* the parts and lanes layout on the FM-1's configuration (15 tracks: the 4, then the drum track's lanes): the lanes 4..13, the colours, 4 track pads; a unit with fewer tracks does not take it */
static void test_the_lanes_layout(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    if (JLN_TRACKS < JLN_LANE0 + JLN_LANES)
        return;
    jlapp_set_lane_layout(&a, 1);
    t_button(&a, JLX_TOP, 6, 127);                                                        /* Custom: the step mode, the track's (a part: melodic) */
    CHECK(a.mode == JLAPP_MODE_STEP && a.step_kind == JLST_MELODIC);
    t_to_track(&a, JLN_DRUM_TRACK);                                                       /* the drum track: the step mode is DRUM at once */
    CHECK(a.mode == JLAPP_MODE_STEP && a.step_kind == JLST_DRUM);
    /* the drum step mode's quadrant: the 10 lanes YELLOW (the kick bottom left), the top row and the two spare pads dark: no part pads (the User 2026-11-29: useless and confusing) */
    CHECK(t_colour(&a, 0, 3) == 0 && t_colour(&a, 1, 3) == 0 && t_colour(&a, 2, 3) == 0 && t_colour(&a, 3, 3) == 0 && t_colour(&a, 0, 0) == 13u && t_colour(&a, 1, 2) == 13u && t_colour(&a, 2, 2) == 0 && t_colour(&a, 3, 2) == 0);
    CHECK(t_pad(&a, 0, 3, 100, o) == 0 && t_pad(&a, 2, 3, 100, o) == 0 && a.n.track == JLN_DRUM_TRACK);   /* (a dark pad does nothing) */
    t_pad(&a, 0, 3, 0, o);
    t_pad(&a, 2, 3, 0, o);
    CHECK(t_pad(&a, 1, 1, 100, o) == 2 && o[0].kind == JLAPP_ACT_SELECT && o[0].track == JLN_LANE0 + 5u && o[1].kind == JLAPP_ACT_TRACK_ON);   /* lane 6: x 1, y 1 */
    CHECK(t_colour(&a, 1, 1) == 5u);                                                      /* down: RED */
    t_pad(&a, 1, 1, 0, o);
    CHECK(t_colour(&a, 1, 1) == 21u);                                                     /* GREEN: the lane shown */
    t_button(&a, JLX_TOP, TOP_NOTE, 127);
    t_button(&a, JLX_TOP, TOP_NOTE, 0);                                                   /* Note mode: the 4 tracks, the lane is the drum track */
    CHECK(a.mode == JLAPP_MODE_NOTE && a.n.track == JLN_DRUM_TRACK);
    a.track_pads = JLAPP_TRACKS_SELECT;
    /* Note mode on the drum track: the lower-left 4x4 is the drum step mode's (the lanes YELLOW, the rest dark), over the track pads; nothing else is lit (test_note_mode_on_the_drum_track_lights_only_the_lanes) */
    CHECK(t_colour(&a, 0, 3) == 0 && t_colour(&a, 2, 3) == 0 && t_colour(&a, 3, 3) == 0 && t_colour(&a, 0, 0) == 13u && t_colour(&a, 3, 1) == 13u && t_colour(&a, 1, 2) == 13u && t_colour(&a, 2, 2) == 0);
    CHECK(t_pad(&a, 1, 1, 100, o) == 1 && o[0].kind == JLAPP_ACT_TRACK_ON && o[0].track == JLN_LANE0 + 5u && a.n.track == JLN_DRUM_TRACK);   /* lane 6 plays, no select */
    CHECK(t_colour(&a, 1, 1) == 5u);
    CHECK(t_pad(&a, 1, 1, 0, o) == 1 && o[0].kind == JLAPP_ACT_TRACK_OFF && t_colour(&a, 1, 1) == 13u);
    CHECK(t_pad(&a, 2, 3, 100, o) == 0 && a.n.track == JLN_DRUM_TRACK);                                                                      /* (the part pads are gone) */
    t_pad(&a, 2, 3, 0, o);
    t_button(&a, JLX_TOP, TOP_LEFT, 127);                                                                                      /* the arrows choose the part */
    t_button(&a, JLX_TOP, TOP_LEFT, 0);
    CHECK(a.n.track == 2);
    CHECK(t_colour(&a, 0, 1) == 39u && t_colour(&a, 2, 1) == 37u && t_colour(&a, 3, 1) == 15u && t_colour(&a, 4, 1) == 0 && t_colour(&a, 7, 0) == 0);   /* a part: the 4 track pads, no lanes */
    CHECK(t_pad(&a, 4, 1, 100, o) == 0 && a.n.track == 2);
}

/* a frame's bottom two rows, as one number per pad */
static void t_rows(const struct jlapp *a, uint8_t out[16])
{
    for (uint8_t y = 0; y < 2u; y++)
        for (uint8_t x = 0; x < 8u; x++)
            out[y * 8u + x] = t_colour(a, x, y);
}

/* The glitch the User saw on the FM-1 (2026-11-29: "on synth tracks the bottom 2 rows are strange and then fix themselves"): after a track change the Note mode's keyboard was painted over by
 * the track pads (4 lit, 12 dark) for JLAPP_SELECT_MS, then came back. With the parts and lanes layout the first frame after the change is already the keyboard */
static void test_note_mode_track_change_keeps_the_keyboard(void)
{
    struct jlapp a = t_fresh();
    uint8_t before[16], after[16];
    if (JLN_TRACKS < JLN_LANE0 + JLN_LANES)
        return;
    jlapp_set_lane_layout(&a, 1);
    t_button(&a, JLX_TOP, TOP_NOTE, 127);
    t_button(&a, JLX_TOP, TOP_NOTE, 0);
    CHECK(a.mode == JLAPP_MODE_NOTE && a.n.track == 0);
    t_rows(&a, before);
    CHECK(before[0] != 0 && before[8] != 0);                                              /* (the keyboard's bottom rows are lit) */
    t_button(&a, JLX_TOP, TOP_RIGHT, 127);                                                /* the arrow: part 2, in this very frame */
    t_button(&a, JLX_TOP, TOP_RIGHT, 0);
    CHECK(a.n.track == 1);
    t_rows(&a, after);
    CHECK(!memcmp(before, after, sizeof before));
    a.follow = 1;
    jlapp_tick(&a, 1000u + JLAPP_FOLLOW_HOLD_MS + 1u);
    jlapp_on_active_track(&a, 2);                                                         /* the FM-1's panel changes the part (follow): the same */
    CHECK(a.n.track == 2);
    t_rows(&a, after);
    CHECK(!memcmp(before, after, sizeof before));
    jlapp_tick(&a, 1000u + JLAPP_SELECT_MS + 1500u);
    t_rows(&a, after);
    CHECK(!memcmp(before, after, sizeof before));                                         /* (and nothing changes when the second is over) */
    /* the Digitone's layout keeps its overlay (the layout flag off) */
    {
        struct jlapp d = t_fresh();
        uint8_t d0[16], d1[16];
        t_button(&d, JLX_TOP, TOP_NOTE, 127);
        t_button(&d, JLX_TOP, TOP_NOTE, 0);
        t_rows(&d, d0);
        t_button(&d, JLX_TOP, TOP_RIGHT, 127);
        t_button(&d, JLX_TOP, TOP_RIGHT, 0);
        t_rows(&d, d1);
        CHECK(memcmp(d0, d1, sizeof d0) != 0);
    }
}

/* Note mode on the drum track (the User 2026-11-29: "only the yellow pads, all the rest dark"): the 10 lanes and nothing else on the 64 pads; a press anywhere else does nothing; the arrows
 * and the scene buttons are as they were */
static void test_note_mode_on_the_drum_track_lights_only_the_lanes(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    struct jlx_frame f;
    unsigned lit = 0, k;
    if (JLN_TRACKS < JLN_LANE0 + JLN_LANES)
        return;
    jlapp_set_lane_layout(&a, 1);
    t_button(&a, JLX_TOP, TOP_NOTE, 127);
    t_button(&a, JLX_TOP, TOP_NOTE, 0);
    for (k = 0; k < 3u; k++) {
        t_button(&a, JLX_TOP, TOP_RIGHT, 127);
        t_button(&a, JLX_TOP, TOP_RIGHT, 0);
    }
    CHECK(a.mode == JLAPP_MODE_NOTE && a.n.track == JLN_DRUM_TRACK);
    for (k = 0; k < 2u; k++) {                                                            /* (the first frame after the change, and a second later) */
        jlapp_tick(&a, 1000u + k * 1500u);
        jlapp_frame(&a, &f);
        lit = 0;
        for (uint8_t y = 0; y < 8u; y++)
            for (uint8_t x = 0; x < 8u; x++) {
                uint8_t c = f.led[JLX_PAD0 + y * 8u + x].color;
                lit += c != 0;
                if (x < 4u && y < 3u && y * 4u + x < JLN_LANES)
                    CHECK(c == JLST_COLOR_TRACK_IDLE);                                    /* a lane: yellow */
                else
                    CHECK(c == 0);                                                        /* everything else: dark */
            }
        CHECK(lit == JLN_LANES);
    }
    for (uint8_t y = 0; y < 8u; y++)                                                      /* a press on any other pad: no act, no selection, no light */
        for (uint8_t x = 0; x < 8u; x++) {
            if (x < 4u && y < 3u && y * 4u + x < JLN_LANES)
                continue;
            CHECK(t_pad(&a, x, y, 100, o) == 0 && a.n.track == JLN_DRUM_TRACK);
            CHECK(t_pad(&a, x, y, 0, o) == 0);
        }
    CHECK(t_pad(&a, 1, 1, 100, o) == 1 && o[0].kind == JLAPP_ACT_TRACK_ON && o[0].track == JLN_LANE0 + 5u);   /* a lane plays */
    CHECK(t_colour(&a, 1, 1) == JLST_COLOR_TRACK_PLAYING);
    CHECK(t_pad(&a, 1, 1, 0, o) == 1 && o[0].kind == JLAPP_ACT_TRACK_OFF);
    jlapp_frame(&a, &f);                                                                  /* the arrows and the scene buttons are as they were: not pads */
    CHECK(f.led[JLX_TOP0 + 2].color != 0 && f.led[JLX_TOP0 + 3].color != 0 && f.led[JLX_SIDE0 + JLAPP_SIDE_START_STOP].color != 0);
    t_button(&a, JLX_TOP, TOP_LEFT, 127);                                                 /* and a part is one arrow away */
    t_button(&a, JLX_TOP, TOP_LEFT, 0);
    CHECK(a.n.track == JLN_DRUM_TRACK - 1u);
}

/* the drum step mode's and the melodic step mode's (on the drum track) quadrant: the 10 lanes and no part pads */
static void test_step_quadrant_has_no_part_pads(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    if (JLN_TRACKS < JLN_LANE0 + JLN_LANES)
        return;
    jlapp_set_lane_layout(&a, 1);
    t_button(&a, JLX_TOP, 6, 127);                                                        /* Custom: the step mode */
    t_to_track(&a, JLN_DRUM_TRACK);                                                       /* the drum track: the drum step mode */
    CHECK(a.step_kind == JLST_DRUM && JLN_PARTS == 3u);
    for (uint8_t x = 0; x < 4u; x++) {
        CHECK(t_colour(&a, x, 3) == 0);
        CHECK(t_pad(&a, x, 3, 100, o) == 0 && a.n.track == JLN_DRUM_TRACK);
        t_pad(&a, x, 3, 0, o);
    }
    CHECK(t_pad(&a, 3, 0, 100, o) == 2 && o[0].kind == JLAPP_ACT_SELECT && o[0].track == JLN_LANE0 + 3u);   /* a lane: the drum track is current */
    t_pad(&a, 3, 0, 0, o);
    t_msg(&a);
    t_button(&a, JLX_TOP, 6, 127);                                                        /* Custom again: no toggle with the layout (the User 2026-11-29), no message */
    CHECK(a.mode == JLAPP_MODE_STEP && a.step_kind == JLST_DRUM && !strcmp(t_msg(&a), ""));
    for (uint8_t x = 0; x < 4u; x++)
        CHECK(t_colour(&a, x, 3) == 0);
    CHECK(t_colour(&a, 0, 0) == JLST_COLOR_TRACK_IDLE || t_colour(&a, 0, 0) == JLST_COLOR_TRACK_CURRENT);
    t_button(&a, JLX_TOP, TOP_LEFT, 127);                                                 /* a part: the arrows (from a lane they step from the drum track) */
    t_button(&a, JLX_TOP, TOP_LEFT, 0);
    CHECK(a.n.track == JLN_DRUM_TRACK - 1u && a.step_kind == JLST_MELODIC);
}

/* the messages' own formatter (no stdio): %s, %u, upper case, 7-bit, cut at 20 */
static void test_the_formatter(void)
{
    struct jlapp a = t_fresh();
    char m[JLAPP_MSG_MAX];
    jlapp_say(&a, "ab %s=%u", "cD", 0u);
    CHECK(!strcmp(t_msg(&a), "AB CD=0"));
    jlapp_say(&a, "%u %u", 4294967295u, 10u);
    CHECK(!strcmp(t_msg(&a), "4294967295 10"));
    jlapp_say(&a, "%s", "a long message that is cut");
    CHECK(JLAPP_MSG_MAX > 21u ? !strcmp(t_msg(&a), "A LONG MESSAGE THAT IS CUT") : !strcmp(t_msg(&a), "A LONG MESSAGE THAT "));   /* cut at the unit's buffer (20 characters, the FM-1's 31) */
    jlapp_say(&a, "%s", "a long message that is cut off at the end of the buffer, always");
    CHECK(strlen(t_msg(&a)) == JLAPP_MSG_MAX - 1u);
    jlapp_say(&a, "TAB\tHERE\x80");
    CHECK(!strcmp(t_msg(&a), "TAB?HERE?"));
    jlapp_say(&a, "x%uy", 123u);
    CHECK(jlapp_take_message(&a, m, 3) == 2 && !strcmp(m, "X1") && jlapp_take_message(&a, m, sizeof m) == 0);
    CHECK(jlx_has("Launchpad X MIDI", "Launchpad X") && !jlx_has("Launchpad", "Launchpad X") && jlx_has("", "") && jlx_has("ab", "") && !jlx_has("", "a"));
}

/* The FM-1 (Optimist 2026-11-26: "the X only", fixed velocity and the remembered settings out): the X alone is found, the other models are not; the scale page's pad 3 is
 * dark and does nothing, a pad plays at its press's velocity. The 4-track build keeps them (jank's defaults) */
static void test_x_only_and_no_fixed_velocity(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    CHECK(jlx_model_find("Launchpad X MIDI") == &jlx_models[0] && !jlx_model_find("Launchpad Pro MK3"));
    CHECK((jlx_model_find("Launchpad Mini MK3") == NULL) == JLX_ONLY_X && (JLX_ONLY_X ? JLX_MODELS == 1u : JLX_MODELS > 1u));
    t_button(&a, JLX_TOP, TOP_NOTE, 127);
    t_msg(&a);
    CHECK(t_pad(&a, 2, 7, 100, o) == 0 && (t_colour(&a, 2, 7) == 0) == !JLAPP_FIXED_VEL && !strcmp(t_msg(&a), JLAPP_FIXED_VEL ? "FIXED VELOCITY ON" : ""));
    t_button(&a, JLX_TOP, TOP_NOTE, 0);
    a.no_vel = 1;                      /* (a Mini MK3's pads: fixed unless the X alone is built) */
    CHECK(t_pad(&a, 0, JLAPP_TRACK_ROWS + 1u, 77, o) == 1 && o[0].kind == JLAPP_ACT_NOTE_ON && o[0].vel == (JLAPP_FIXED_VEL || !JLX_ONLY_X ? 0 : 77));
}

/* ---- GRID SPEED, MUTE and SOLO (the User 2026-11-29: scenes 3, 6 and 7 of Note and the step modes). The FM-1 has all three and a step's mute (JLAPP_GRID, JLAPP_STEP_MUTE); the unit says the masks and the division itself ---- */

static uint8_t t_side(const struct jlapp *a, uint8_t idx)
{
    struct jlx_frame f;
    jlapp_frame(a, &f);
    return f.led[JLX_SIDE0 + idx].color;
}

static size_t t_scene(struct jlapp *a, uint8_t idx, uint8_t v, struct jlapp_act o[2]) { return t_ev(a, JLX_SIDE, 0, 0, idx, v, o); }

static void t_trig_pages(struct jlapp *a)                      /* the current track's pages 0..2: a trig on every 4th step */
{
    struct jdl_page pg;
    memset(&pg, 0, sizeof pg);
    pg.track = a->n.track;
    pg.pages = 3;
    pg.length = 48;
    for (unsigned p = 0; p < 3u; p++) {
        pg.page = (uint8_t)p;
        for (unsigned i = 0; i < 16u; i++) {
            pg.step[i].trig = i % 4u == 0;
            pg.step[i].note = (uint8_t)(40u + i);
        }
        jlapp_on_page(a, &pg);
    }
}

static void test_grid_speed(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    struct jlx_frame f;
    CHECK(JLAPP_SIDE_GRID == 2 && JLAPP_COLOR_GRID == 48 && JLAPP_COLOR_GRID_DIM == 51 && JLAPP_GRID_FLASH_MS == 150u);
    jlapp_set_masks(&a, 0, 0);
    jlapp_set_grid(&a, JLAPP_GRID_16);
    if (!JLAPP_GRID) {                                         /* the Digitone has no such command: dark, nothing, no message */
        CHECK(t_side(&a, JLAPP_SIDE_GRID) == 0);
        t_msg(&a);
        CHECK(t_scene(&a, JLAPP_SIDE_GRID, 127, o) == 0 && !strcmp(t_msg(&a), ""));
        return;
    }
    CHECK(t_side(&a, JLAPP_SIDE_GRID) == JLAPP_COLOR_GRID_DIM);
    t_msg(&a);
    CHECK(t_scene(&a, JLAPP_SIDE_GRID, 127, o) == 1 && o[0].kind == JLAPP_ACT_GRID && o[0].track == a.n.track && o[0].note == JLAPP_GRID_32 && !strcmp(t_msg(&a), "GRID 1/32"));   /* 1/16 -> 1/32 */
    CHECK(t_side(&a, JLAPP_SIDE_GRID) == JLAPP_COLOR_GRID);    /* the flash */
    jlapp_tick(&a, 1000 + JLAPP_GRID_FLASH_MS);
    CHECK(t_side(&a, JLAPP_SIDE_GRID) == JLAPP_COLOR_GRID_DIM);
    CHECK(t_scene(&a, JLAPP_SIDE_GRID, 0, o) == 0 && !strcmp(t_msg(&a), ""));   /* a release is nothing */
    CHECK(t_scene(&a, JLAPP_SIDE_GRID, 127, o) == 1 && o[0].note == JLAPP_GRID_4 && !strcmp(t_msg(&a), "GRID 1/4"));   /* round */
    CHECK(t_scene(&a, JLAPP_SIDE_GRID, 127, o) == 1 && o[0].note == JLAPP_GRID_8 && !strcmp(t_msg(&a), "GRID 1/8"));
    CHECK(t_scene(&a, JLAPP_SIDE_GRID, 127, o) == 1 && o[0].note == JLAPP_GRID_16 && !strcmp(t_msg(&a), "GRID 1/16"));
    jlapp_set_grid(&a, JLAPP_GRID_OTHER);                      /* a division that is none of the four (a triplet): 1/16 next */
    CHECK(t_scene(&a, JLAPP_SIDE_GRID, 127, o) == 1 && o[0].note == JLAPP_GRID_16 && !strcmp(t_msg(&a), "GRID 1/16"));
    jlapp_set_grid(&a, 77);
    CHECK(a.grid == JLAPP_GRID_OTHER);
    jlapp_set_grid(&a, JLAPP_GRID_8);                          /* the unit's word is the current track's: a press goes on from it */
    CHECK(t_scene(&a, JLAPP_SIDE_GRID, 127, o) == 1 && o[0].note == JLAPP_GRID_16);
    t_button(&a, JLX_TOP, 6, 127);                             /* the step modes have it too */
    CHECK(a.mode == JLAPP_MODE_STEP && t_scene(&a, JLAPP_SIDE_GRID, 127, o) == 1 && o[0].note == JLAPP_GRID_32);
    t_button(&a, JLX_TOP, 7, 127);                             /* the mixer's scenes are views */
    CHECK(a.mode == JLAPP_MODE_MIXER && t_scene(&a, JLAPP_SIDE_GRID, 127, o) == 0);
    jlapp_frame(&a, &f);
    t_button(&a, JLX_TOP, 4, 127);                             /* the Session page keeps it dark */
    t_button(&a, JLX_TOP, 4, 0);
    t_button(&a, JLX_TOP, 7, 127);
    t_button(&a, JLX_TOP, 4, 127);
    t_button(&a, JLX_TOP, 4, 0);
    if (a.mode == JLAPP_MODE_SESSION) {
        CHECK(t_side(&a, JLAPP_SIDE_GRID) == 0 && t_scene(&a, JLAPP_SIDE_GRID, 127, o) == 0);
    }
    if (JLN_TRACKS >= JLN_LANE0 + JLN_LANES) {                 /* a lane being the current track: the act names it (the unit gives the drum track's division) */
        struct jlapp b = t_fresh();
        jlapp_set_lane_layout(&b, 1);
        t_to_track(&b, JLN_DRUM_TRACK);
        t_button(&b, JLX_TOP, 6, 127);
        t_pad(&b, 1, 1, 127, o);
        t_pad(&b, 1, 1, 0, o);
        jlapp_set_masks(&b, 0, 0);
        jlapp_set_grid(&b, JLAPP_GRID_16);
        CHECK(b.n.track == JLN_LANE0 + 5u && t_scene(&b, JLAPP_SIDE_GRID, 127, o) == 1 && o[0].track == JLN_LANE0 + 5u && o[0].note == JLAPP_GRID_32);
    }
}

static void test_mute_in_note_mode(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    uint8_t row = (uint8_t)(JLAPP_TRACK_ROWS - 1u);            /* the tracks 1..8 row of the bottom two */
    unsigned lanes = JLN_TRACKS >= JLN_LANE0 + JLN_LANES;
    CHECK(JLAPP_SIDE_MUTE == 5 && JLAPP_COLOR_MUTE == 13 && JLAPP_COLOR_MUTE_DIM == 15);
    if (lanes)
        jlapp_set_lane_layout(&a, 1);
    jlapp_set_masks(&a, 0x4u, 0);
    CHECK(!jlapp_masks_wanted(&a));                            /* the unit says them itself */
    CHECK(t_side(&a, JLAPP_SIDE_MUTE) == JLAPP_COLOR_MUTE_DIM);
    CHECK(t_scene(&a, JLAPP_SIDE_MUTE, 127, o) == 0 && a.mute_on && t_side(&a, JLAPP_SIDE_MUTE) == JLAPP_COLOR_MUTE);   /* held: bright */
    CHECK(t_colour(&a, 2, row) == JLAPP_COLOR_MUTED_PAD && t_colour(&a, 0, row) != JLAPP_COLOR_MUTED_PAD && t_colour(&a, 1, row) != JLAPP_COLOR_MUTED_PAD);
    if (lanes)
        CHECK(t_colour(&a, 5, row) == 0 && t_colour(&a, 0, 0) == 0);   /* the 4 tracks only (the parts and the drum track) */
    t_msg(&a);
    CHECK(t_pad(&a, 1, row, 127, o) == 1 && o[0].kind == JLAPP_ACT_MUTE && o[0].op == 0 && o[0].note == 0x06 && o[0].step == 0 && !strcmp(t_msg(&a), "MUTE TRACK 2"));
    CHECK(t_colour(&a, 1, row) == JLAPP_COLOR_MUTED_PAD);
    CHECK(t_pad(&a, 1, row, 0, o) == 0);
    jlapp_set_masks(&a, 0x6u, 0);                              /* the unit's own word, as it applied it: stays */
    CHECK(t_pad(&a, 1, row, 127, o) == 1 && o[0].note == 0x04 && !strcmp(t_msg(&a), "UNMUTE TRACK 2"));
    t_pad(&a, 1, row, 0, o);
    CHECK(t_scene(&a, JLAPP_SIDE_MUTE, 0, o) == 0 && !a.mute_on && t_side(&a, JLAPP_SIDE_MUTE) == JLAPP_COLOR_MUTE_DIM);   /* let go: the mutes stay as set */
    CHECK(t_colour(&a, 1, row) != JLAPP_COLOR_MUTED_PAD || lanes);
    jlapp_tick(&a, 2000);
    jlapp_set_masks(&a, 0x0u, 0);                              /* (another hand unmuted it: the unit says so) */
    t_scene(&a, JLAPP_SIDE_MUTE, 127, o);
    CHECK(t_colour(&a, 2, row) != JLAPP_COLOR_MUTED_PAD);
    CHECK(t_pad(&a, 7, row, 127, o) == 0 || JLN_TRACKS > 7u);  /* a pad past the unit's last track: nothing */
    t_scene(&a, JLAPP_SIDE_MUTE, 0, o);
    if (!lanes)
        return;
    /* the drum track in Note mode: the lanes are the pads, Mute held + a lane pad mutes that lane (whole drum track: from a part's track pads) */
    t_to_track(&a, JLN_DRUM_TRACK);
    jlapp_tick(&a, 4000);
    t_scene(&a, JLAPP_SIDE_MUTE, 127, o);
    CHECK(t_colour(&a, 0, 0) == JLST_COLOR_TRACK_IDLE);
    t_msg(&a);
    CHECK(t_pad(&a, 0, 0, 127, o) == 1 && o[0].kind == JLAPP_ACT_MUTE && o[0].note == (uint8_t)(1u << JLN_LANE0) && o[0].step == (uint8_t)((1u << JLN_LANE0) >> 8) && !strcmp(t_msg(&a), "MUTE LANE 1"));
    CHECK(t_colour(&a, 0, 0) == JLAPP_COLOR_MUTED_PAD && a.track_held == 0);   /* it plays nothing */
    t_pad(&a, 0, 0, 0, o);
    CHECK(t_pad(&a, 2, 2, 127, o) == 0 && t_pad(&a, 5, 5, 127, o) == 0);      /* a spare pad, a dark one */
    t_pad(&a, 2, 2, 0, o);
    t_pad(&a, 5, 5, 0, o);
    t_scene(&a, JLAPP_SIDE_MUTE, 0, o);
    CHECK(t_pad(&a, 0, 0, 127, o) == 1 && o[0].kind == JLAPP_ACT_TRACK_ON && o[0].track == JLN_LANE0);   /* Mute let go: the lane plays again */
    t_pad(&a, 0, 0, 0, o);
}

static void test_solo(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    unsigned lanes = JLN_TRACKS >= JLN_LANE0 + JLN_LANES;
    CHECK(JLAPP_SIDE_SOLO == 6 && JLAPP_COLOR_SOLO == JLMX_COLOR_SOLO && JLAPP_COLOR_SOLO_DIM == JLMX_COLOR_NOSOLO);
    if (lanes)
        jlapp_set_lane_layout(&a, 1);
    jlapp_set_masks(&a, 0, 0);
    CHECK(t_side(&a, JLAPP_SIDE_SOLO) == JLAPP_COLOR_SOLO_DIM);
    t_msg(&a);
    CHECK(t_scene(&a, JLAPP_SIDE_SOLO, 127, o) == 1 && o[0].kind == JLAPP_ACT_MUTE && o[0].op == 1 && o[0].note == 0x01 && !strcmp(t_msg(&a), "SOLO TRACK 1"));
    CHECK(t_side(&a, JLAPP_SIDE_SOLO) == JLAPP_COLOR_SOLO);    /* lit while the current track is soloed */
    CHECK(t_scene(&a, JLAPP_SIDE_SOLO, 0, o) == 0);
    CHECK(t_scene(&a, JLAPP_SIDE_SOLO, 127, o) == 1 && o[0].op == 1 && o[0].note == 0 && !strcmp(t_msg(&a), "UNSOLO TRACK 1") && t_side(&a, JLAPP_SIDE_SOLO) == JLAPP_COLOR_SOLO_DIM);
    t_scene(&a, JLAPP_SIDE_SOLO, 0, o);
    t_button(&a, JLX_TOP, 6, 127);                             /* the step modes too */
    CHECK(t_scene(&a, JLAPP_SIDE_SOLO, 127, o) == 1 && o[0].op == 1);
    t_scene(&a, JLAPP_SIDE_SOLO, 0, o);
    t_button(&a, JLX_TOP, 5, 127);
    t_button(&a, JLX_TOP, 5, 0);
    if (!lanes)
        return;
    jlapp_tick(&a, 3000);
    jlapp_set_masks(&a, 0, 0);
    t_to_track(&a, JLN_DRUM_TRACK);                            /* Note mode on the drum track: the whole drum track */
    CHECK(a.mode == JLAPP_MODE_NOTE && t_scene(&a, JLAPP_SIDE_SOLO, 127, o) == 1 && o[0].note == (uint8_t)(1u << JLN_DRUM_TRACK) && !strcmp(t_msg(&a), "SOLO DRUM"));
    CHECK(t_side(&a, JLAPP_SIDE_SOLO) == JLAPP_COLOR_SOLO);
    t_scene(&a, JLAPP_SIDE_SOLO, 0, o);
    jlapp_tick(&a, 5000);
    jlapp_set_masks(&a, 0, 0);
    t_button(&a, JLX_TOP, 6, 127);                             /* the drum step mode, a lane chosen: that lane (the unit has lane solo) */
    t_pad(&a, 1, 1, 127, o);
    t_pad(&a, 1, 1, 0, o);
    t_msg(&a);
    CHECK(a.n.track == JLN_LANE0 + 5u && t_scene(&a, JLAPP_SIDE_SOLO, 127, o) == 1 && o[0].note == (uint8_t)(1u << (JLN_LANE0 + 5u)) && !strcmp(t_msg(&a), "SOLO LANE 6"));
    CHECK(t_side(&a, JLAPP_SIDE_SOLO) == JLAPP_COLOR_SOLO);
    t_scene(&a, JLAPP_SIDE_SOLO, 0, o);
}

static void test_the_chord_gesture_in_the_melodic_step_mode(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    jlapp_tick(&a, 1000);
    t_button(&a, JLX_TOP, 6, 127);
    t_button(&a, JLX_TOP, 6, 0);
    CHECK(a.mode == JLAPP_MODE_STEP && a.step_kind == JLST_MELODIC);
    t_trig_pages(&a);
    jlapp_set_live(&a, JDL_LIVE, 0, 1);                        /* (no PLAY: the keys do not sound, only the step is written) */
    t_msg(&a);
    CHECK(t_pad(&a, 1, 7, 127, o) == 0);                       /* a melodic step pad held: nothing written yet */
    CHECK(t_pad(&a, 0, 0, 127, o) == 1 && o[0].kind == JLAPP_ACT_STEP && o[0].op == JDL_STEP_ADD && o[0].step == 1 && o[0].len == 1 && a.step.note == -1);   /* an unlit key adds its note; not a picked key */
    CHECK(t_colour(&a, 0, 0) == JLST_COLOR_CHORD);              /* and it is lit now */
    t_pad(&a, 0, 0, 0, o);
    for (unsigned i = 1; i < JLAPP_CHORD_MAX; i++)
        CHECK(t_pad(&a, (uint8_t)(i % 4u), (uint8_t)(i / 4u), 127, o) == 1 && o[0].op == JDL_STEP_ADD && o[0].len == 0);
    CHECK(!t_msg(&a)[0]);
    CHECK(t_pad(&a, 0, 3, 127, o) == 0 && !strcmp(t_msg(&a), "CHORD FULL"));   /* one more: said, nothing written */
    CHECK(t_pad(&a, 0, 0, 127, o) == 1 && o[0].op == JDL_STEP_REMOVE);         /* a lit key leaves */
    t_pad(&a, 1, 7, 0, o);                                     /* the step let go: the gesture is over */
    CHECK(t_pad(&a, 0, 3, 127, o) == 0 && !t_msg(&a)[0] && a.step.note >= 0);   /* a key picks again */
    t_pad(&a, 0, 3, 0, o);
    /* a unit that cannot add or remove (the Digitone today): a key sets or clears the one note */
    jlapp_set_chord_add(&a, 0);
    t_pad(&a, 2, 7, 127, o);
    CHECK(t_pad(&a, 0, 0, 127, o) == 1 && o[0].op == JDL_STEP_NOTE && o[0].step == 2);
    t_pad(&a, 0, 0, 0, o);
    t_pad(&a, 2, 7, 0, o);
    jlapp_set_chord_add(&a, 1);
}

/* the held step's notes are read (the Digitone's STEP NOTES) only when the unit says it can: once at the start of a hold and once after each key, never otherwise */
static void test_the_held_steps_notes_are_asked_for_once_and_only_when_the_unit_can_give_them(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    struct jdl_step_notes sn;
    uint8_t tr = 99, st = 99;
    jlapp_tick(&a, 1000);
    t_button(&a, JLX_TOP, 6, 127);
    t_button(&a, JLX_TOP, 6, 0);
    CHECK(a.mode == JLAPP_MODE_STEP);
    t_trig_pages(&a);
    jlapp_set_live(&a, JDL_LIVE, 0, 1);
    CHECK(!jlapp_step_notes_due(&a, &tr, &st));                /* nothing held */
    t_pad(&a, 1, 7, 127, o);
    CHECK(!jlapp_step_notes_due(&a, &tr, &st));                /* a unit that never said it can (the FM-1 lists them itself): no read */
    t_pad(&a, 1, 7, 0, o);
    jlapp_set_step_notes(&a, 1);
    t_pad(&a, 1, 7, 127, o);
    CHECK(jlapp_step_notes_due(&a, &tr, &st) && tr == a.n.track && st == 1 && !jlapp_step_notes_due(&a, &tr, &st));   /* once, at the start of the hold */
    memset(&sn, 0, sizeof sn);
    sn.track = a.n.track;
    sn.step = 1;
    sn.n = 2;
    sn.note[0] = 41;
    sn.note[1] = 45;
    sn.vel[0] = sn.vel[1] = sn.len[0] = sn.len[1] = 255;
    jlapp_on_step_notes(&a, &sn);
    CHECK(a.step.pg[0].step[1].listed && a.step.pg[0].step[1].notes == 2 && a.step.pg[0].step[1].chord[1] == 45);
    CHECK(t_pad(&a, 0, 0, 127, o) == 1 && o[0].kind == JLAPP_ACT_STEP);   /* a key writes ... */
    jlapp_tick(&a, 1000 + JLST_NOTES_AFTER_MS - 1u);
    CHECK(!jlapp_step_notes_due(&a, &tr, &st));
    jlapp_tick(&a, 1000 + JLST_NOTES_AFTER_MS);
    CHECK(jlapp_step_notes_due(&a, &tr, &st) && st == 1 && !jlapp_step_notes_due(&a, &tr, &st));   /* ... and is read back once */
    t_pad(&a, 0, 0, 0, o);
    t_pad(&a, 1, 7, 0, o);
    {                                                          /* the rate: 60 s with no hold are 0 reads, 60 s of one hold and no key are exactly 1 (a pass every ms) */
        unsigned reads = 0;
        for (uint32_t t = 2000; t < 62000; t++) {
            jlapp_tick(&a, t);
            reads += jlapp_step_notes_due(&a, &tr, &st) != 0;
        }
        CHECK(reads == 0);
        jlapp_tick(&a, 62000);
        t_pad(&a, 3, 7, 127, o);
        for (uint32_t t = 62000; t < 122000; t++) {
            jlapp_tick(&a, t);
            reads += jlapp_step_notes_due(&a, &tr, &st) != 0;
        }
        CHECK(reads == 1);
        t_pad(&a, 3, 7, 0, o);
    }
    jlapp_set_chord_add(&a, 0);                                /* a Digitone without the chord ops (it refused the first): no list to read */
    t_pad(&a, 2, 7, 127, o);
    CHECK(!jlapp_step_notes_due(&a, &tr, &st));
    t_pad(&a, 2, 7, 0, o);
    jlapp_set_chord_add(&a, 1);
}

static void test_mute_in_the_step_modes(void)
{
    struct jlapp a = t_fresh();
    struct jlapp_act o[2];
    unsigned lanes = JLN_TRACKS >= JLN_LANE0 + JLN_LANES;
    if (lanes)
        jlapp_set_lane_layout(&a, 1);
    jlapp_set_masks(&a, 0, 0);
    jlapp_tick(&a, 1000);
    /* the melodic step mode: Mute held + a step pad mutes the STEP (FM-1), a key does nothing; else it says NO STEP MUTE */
    t_button(&a, JLX_TOP, 6, 127);
    t_button(&a, JLX_TOP, 6, 0);
    CHECK(a.mode == JLAPP_MODE_STEP && a.n.track == 0);
    t_trig_pages(&a);
    t_scene(&a, JLAPP_SIDE_MUTE, 127, o);
    CHECK(t_pad(&a, 0, 1, 127, o) == 0 && a.step.note == -1);  /* a key of the quadrant: nothing, no note picked */
    t_pad(&a, 0, 1, 0, o);
    t_msg(&a);
    if (!JLAPP_STEP_MUTE) {
        jlapp_tick(&a, 5000);
        CHECK(t_pad(&a, 0, 7, 127, o) == 0 && !strcmp(t_msg(&a), "NO STEP MUTE") && a.step.pg[0].step[0].trig == 1);
        t_pad(&a, 0, 7, 0, o);
    } else {
        CHECK(JLST_COLOR_MUTED == 7u && JLST_COLOR_MUTED_CURRENT == 6u);
        CHECK(t_colour(&a, 0, 7) == JLST_COLOR_ON);
        CHECK(t_pad(&a, 0, 7, 127, o) == 1 && o[0].kind == JLAPP_ACT_STEP_MUTE && o[0].track == 0 && o[0].step == 0 && o[0].op == 1 && !t_msg(&a)[0]);
        CHECK(t_colour(&a, 0, 7) == JLST_COLOR_MUTED && a.step.pg[0].step[0].trig == 1);   /* the note stays, it shows dim red */
        t_pad(&a, 0, 7, 0, o);
        CHECK(t_pad(&a, 0, 7, 127, o) == 1 && o[0].kind == JLAPP_ACT_STEP_MUTE && o[0].op == 0 && !t_msg(&a)[0] && t_colour(&a, 0, 7) == JLST_COLOR_ON);
        t_pad(&a, 0, 7, 0, o);
        CHECK(t_pad(&a, 1, 7, 127, o) == 0);                   /* an empty step: nothing to mute, and Mute never sets a trig */
        t_pad(&a, 1, 7, 0, o);
        CHECK(t_pad(&a, 0, 6, 127, o) == 0 || a.step.pg[0].step[8].trig == 1);   /* (pad (0, 6) is step 9 of the page: a trig there mutes) */
        t_pad(&a, 0, 6, 0, o);
        t_pad(&a, 0, 7, 127, o);                               /* mute it again, then let go of Mute: a press edits as ever (clears the trig) */
        t_pad(&a, 0, 7, 0, o);
    }
    t_scene(&a, JLAPP_SIDE_MUTE, 0, o);
    t_pad(&a, 0, 7, 127, o);                                   /* (a melodic step press acts at the release) */
    CHECK(t_pad(&a, 0, 7, 0, o) == 1 && o[0].kind == JLAPP_ACT_STEP && o[0].op == JDL_STEP_CLEAR);
    /* the drum step mode: the quadrant's track / lane pad mutes it (neither selects nor plays) */
    t_button(&a, JLX_TOP, 6, 127);
    if (!lanes) {                                              /* the units without the layout: Custom toggles */
        CHECK(a.step_kind == JLST_DRUM);
        t_scene(&a, JLAPP_SIDE_MUTE, 127, o);
        CHECK(t_pad(&a, 1, 3, 127, o) == 1 && o[0].kind == JLAPP_ACT_MUTE && o[0].note == 0x02 && a.n.track == 0 && !strcmp(t_msg(&a), "MUTE TRACK 2"));
        t_pad(&a, 1, 3, 0, o);
        CHECK(t_pad(&a, 0, 0, 127, o) == 0);                   /* (pad 13 of a 4-track unit: none) */
        t_pad(&a, 0, 0, 0, o);
        t_scene(&a, JLAPP_SIDE_MUTE, 0, o);
        return;
    }
    t_to_track(&a, JLN_DRUM_TRACK);
    CHECK(a.step_kind == JLST_DRUM);
    jlapp_set_masks(&a, 0, 0);
    jlapp_tick(&a, 8000);
    t_scene(&a, JLAPP_SIDE_MUTE, 127, o);
    t_msg(&a);
    CHECK(t_pad(&a, 1, 1, 127, o) == 1 && o[0].kind == JLAPP_ACT_MUTE && o[0].note == (uint8_t)(1u << (JLN_LANE0 + 5u)) && o[0].step == (uint8_t)((1u << (JLN_LANE0 + 5u)) >> 8));
    CHECK(!strcmp(t_msg(&a), "MUTE LANE 6") && a.n.track == JLN_DRUM_TRACK && a.step.track_held == 0);   /* no select, no sound */
    CHECK(t_colour(&a, 1, 1) == JLST_COLOR_MUTED);
    t_pad(&a, 1, 1, 0, o);
    CHECK(t_pad(&a, 3, 2, 127, o) == 0 && t_pad(&a, 5, 1, 127, o) == 0 && a.n.track == JLN_DRUM_TRACK);   /* a spare pad; a loop pad: nothing (a loop pad is no mute pad, but the loop gesture is a press and a release: nothing set) */
    t_pad(&a, 3, 2, 0, o);
    t_pad(&a, 5, 1, 0, o);
    t_scene(&a, JLAPP_SIDE_MUTE, 0, o);
    CHECK(t_pad(&a, 1, 1, 127, o) >= 1 && a.n.track == JLN_LANE0 + 5u);   /* Mute let go: the pad selects the lane as ever */
    t_pad(&a, 1, 1, 0, o);
    CHECK(t_colour(&a, 1, 1) == JLST_COLOR_MUTED_CURRENT || JLAPP_MUTE == 0);   /* muted and chosen: RED_HALF */
    t_trig_pages(&a);
    t_scene(&a, JLAPP_SIDE_MUTE, 127, o);
    if (!JLAPP_STEP_MUTE)
        return;
    t_msg(&a);   /* (the lane press before said its own message: the step press says none) */
    CHECK(t_pad(&a, 0, 7, 127, o) == 1 && o[0].kind == JLAPP_ACT_STEP_MUTE && o[0].track == JLN_LANE0 + 5u && o[0].step == 0 && o[0].op == 1 && !t_msg(&a)[0]);   /* a lane's hit */
    CHECK(t_colour(&a, 0, 7) == JLST_COLOR_MUTED);
    t_pad(&a, 0, 7, 0, o);
    t_scene(&a, JLAPP_SIDE_MUTE, 0, o);
    /* the drum track as a whole (no lane chosen): no hit to name */
    t_button(&a, JLX_TOP, 5, 127);
    t_button(&a, JLX_TOP, 5, 0);
    t_to_track(&a, JLN_DRUM_TRACK);
    t_button(&a, JLX_TOP, 6, 127);
    CHECK(a.n.track == JLN_DRUM_TRACK && a.mode == JLAPP_MODE_STEP);
    t_trig_pages(&a);
    t_scene(&a, JLAPP_SIDE_MUTE, 127, o);
    CHECK(t_pad(&a, 0, 7, 127, o) == 0);
    t_pad(&a, 0, 7, 0, o);
    t_scene(&a, JLAPP_SIDE_MUTE, 0, o);
}

int main(void)
{
    test_the_configuration();
    test_track_pads_stop_at_the_units_tracks();
    test_the_scale_page();
    test_the_drum_quadrant();
    test_the_mixer();
    test_the_clips_page();
    test_a_note_held_into_the_clips_page_ends();
    test_record_and_delete_absent();
    test_record_present();
    test_record_held();
    test_delete_present();
    test_undo_redo();
    test_grid_speed();
    test_mute_in_note_mode();
    test_solo();
    test_the_held_steps_notes_are_asked_for_once_and_only_when_the_unit_can_give_them();
    test_mute_in_the_step_modes();
    test_the_chord_gesture_in_the_melodic_step_mode();
    test_the_lanes_layout();
    test_the_step_mode_follows_the_track();
    test_note_mode_track_change_keeps_the_keyboard();
    test_note_mode_on_the_drum_track_lights_only_the_lanes();
    test_step_quadrant_has_no_part_pads();
    test_the_formatter();
    test_x_only_and_no_fixed_velocity();
    printf("test_lpunit (%u tracks, %u clip columns): %d checks, %d failed\n", (unsigned)JLN_TRACKS, (unsigned)JLCL_TRACKS, checks, fails);
    return fails;
}
