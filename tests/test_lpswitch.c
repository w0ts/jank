/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests of the unit switch (core/jank_lpswitch.h): one Launchpad, two units (the FM-1's descriptor, tests/lpunit/, and the Digitone's, jlunit_dn2), the run-time core.
 * Exit status: the number of failed checks. */
#include <stdio.h>
#include <string.h>
#include "jank_lpapp_int.h"
#include "jank_lpscales_dn2.h"
#include "jank_lpswitch.h"
#include "lpunit/jank_lpscales.h"

static int fails, checks;
#define CHECK(c)                                                  \
    do {                                                          \
        checks++;                                                 \
        if (!(c)) {                                               \
            printf("FAIL %s:%d: %s\n", __func__, __LINE__, #c);   \
            fails++;                                              \
        }                                                         \
    } while (0)

#define TOP_NOTE 5u
#define SCENE(n) ((uint8_t)((n) - 1u))

static struct jlapp s_fm1, s_dn2;
static struct jlsw s_sw;
static struct jlapp_act s_out[JLSW_ACTS_MAX];
static uint8_t s_unit;
static uint32_t s_now = 1000;

static void t_setup(int dn2)
{
    jlapp_init(&s_fm1, &jlunit_fm1, jls_get(JLS_MAJOR));
    jlapp_init(&s_dn2, &jlunit_dn2, jls_dn2_get(JLS_DN2_MAJOR));
    jlapp_set_live(&s_fm1, JDL_LIVE, 1, 1);
    jlapp_set_live(&s_dn2, JDL_LIVE, 1, 1);
    s_now = 1000;
    jlapp_tick(&s_fm1, s_now);
    jlapp_tick(&s_dn2, s_now);
    jlsw_init(&s_sw, &s_fm1, "FM-1", &s_dn2, "DIGITONE");
    if (dn2)
        CHECK(jlsw_set_attached(&s_sw, 1, 1, s_out, JLSW_ACTS_MAX, &s_unit) == 0);
}

static void t_tick(uint32_t ms)
{
    s_now += ms;
    jlapp_tick(&s_fm1, s_now);
    jlapp_tick(&s_dn2, s_now);
}

static size_t t_ev(uint8_t kind, uint8_t x, uint8_t y, uint8_t idx, uint8_t v)
{
    struct jlx_ev e = {kind, y, x, idx, v};
    memset(s_out, 0, sizeof s_out);
    s_unit = 255;
    return jlsw_on_lpx(&s_sw, &e, s_out, JLSW_ACTS_MAX, &s_unit);
}

static size_t t_pad(uint8_t x, uint8_t y, uint8_t v) { return t_ev(JLX_PAD, x, y, 0, v); }
static size_t t_top(uint8_t idx, uint8_t v) { return t_ev(JLX_TOP, 0, 0, idx, v); }
static size_t t_side(uint8_t idx, uint8_t v) { return t_ev(JLX_SIDE, 0, 0, idx, v); }

static const char *t_msg(struct jlapp *a)
{
    static char m[JLAPP_MSG_MAX];
    if (!jlapp_take_message(a, m, sizeof m))
        m[0] = 0;
    return m;
}

static int t_same_frame(const struct jlapp *a)
{
    struct jlx_frame want, got;
    jlapp_frame(a, &want);
    jlsw_frame(&s_sw, &got);
    return !memcmp(&want, &got, sizeof want);
}

/* one unit (no Digitone): the switch is not there: every event and every frame is the FM-1's own, Session + scene 1 is UNDO as ever and Session's release opens the page */
static void test_one_unit_passes_through(void)
{
    struct jlapp ref;
    struct jlapp_act o[JLAPP_ACTS_MAX];
    static const struct jlx_ev evs[] = {
        {JLX_PAD, 3, 3, 0, 100}, {JLX_PAD, 3, 3, 0, 0},        {JLX_TOP, 0, 0, BUTTON_SESSION_IDX, 127}, {JLX_SIDE, 0, 0, SCENE(1), 127},
        {JLX_SIDE, 0, 0, SCENE(1), 0}, {JLX_SIDE, 0, 0, SCENE(2), 127}, {JLX_TOP, 0, 0, BUTTON_SESSION_IDX, 0}, {JLX_PAD, 1, 1, 0, 127},
        {JLX_TOP, 0, 0, BUTTON_SESSION_IDX, 127}, {JLX_TOP, 0, 0, BUTTON_SESSION_IDX, 0}, {JLX_TOP, 0, 0, TOP_NOTE, 127}, {JLX_TOP, 0, 0, TOP_NOTE, 0},
    };
    t_setup(0);
    jlapp_init(&ref, &jlunit_fm1, jls_get(JLS_MAJOR));
    jlapp_set_live(&ref, JDL_LIVE, 1, 1);
    jlapp_tick(&ref, s_now);
    for (size_t i = 0; i < sizeof evs / sizeof evs[0]; i++) {
        size_t n = t_ev(evs[i].kind, evs[i].col, evs[i].row, evs[i].idx, evs[i].value);
        size_t m = jlapp_on_lpx_acts(&ref, &evs[i], o, JLAPP_ACTS_MAX);
        char a[JLAPP_MSG_MAX], b[JLAPP_MSG_MAX];
        CHECK(n == m && s_unit == 0 && (!n || !memcmp(s_out, o, n * sizeof o[0])));
        strcpy(a, t_msg(&s_fm1));
        strcpy(b, t_msg(&ref));
        CHECK(!strcmp(a, b));
        CHECK(t_same_frame(&s_fm1));
        CHECK(!jlsw_take_repaint(&s_sw));
        t_tick(10);
        jlapp_tick(&ref, s_now);
    }
    CHECK(s_fm1.mode == JLAPP_MODE_NOTE && ref.mode == JLAPP_MODE_NOTE);   /* Session + scenes opened the page, the next short press closed it: on both */
    CHECK(jlsw_active(&s_sw) == &s_fm1);
}

/* both units: while Session is held scenes 1 and 2 light (49, 36) over the unit's frame; a short Session press alone still opens the page */
static void test_session_held_lights_the_two_scenes(void)
{
    struct jlx_frame f, u;
    t_setup(1);
    CHECK(t_same_frame(&s_fm1));                       /* (Session not held: the unit's frame) */
    t_top(BUTTON_SESSION_IDX, 127);
    jlsw_frame(&s_sw, &f);
    jlapp_frame(&s_fm1, &u);
    CHECK(f.led[JLX_SIDE0 + 0].color == JLSW_COLOR_UNIT0 && f.led[JLX_SIDE0 + 1].color == JLSW_COLOR_UNIT1);
    CHECK(f.led[JLX_SIDE0 + 0].mode == JLX_STATIC && f.led[JLX_SIDE0 + 1].mode == JLX_STATIC);
    for (unsigned i = 0; i < JLX_LEDS; i++)
        if (i < JLX_SIDE0 || i >= JLX_SIDE0 + 8u)
            CHECK(!memcmp(&f.led[i], &u.led[i], sizeof f.led[i]));
    for (unsigned i = 2; i < 8u; i++)                  /* (scenes 3-8 do nothing while Session is held: dark, the User 2026-12-05) */
        CHECK(f.led[JLX_SIDE0 + i].color == 0u);
    t_tick(100);
    t_top(BUTTON_SESSION_IDX, 0);
    CHECK(s_fm1.mode == JLAPP_MODE_SESSION && t_same_frame(&s_fm1));   /* (a short press: the page, as ever; the overlay is gone) */
}

/* Session held + scene 2: the Digitone. The scene press is eaten (and its release); the FM-1's held notes end through its own output (the acts come back as unit 0's), Session's
 * release opens no page on either unit, the new unit is painted whole and says its name; a pad down at the switch sends its release to the new unit, which ignores it */
static void test_switch_to_the_digitone(void)
{
    t_setup(1);
    CHECK(t_pad(2, 4, 100) == 1 && s_unit == 0 && s_out[0].kind == JLAPP_ACT_NOTE_ON);
    {
        uint8_t note = s_out[0].note, track = s_out[0].track;
        t_top(BUTTON_SESSION_IDX, 127);
        size_t n = t_side(SCENE(2), 127);
        int off = 0;
        CHECK(s_unit == 0);
        for (size_t i = 0; i < n; i++)
            off += s_out[i].kind == JLAPP_ACT_NOTE_OFF && s_out[i].note == note && s_out[i].track == track;
        CHECK(off == 1);
    }
    CHECK(jlsw_active(&s_sw) == &s_dn2);
    CHECK(jlsw_take_repaint(&s_sw) && !jlsw_take_repaint(&s_sw));
    CHECK(!strcmp(t_msg(&s_dn2), "DIGITONE"));
    CHECK(t_side(SCENE(2), 0) == 0);
    t_tick(50);
    CHECK(t_top(BUTTON_SESSION_IDX, 0) == 0);
    CHECK(s_fm1.mode == JLAPP_MODE_NOTE && s_dn2.mode == JLAPP_MODE_NOTE);   /* no Session page anywhere */
    CHECK(!strcmp(t_msg(&s_fm1), "") && !strcmp(t_msg(&s_dn2), ""));
    CHECK(t_pad(2, 4, 0) == 0 && s_unit == 1);         /* the pad held through the switch: the Digitone has nothing to end */
    CHECK(t_pad(2, 4, 100) == 1 && s_unit == 1 && s_out[0].kind == JLAPP_ACT_NOTE_ON);   /* the pads play the Digitone now */
    CHECK(t_same_frame(&s_dn2));
    t_top(BUTTON_SESSION_IDX, 127);                    /* and back: scene 1 */
    t_side(SCENE(1), 127);
    CHECK(jlsw_active(&s_sw) == &s_fm1 && s_unit == 1 && jlsw_take_repaint(&s_sw) && !strcmp(t_msg(&s_fm1), "FM-1"));
    t_side(SCENE(1), 0);
    t_top(BUTTON_SESSION_IDX, 0);
    CHECK(s_fm1.mode == JLAPP_MODE_NOTE && s_dn2.mode == JLAPP_MODE_NOTE);
}

/* both units keep their own state across switches (mode, track, octave) */
static void test_each_unit_keeps_its_state(void)
{
    t_setup(1);
    t_top(6 /* Custom */, 127);
    t_top(6, 0);
    CHECK(s_fm1.mode == JLAPP_MODE_STEP);
    t_top(BUTTON_SESSION_IDX, 127);
    t_side(SCENE(2), 127);
    t_side(SCENE(2), 0);
    t_top(BUTTON_SESSION_IDX, 0);
    t_top(3 /* right */, 127);
    t_top(3, 0);
    CHECK(s_dn2.n.track == 1 && s_fm1.n.track == 0 && s_dn2.mode == JLAPP_MODE_NOTE);
    t_top(BUTTON_SESSION_IDX, 127);
    t_side(SCENE(1), 127);
    t_side(SCENE(1), 0);
    t_top(BUTTON_SESSION_IDX, 0);
    CHECK(s_fm1.mode == JLAPP_MODE_STEP && s_fm1.n.track == 0 && s_dn2.n.track == 1);
}

/* Session held long enough for the colour chart, then a scene: the chart closes, the mode it came from is back (and nothing opens at the release) */
static void test_a_chart_already_open_closes(void)
{
    t_setup(1);
    t_top(BUTTON_SESSION_IDX, 127);
    t_tick(JLAPP_SESSION_HOLD_MS + 10u);
    CHECK(s_fm1.mode == JLAPP_MODE_PALETTE);
    t_side(SCENE(2), 127);
    CHECK(s_fm1.mode == JLAPP_MODE_NOTE && jlsw_active(&s_sw) == &s_dn2);
    t_side(SCENE(2), 0);
    t_top(BUTTON_SESSION_IDX, 0);
    CHECK(s_fm1.mode == JLAPP_MODE_NOTE && s_dn2.mode == JLAPP_MODE_NOTE);
}

/* the scene of the unit already in use: eaten, no switch, no repaint, and Session's release still opens nothing; scenes 3 to 8 pass through to the unit */
static void test_same_unit_and_other_scenes(void)
{
    t_setup(1);
    t_top(BUTTON_SESSION_IDX, 127);
    CHECK(t_side(SCENE(1), 127) == 0 && jlsw_active(&s_sw) == &s_fm1 && !jlsw_take_repaint(&s_sw));
    CHECK(t_side(SCENE(1), 0) == 0);
    CHECK(t_side(SCENE(5), 127) == 1 && s_unit == 0 && s_out[0].kind == JLAPP_ACT_TRANSPORT);   /* start / stop, the FM-1's */
    t_side(SCENE(5), 0);
    t_top(BUTTON_SESSION_IDX, 0);
    CHECK(s_fm1.mode == JLAPP_MODE_NOTE);
}

/* a button held through the switch: its release goes to the unit that had its press (the Note button's scale page ends there) */
static void test_a_held_button_ends_on_its_unit(void)
{
    t_setup(1);
    t_top(TOP_NOTE, 127);
    CHECK(s_fm1.page == 1);
    t_top(BUTTON_SESSION_IDX, 127);
    t_side(SCENE(2), 127);
    t_top(TOP_NOTE, 0);
    CHECK(s_fm1.page == 0 && s_dn2.page == 0);
}

/* the Digitone goes while it is the unit in use: back to the FM-1, which says so; the Digitone's ends come back as unit 1's (the caller drops them: nobody to play) */
static void test_the_digitone_goes_while_active(void)
{
    size_t n;
    t_setup(1);
    t_top(BUTTON_SESSION_IDX, 127);
    t_side(SCENE(2), 127);
    t_side(SCENE(2), 0);
    t_top(BUTTON_SESSION_IDX, 0);
    jlsw_take_repaint(&s_sw);
    t_msg(&s_dn2);
    CHECK(t_pad(0, 0, 90) == 1 && s_unit == 1);
    n = jlsw_set_attached(&s_sw, 1, 0, s_out, JLSW_ACTS_MAX, &s_unit);
    CHECK(n == 1 && s_unit == 1 && s_out[0].kind == JLAPP_ACT_NOTE_OFF);
    CHECK(jlsw_active(&s_sw) == &s_fm1 && jlsw_take_repaint(&s_sw) && !strcmp(t_msg(&s_fm1), "FM-1"));
    t_top(BUTTON_SESSION_IDX, 127);                    /* one unit again: no overlay, scene 1 is the FM-1's UNDO */
    CHECK(t_same_frame(&s_fm1));
    t_side(SCENE(1), 127);
    CHECK(!strcmp(t_msg(&s_fm1), "EMPTY"));
}

int main(void)
{
    test_one_unit_passes_through();
    test_session_held_lights_the_two_scenes();
    test_switch_to_the_digitone();
    test_each_unit_keeps_its_state();
    test_a_chart_already_open_closes();
    test_same_unit_and_other_scenes();
    test_a_held_button_ends_on_its_unit();
    test_the_digitone_goes_while_active();
    printf("test_lpswitch: %d checks, %d failed\n", checks, fails);
    return fails;
}
