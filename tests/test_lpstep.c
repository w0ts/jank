/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests of the step sequencer modes (core/jank_lpstep.c). Exit status: the number of failed checks. */
#include <stdio.h>
#include <string.h>
#include "jank_lpstep.h"

static int fails, checks;
#define CHECK(c)                                                  \
    do {                                                          \
        checks++;                                                 \
        if (!(c)) {                                               \
            printf("FAIL %s:%d: %s\n", __func__, __LINE__, #c);   \
            fails++;                                              \
        }                                                         \
    } while (0)

static const struct jln_scale MAJOR = {"Major", 7, {0, 2, 4, 5, 7, 9, 11}};

struct rig {
    struct jlst s;
    struct jln n;
    struct jlst_ctx c;
    struct jlapp_recent recent[8];
};

static void rig_init(struct rig *r, enum jlst_kind kind)
{
    jlst_init(&r->s, kind);
    jln_init(&r->n);
    r->c.n = &r->n;
    r->c.scale = &MAJOR;
    r->c.can_play = 1;
    r->c.transport_playing = 0;
    r->c.now_ms = 1000;
    r->c.recent = r->recent;
    r->c.recent_n = 8;
    r->c.deleting = 0;
    r->c.chord_add = 1;
    r->c.mute_held = 0;
    r->c.step_mute = 1;
    r->c.loop_ok = 0;                  /* (the loop gestures are on only in the tests of them: loop_rig) */
    r->c.loop_per_track = 0;
    r->c.loop_whole = 0;
    r->c.loop_extend = 0;
    r->c.loop_max = 0;
    r->c.lanes = 0;                    /* (the parts and lanes layout: only in the tests of it: lane_rig) */
    r->c.recording = 0;
    r->c.mute = 0;                     /* (the muted tracks: only in the tests of them; it was left as the stack had it, so the drum quadrant sometimes lit MUTED) */
    memset(r->recent, 0, sizeof r->recent);
}

/* the Digitone played `note` on `track` at `now` (what jlapp_on_push records) */
static void played(struct rig *r, uint8_t slot, uint8_t track, uint8_t note, uint32_t now)
{
    r->recent[slot].used = 1;
    r->recent[slot].track = track;
    r->recent[slot].note = note;
    r->recent[slot].at_ms = now;
}

/* the Digitone's answer for `track`, `page` of a pattern `pages` long: trig where (step + page * 16) % 4 == 0 when `every4`, note 40 + step */
static struct jdl_page page_of(uint8_t track, uint8_t page, uint8_t pages, int every4)
{
    struct jdl_page pg;
    memset(&pg, 0, sizeof pg);
    pg.track = track;
    pg.page = page;
    pg.pages = pages;
    pg.length = (uint8_t)(pages * 16u);
    for (unsigned i = 0; i < 16; i++) {
        pg.step[i].trig = every4 && i % 4 == 0;
        pg.step[i].note = (uint8_t)(40 + i);
        pg.step[i].vel = 100;
        pg.step[i].len = 14;
    }
    return pg;
}

/* the core is told what the unit can do (jlapp_set_loop_unit does it in the app): a unit that carries out no loop has page pads (jlst.paged) */
#ifdef JLST_VIEW_STEPS
#define SYNC(r) ((r)->s.paged = !(r)->c.loop_ok)
#else
#define SYNC(r) ((void)0)
#endif

static void feed(struct rig *r, uint8_t page, uint8_t pages, int every4)
{
    struct jdl_page pg = page_of(r->n.track, page, pages, every4);
    SYNC(r);
    pg.loop_start = r->s.loop_start;                              /* (the unit agrees with the loop shown) */
    pg.loop_len = r->s.loop_len;
    jlst_on_page(&r->s, r->n.track, &pg, r->c.now_ms);
}

static size_t press(struct rig *r, uint8_t x, uint8_t y, uint8_t v, struct jlapp_act *o, size_t max)
{
    SYNC(r);
    return jlst_pad(&r->s, &r->c, x, y, v, o, max);
}

static uint8_t colour(struct rig *r, uint8_t x, uint8_t y)
{
    struct jlx_frame f;
    memset(&f, 0, sizeof f);
    SYNC(r);
    jlst_frame(&r->s, &r->c, &f);
    return f.led[y * 8u + x].color;
}

/* a melodic step pad pressed and let go (the chord gesture's plain press: it acts at the release); the acts of the release */
static size_t tap(struct rig *r, uint8_t x, uint8_t y, struct jlapp_act *o)
{
    size_t n = press(r, x, y, 100, o, 2);
    return n + press(r, x, y, 0, o, 2);
}

static void test_a_step_does_nothing_until_its_page_is_read(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_MELODIC);
    CHECK(tap(&r, 0, 7, o) == 0);                                 /* nothing read yet: nothing to toggle */
    CHECK(colour(&r, 0, 7) == 0);                                 /* and the pad is dark */
    feed(&r, 0, 4, 1);
    CHECK(tap(&r, 0, 7, o) == 1);
}

/* owner 2026-11-24: with the Delete button held a step pad press clears that step (any trig, whatever its note), and never sets one; both step modes */
static void test_a_step_press_with_delete_held_clears_the_step(void)
{
    struct rig r;
    struct jlapp_act o[2];
    for (int kind = JLST_MELODIC; kind <= JLST_DRUM; kind++) {
        rig_init(&r, (enum jlst_kind)kind);
        feed(&r, 0, 4, 1);                                        /* trigs on steps 0, 4, 8, 12, notes 40 + step */
        r.c.deleting = 1;
        if (kind == JLST_MELODIC)
            r.s.note = 60;                                        /* a key was played: a plain press would place note 60 */
        CHECK(press(&r, 1, 7, 100, o, 2) == 0 && colour(&r, 1, 7) == JLST_COLOR_OFF);   /* step 1 has no trig: nothing to clear, nothing set */
        CHECK(press(&r, 0, 7, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_STEP && o[0].op == JDL_STEP_CLEAR && o[0].step == 0 && o[0].track == 0);   /* step 0: cleared */
        CHECK(colour(&r, 0, 7) == JLST_COLOR_OFF);                /* shown at once */
        CHECK(press(&r, 0, 7, 0, o, 2) == 0);                     /* a release is nothing */
        CHECK(press(&r, 0, 7, 100, o, 2) == 0);                   /* cleared already: nothing more */
        r.c.deleting = 0;
        CHECK((kind == JLST_MELODIC ? tap(&r, 1, 7, o) : press(&r, 1, 7, 100, o, 2)) == 1 && o[0].op != JDL_STEP_CLEAR);   /* Delete let go: a press sets again */
    }
}

static void test_a_step_press_toggles_the_trig(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 4, 1);                                            /* trigs on steps 0, 4, 8, 12 */
    CHECK(press(&r, 1, 7, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_STEP && o[0].track == 0 && o[0].step == 1 && o[0].op == JDL_STEP_TRIG && o[0].vel == 255 && o[0].len == 255);
    CHECK(colour(&r, 1, 7) == JLST_COLOR_ON);                     /* shown at once */
    CHECK(press(&r, 1, 7, 0, o, 2) == 0);                         /* a release is nothing */
    CHECK(press(&r, 1, 7, 100, o, 2) == 1 && o[0].op == JDL_STEP_CLEAR && o[0].step == 1);
    CHECK(colour(&r, 1, 7) == JLST_COLOR_OFF);
    CHECK(press(&r, 0, 7, 100, o, 2) == 1 && o[0].op == JDL_STEP_CLEAR && o[0].step == 0);   /* a step that had a trig */
    CHECK(press(&r, 0, 7, 100, o, 0) == 0);                       /* no room: nothing changes */
    CHECK(colour(&r, 0, 7) == JLST_COLOR_OFF);
}

static void test_the_step_pads_are_the_digitones_layout(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 4, 0);
    feed(&r, 1, 4, 0);
    CHECK(press(&r, 7, 7, 100, o, 2) == 1 && o[0].step == 7);     /* the top row: steps 1..8 */
    CHECK(press(&r, 0, 6, 100, o, 2) == 1 && o[0].step == 8);     /* the second row: 9..16 */
    CHECK(press(&r, 7, 6, 100, o, 2) == 1 && o[0].step == 15);
    CHECK(press(&r, 0, 5, 100, o, 2) == 1 && o[0].step == 16);    /* then the next page */
    CHECK(press(&r, 7, 4, 100, o, 2) == 1 && o[0].step == 31);
}

static void test_a_melodic_step_with_a_key_picked(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_MELODIC);
    r.c.can_play = 0;                                             /* no sound from the keys: just picking */
    feed(&r, 0, 4, 1);
    CHECK(press(&r, 0, 0, 100, o, 2) == 0 && r.s.note == 48);     /* the bottom left key: C (octave 3), picked, silent */
    CHECK(press(&r, 0, 0, 0, o, 2) == 0);
    CHECK(tap(&r, 1, 7, o) == 1 && o[0].op == JDL_STEP_NOTE && o[0].note == 48 && o[0].step == 1);   /* an empty step gets the trig with the note (at the release) */
    CHECK(tap(&r, 1, 7, o) == 1 && o[0].op == JDL_STEP_CLEAR);   /* the same note again: off */
    CHECK(tap(&r, 0, 7, o) == 1 && o[0].op == JDL_STEP_NOTE && o[0].note == 48 && o[0].step == 0);   /* a step with another note (40): the picked note replaces it */
    CHECK(tap(&r, 0, 7, o) == 1 && o[0].op == JDL_STEP_CLEAR);   /* now it is 48: off */
    press(&r, 1, 0, 100, o, 2);                                   /* the next key, D (50) */
    CHECK(r.s.note == 50);
    CHECK(tap(&r, 2, 7, o) == 1 && o[0].op == JDL_STEP_NOTE && o[0].note == 50);
}

static void test_the_keys_play_only_while_the_transport_is_stopped(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_MELODIC);
    CHECK(press(&r, 1, 0, 90, o, 2) == 1 && o[0].kind == JLAPP_ACT_NOTE_ON && o[0].track == 0 && o[0].note == 50 && o[0].vel == 90);   /* stopped: it plays */
    CHECK(colour(&r, 1, 0) == JLST_COLOR_TRACK_PLAYING);          /* a key that is down: RED, as in the drum quadrant */
    CHECK(press(&r, 1, 0, 0, o, 2) == 1 && o[0].kind == JLAPP_ACT_NOTE_OFF && o[0].note == 50);
    r.c.transport_playing = 1;
    CHECK(press(&r, 2, 0, 90, o, 2) == 0 && r.s.note == 52);      /* playing: only picks the note */
    CHECK(press(&r, 2, 0, 0, o, 2) == 0);
    r.c.transport_playing = 0;
    press(&r, 3, 0, 90, o, 2);                                    /* down while stopped ... */
    r.c.transport_playing = 1;
    CHECK(press(&r, 3, 0, 0, o, 2) == 1 && o[0].kind == JLAPP_ACT_NOTE_OFF);   /* ... the transport starts: its end still goes */
}

static void test_the_drum_quadrant_selects_the_track(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    CHECK(press(&r, 0, 3, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_TRACK_ON && o[0].track == 0 && r.n.track == 0);   /* track 1: already the track: only the sound */
    CHECK(press(&r, 0, 3, 0, o, 2) == 1 && o[0].kind == JLAPP_ACT_TRACK_OFF && o[0].track == 0);
    CHECK(press(&r, 3, 0, 100, o, 2) == 2 && o[0].kind == JLAPP_ACT_SELECT && o[0].track == 15 && o[1].kind == JLAPP_ACT_TRACK_ON && o[1].track == 15 && r.n.track == 15);   /* the corner: 16 */
    CHECK(press(&r, 3, 0, 0, o, 2) == 1 && o[0].kind == JLAPP_ACT_TRACK_OFF && o[0].track == 15);
    CHECK(press(&r, 1, 2, 100, o, 2) == 2 && r.n.track == 5);     /* row 2 of the quadrant, column 2: track 6 (5 + 1: reading order 4 + 1) */
    press(&r, 1, 2, 0, o, 2);
    CHECK(press(&r, 0, 0, 100, o, 1) == 0 && r.n.track == 5);     /* no room for both: nothing changes */
    CHECK(press(&r, 0, 0, 100, o, 2) == 2 && r.n.track == 12);
}

static void test_the_drum_quadrant_only_selects_while_the_transport_runs(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    r.c.transport_playing = 1;
    CHECK(press(&r, 2, 3, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_SELECT && o[0].track == 2 && r.n.track == 2);
    CHECK(press(&r, 2, 3, 0, o, 2) == 0);
    r.c.transport_playing = 0;
    r.c.can_play = 0;                                             /* no PLAY: still selects */
    CHECK(press(&r, 3, 3, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_SELECT && o[0].track == 3);
}

static void test_the_drum_quadrant_lights(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    CHECK(colour(&r, 0, 3) == JLST_COLOR_TRACK_CURRENT && colour(&r, 1, 3) == JLST_COLOR_TRACK_IDLE && colour(&r, 3, 0) == JLST_COLOR_TRACK_IDLE);
    press(&r, 3, 0, 100, o, 2);
    CHECK(colour(&r, 3, 0) == JLST_COLOR_TRACK_PLAYING);          /* held: it sounds, RED as Launchpad 95's playing note */
    press(&r, 3, 0, 0, o, 2);
    CHECK(colour(&r, 3, 0) == JLST_COLOR_TRACK_CURRENT && colour(&r, 0, 3) == JLST_COLOR_TRACK_IDLE);
    CHECK(JLST_COLOR_TRACK_IDLE == 13 && JLST_COLOR_TRACK_CURRENT == 21 && JLST_COLOR_TRACK_PLAYING == 5);   /* YELLOW, GREEN, RED */
}

static void test_the_melodic_keyboard_lights(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_MELODIC);
    CHECK(colour(&r, 0, 0) == JLN_COLOR_ROOT && colour(&r, 1, 0) == JLN_COLOR_IN_SCALE);    /* the Note mode's colours: C blue, D light blue */
    r.c.can_play = 0;
    press(&r, 1, 0, 100, o, 2);
    CHECK(colour(&r, 1, 0) == JLST_COLOR_HEAD);                   /* the picked key: white */
    CHECK(colour(&r, 2, 0) == JLN_COLOR_HIGHLIGHT);               /* E, the 3rd step: LIGHT_BLUE, as Launchpad 95 */
}

static void test_the_block_pads_before_and_after_the_read(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    CHECK(colour(&r, 4, 3) == 0 && colour(&r, 7, 0) == 0);        /* before the read the clip is not known: the pads are dark */
    feed(&r, 0, 3, 1);                                            /* a clip of 3 pages: 48 steps = 6 blocks */
    CHECK(colour(&r, 4, 3) == JLST_COLOR_PAGE_ON && colour(&r, 7, 3) == JLST_COLOR_PAGE_ON && colour(&r, 4, 2) == JLST_COLOR_PAGE_LOOP && colour(&r, 5, 2) == JLST_COLOR_PAGE_LOOP);
    CHECK(colour(&r, 6, 2) == 0 && colour(&r, 7, 2) == 0);        /* blocks 6, 7 do not exist */
    CHECK(press(&r, 6, 2, 100, o, 2) == 0 && r.s.first_page == 0);   /* and cannot be picked */
    CHECK(press(&r, 5, 2, 100, o, 2) == 0 && r.s.first_page == 2);   /* block 5 (steps 40..47) is on page 3 */
    CHECK(colour(&r, 5, 2) == JLST_COLOR_PAGE_ON && colour(&r, 4, 3) == JLST_COLOR_PAGE_LOOP);
    CHECK(colour(&r, 0, 7) == 0);                                 /* the page changed: its steps are not read yet */
    CHECK(colour(&r, 4, 1) == 0 && colour(&r, 7, 0) == 0);        /* the rest of the quadrant is free */
}

static void test_which_pages_to_read(void)
{
    struct rig r;
    uint8_t pg[2];
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    CHECK(jlst_wanted(&r.s, pg) == 1 && pg[0] == 0);              /* the length is not known: page 0 says it */
    feed(&r, 0, 4, 0);
    CHECK(jlst_wanted(&r.s, pg) == 2 && pg[0] == 0 && pg[1] == 1);
    press(&r, 4, 2, 100, o, 2);                                   /* block 4: page 3 of 4 (index 2) */
    CHECK(jlst_wanted(&r.s, pg) == 2 && pg[0] == 2 && pg[1] == 3);
    press(&r, 6, 2, 100, o, 2);                                   /* block 6: the last page */
    CHECK(jlst_wanted(&r.s, pg) == 1 && pg[0] == 3);              /* the last page: no second one */
}

static void test_pages_of_another_track_are_dropped(void)
{
    struct rig r;
    struct jdl_page other = page_of(5, 0, 4, 1);
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 4, 1);
    jlst_on_page(&r.s, r.n.track, &other, r.c.now_ms);            /* a late answer for track 6 while the track is 1 */
    CHECK(r.s.pg[0].track == 0 && press(&r, 0, 7, 100, o, 2) == 1);
    r.n.track = 5;                                                /* the track changed: what was read is of track 1 */
    CHECK(press(&r, 0, 7, 100, o, 2) == 0);                       /* a press never acts on another track's page */
    CHECK(colour(&r, 4, 7) == JLST_COLOR_ON);                     /* but the pads keep showing it (step 5, a trig; step 1 was toggled off above) until the new pages come: no dark flash */
    jlst_on_page(&r.s, 5, &other, r.c.now_ms);
    CHECK(press(&r, 0, 7, 100, o, 2) == 1 && o[0].track == 5);
}

static void test_a_track_switch_does_not_blank_the_steps(void)
{
    struct rig r;
    struct jdl_page next = page_of(5, 0, 4, 0);                   /* track 6: no trigs */
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 4, 1);
    feed(&r, 1, 4, 1);
    r.c.now_ms = 5000;
    r.s.pages_ms = 5000;                                          /* the old track's pages came just now */
    r.n.track = 5;                                                /* the track is switched */
    CHECK(jlst_urgent(&r.s, 5) && !jlst_urgent(&r.s, 0));         /* the new track's pages are wanted at once; the old one's are in */
    CHECK(colour(&r, 0, 7) == JLST_COLOR_ON && colour(&r, 4, 6) == JLST_COLOR_ON && colour(&r, 1, 7) == JLST_COLOR_OFF);   /* still the old steps: no blank */
    r.c.now_ms = 5000 + JLST_STALE_MS - 1u;
    CHECK(colour(&r, 0, 7) == JLST_COLOR_ON);
    r.c.now_ms = 5000;                                            /* the first page of the new track comes */
    jlst_on_page(&r.s, 5, &next, r.c.now_ms);
    CHECK(colour(&r, 0, 7) == JLST_COLOR_OFF && colour(&r, 0, 5) == JLST_COLOR_ON);   /* the first page (rows 1-2) replaced, the second (rows 3-4) still the old one for a moment */
    CHECK(jlst_urgent(&r.s, 5));                                  /* the second page is still missing */
    next.page = 1;
    jlst_on_page(&r.s, 5, &next, r.c.now_ms);
    CHECK(colour(&r, 0, 5) == JLST_COLOR_OFF && !jlst_urgent(&r.s, 5));   /* both are the new track's now */
}

static void test_steps_of_a_track_that_never_answers_go_dark_not_wrong(void)
{
    struct rig r;
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 4, 1);
    r.c.now_ms = 3000;
    r.s.pages_ms = 3000;                                          /* the last page came at 3000 */
    r.n.track = 5;
    r.c.now_ms = 3000 + JLST_STALE_MS - 1u;
    CHECK(colour(&r, 0, 7) == JLST_COLOR_ON);
    r.c.now_ms = 3000 + JLST_STALE_MS;
    CHECK(colour(&r, 0, 7) == 0);                                 /* waited long enough: dark, not another track's steps */
}

static void test_urgent_with_no_pages_yet_and_a_moved_window(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    CHECK(jlst_urgent(&r.s, 0));                                  /* nothing read yet */
    press(&r, 6, 3, 100, o, 2);                                   /* before the first read the pads do not exist: nothing moves, page 0 is what is wanted */
    CHECK(jlst_urgent(&r.s, 0));
    feed(&r, 0, 4, 0);
    feed(&r, 1, 4, 0);
    CHECK(!jlst_urgent(&r.s, 0));
    press(&r, 4, 2, 100, o, 2);                                   /* the window moves to pages 3-4 */
    CHECK(jlst_urgent(&r.s, 0));                                  /* the window is on pages 3-4 (index 2): their pages are not in yet */
}

static void test_a_read_does_not_undo_a_press_for_a_moment(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 4, 0);                                            /* no trigs */
    r.c.now_ms = 5000;
    press(&r, 2, 7, 100, o, 2);                                   /* trig on step 2 */
    feed(&r, 0, 4, 0);                                            /* an older read arrives: still no trigs */
    CHECK(colour(&r, 2, 7) == JLST_COLOR_ON);
    r.c.now_ms = 5000 + JLST_EDIT_HOLD_MS;
    feed(&r, 0, 4, 0);                                            /* the hold is over: the Digitone's word counts */
    CHECK(colour(&r, 2, 7) == JLST_COLOR_OFF);
}

static void test_a_shorter_pattern_pulls_the_window_back(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 4, 0);
    press(&r, 6, 2, 100, o, 2);                                   /* block 6: page 4 */
    CHECK(r.s.first_page == 3);
    feed(&r, 0, 2, 0);                                            /* the pattern is 2 pages now */
    CHECK(r.s.first_page == 1 && r.s.pages_known == 2);
}

static void test_the_steps_past_the_length_are_dark(void)
{
    struct rig r;
    struct jdl_page pg = page_of(0, 0, 1, 1);
    rig_init(&r, JLST_DRUM);
    pg.length = 12;                                               /* a pattern of 12 steps */
    jlst_on_page(&r.s, 0, &pg, 1000);
    CHECK(colour(&r, 3, 7) == JLST_COLOR_OFF && colour(&r, 4, 6) == 0 && colour(&r, 7, 6) == 0);   /* steps 1..12 shown; 13..16 dark */
    CHECK(colour(&r, 0, 5) == 0);                                 /* a page that is not there */
}

static void test_the_step_that_played_is_lit_for_a_moment(void)
{
    struct rig r;
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 4, 1);
    r.c.now_ms = 2000;
    jlst_on_push(&r.s, 0, 4, 2000);
    CHECK(colour(&r, 4, 7) == JLST_COLOR_HEAD);
    r.c.now_ms = 2000 + JLST_HEAD_MS - 1u;
    CHECK(colour(&r, 4, 7) == JLST_COLOR_HEAD);
    r.c.now_ms = 2000 + JLST_HEAD_MS;
    CHECK(colour(&r, 4, 7) == JLST_COLOR_ON);
    jlst_on_push(&r.s, 3, 4, r.c.now_ms);                         /* another track's note: not shown for this one */
    CHECK(colour(&r, 4, 7) == JLST_COLOR_ON);
    jlst_on_push(&r.s, 0, 20, r.c.now_ms);                        /* a step on the other page of the window */
    feed(&r, 1, 4, 1);
    CHECK(colour(&r, 4, 5) == JLST_COLOR_HEAD);                   /* step 20 is the 5th of page 2: row 5, column 4 */
}

static void test_release_ends_what_is_held(void)
{
    struct rig r;
    struct jlapp_act o[4];
    rig_init(&r, JLST_MELODIC);
    press(&r, 1, 0, 100, o, 2);
    press(&r, 2, 0, 100, o, 2);
    CHECK(jlst_release(&r.s, o, 1) == 1 && o[0].kind == JLAPP_ACT_NOTE_OFF);
    CHECK(jlst_release(&r.s, o, 4) == 1 && o[0].kind == JLAPP_ACT_NOTE_OFF);
    CHECK(jlst_release(&r.s, o, 4) == 0);
    rig_init(&r, JLST_DRUM);
    press(&r, 1, 3, 100, o, 2);
    CHECK(jlst_release(&r.s, o, 4) == 1 && o[0].kind == JLAPP_ACT_TRACK_OFF && o[0].track == 1);
    CHECK(jlst_release(&r.s, o, 4) == 0);
}

static void test_pads_off_the_grid_and_no_page_pad_hold(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    CHECK(press(&r, 8, 0, 100, o, 2) == 0 && press(&r, 0, 8, 100, o, 2) == 0);
    CHECK(press(&r, 4, 3, 0, o, 2) == 0 && r.s.first_page == 0);  /* a release of a page pad */
}

static void test_the_drum_quadrant_flashes_the_tracks_that_play(void)
{
    struct rig r;
    rig_init(&r, JLST_DRUM);
    r.c.now_ms = 5000;
    played(&r, 0, 2, 60, 5000);                                   /* track 3 played */
    played(&r, 1, 15, 36, 4900);                                  /* track 16 played 100 ms ago */
    CHECK(colour(&r, 2, 3) == JLST_COLOR_TRACK_PLAYING);          /* track 3: row 0 of the quadrant (top), column 2 */
    CHECK(colour(&r, 3, 0) == JLST_COLOR_TRACK_PLAYING);          /* track 16: the corner */
    CHECK(colour(&r, 1, 3) == JLST_COLOR_TRACK_IDLE);             /* a track that did not */
    CHECK(colour(&r, 0, 3) == JLST_COLOR_TRACK_CURRENT);          /* the current one stays green when silent */
    r.c.now_ms = 5000 + JLST_HEAD_MS - 1u;
    CHECK(colour(&r, 2, 3) == JLST_COLOR_TRACK_PLAYING && colour(&r, 3, 0) == JLST_COLOR_TRACK_IDLE);   /* the older one has faded: 150 ms */
    r.c.now_ms = 5000 + JLST_HEAD_MS;
    CHECK(colour(&r, 2, 3) == JLST_COLOR_TRACK_IDLE);
    played(&r, 2, 0, 48, r.c.now_ms);                             /* the current track plays: it flashes too, then is green again */
    CHECK(colour(&r, 0, 3) == JLST_COLOR_TRACK_PLAYING);
    r.c.now_ms += JLST_HEAD_MS;
    CHECK(colour(&r, 0, 3) == JLST_COLOR_TRACK_CURRENT);
}

static void test_the_melodic_keyboard_has_sixteen_different_notes(void)
{
    struct rig r;
    struct jlapp_act o[2];
    const enum jln_layout layouts[3] = {JLN_DIATONIC, JLN_CHROMATIC, JLN_CHORDS};
    rig_init(&r, JLST_MELODIC);
    r.c.can_play = 1;
    for (unsigned l = 0; l < 3; l++)
        for (uint8_t key = 0; key < 12; key += 5)
            for (uint8_t absolute = 0; absolute < 2; absolute++) {
                int seen[128] = {0}, n = 0;
                jln_set_layout(&r.n, layouts[l]);
                r.n.key = key;
                r.n.absolute = absolute;
                for (uint8_t y = 0; y < 4; y++)
                    for (uint8_t x = 0; x < 4; x++) {
                        struct jlapp_act on;
                        size_t k = press(&r, x, y, 100, o, 2);
                        CHECK(k == 1 && o[0].kind == JLAPP_ACT_NOTE_ON);
                        on = o[0];
                        CHECK(on.note < 128 && !seen[on.note]);    /* every key plays a note no other key plays */
                        seen[on.note] = 1;
                        n++;
                        press(&r, x, y, 0, o, 2);
                    }
                CHECK(n == 16);
            }
}

static void test_the_keyboard_rows_follow_the_scale_in_order(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_MELODIC);                                   /* C major, octave 3, relative: 48 50 52 53 | 55 57 59 60 | 62 64 65 67 | 69 71 72 74 */
    static const uint8_t want[16] = {48, 50, 52, 53, 55, 57, 59, 60, 62, 64, 65, 67, 69, 71, 72, 74};
    for (unsigned i = 0; i < 16; i++) {
        CHECK(press(&r, (uint8_t)(i % 4), (uint8_t)(i / 4), 100, o, 2) == 1 && o[0].note == want[i]);
        press(&r, (uint8_t)(i % 4), (uint8_t)(i / 4), 0, o, 2);
    }
}

static void test_the_melodic_keyboard_flashes_the_pitches_that_play(void)
{
    struct rig r;
    rig_init(&r, JLST_MELODIC);
    r.c.now_ms = 3000;
    played(&r, 0, 0, 50, 3000);                                   /* the current track plays D (50): the key (1,0) */
    played(&r, 1, 4, 52, 3000);                                   /* another track plays E: not this keyboard */
    CHECK(colour(&r, 1, 0) == JLST_COLOR_TRACK_PLAYING);
    CHECK(colour(&r, 2, 0) == JLN_COLOR_HIGHLIGHT);               /* E on the current track's keyboard stays as it was: the scale's 3rd step, LIGHT_BLUE */
    CHECK(colour(&r, 0, 0) == JLN_COLOR_ROOT);
    r.c.now_ms = 3000 + JLST_HEAD_MS;
    CHECK(colour(&r, 1, 0) == JLN_COLOR_IN_SCALE);
    r.n.layout = JLN_CHROMATIC;                                   /* the 16 keys are 16 different notes: 48 + 0..15 semitones, a row up is +4 */
    r.c.now_ms = 3200;
    played(&r, 2, 0, 53, 3200);                                   /* 53 is key 5: (1,1), and no other key */
    CHECK(colour(&r, 1, 1) == JLST_COLOR_TRACK_PLAYING);
    {
        unsigned lit = 0;
        for (uint8_t y = 0; y < 4; y++)
            for (uint8_t x = 0; x < 4; x++)
                lit += colour(&r, x, y) == JLST_COLOR_TRACK_PLAYING;
        CHECK(lit == 1);
    }
    played(&r, 3, 0, 70, 3200);                                   /* a pitch that is not on the 4x4 (48..63): nothing more lights */
    {
        unsigned lit = 0;
        for (uint8_t y = 0; y < 4; y++)
            for (uint8_t x = 0; x < 4; x++)
                lit += colour(&r, x, y) == JLST_COLOR_TRACK_PLAYING;
        CHECK(lit == 1);
    }
}

static void test_the_playhead_runs_on_the_clock(void)
{
    struct rig r;
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 4, 1);                                            /* trigs on 0, 4, 8, 12 of page 1 */
    feed(&r, 1, 4, 0);
    jlst_set_clock(&r.s, 1, 0);
    CHECK(colour(&r, 0, 7) == JLST_COLOR_PLAYHEAD_NOTE);          /* step 0 has a trig: RED */
    jlst_set_clock(&r.s, 1, 1);
    CHECK(colour(&r, 1, 7) == JLST_COLOR_PLAYHEAD && colour(&r, 0, 7) == JLST_COLOR_ON);   /* step 1: BLUE on an empty step, step 0 as it is */
    jlst_set_clock(&r.s, 1, 9);
    CHECK(colour(&r, 1, 6) == JLST_COLOR_PLAYHEAD);               /* step 9 is the second row */
    jlst_set_clock(&r.s, 1, 17);
    CHECK(colour(&r, 1, 5) == JLST_COLOR_PLAYHEAD);               /* 17: the next page, third row */
    jlst_set_clock(&r.s, 1, 64 + 2);
    CHECK(colour(&r, 2, 7) == JLST_COLOR_PLAYHEAD);               /* a pattern of 64 steps wraps */
    jlst_set_clock(&r.s, 1, 40);
    {
        unsigned lit = 0;
        for (uint8_t y = 4; y < 8; y++)
            for (uint8_t x = 0; x < 8; x++)
                lit += colour(&r, x, y) == JLST_COLOR_PLAYHEAD || colour(&r, x, y) == JLST_COLOR_PLAYHEAD_NOTE;
        CHECK(lit == 0);                                          /* step 40 is not on the two pages shown: no head on them */
    }
    jlst_set_clock(&r.s, 0, 5);                                   /* stopped: no playhead */
    CHECK(colour(&r, 5, 7) == JLST_COLOR_OFF);
}

static void test_a_pushed_note_corrects_the_playhead(void)
{
    struct rig r;
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 2, 0);                                            /* 2 pages: 32 steps */
    feed(&r, 1, 2, 0);
    jlst_set_clock(&r.s, 1, 100);                                 /* the session's beat says step 100 % 32 = 4 */
    CHECK(colour(&r, 4, 7) == JLST_COLOR_PLAYHEAD);
    jlst_on_push(&r.s, 0, 7, r.c.now_ms);                         /* but the Digitone just played step 7: its start was 3 steps later */
    CHECK(colour(&r, 7, 7) == JLST_COLOR_PLAYHEAD && colour(&r, 4, 7) == JLST_COLOR_OFF);
    jlst_set_clock(&r.s, 1, 101);                                 /* and it goes on from there */
    CHECK(colour(&r, 0, 6) == JLST_COLOR_PLAYHEAD);               /* step 8 */
}

/* `n` MIDI clock ticks from the Digitone, 20 ms apart from now */
static void ticks(struct rig *r, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        r->c.now_ms += 20;
        jlst_on_rt(&r->s, 0xF8, r->c.now_ms);
    }
}

static void test_the_playhead_follows_the_digitones_own_transport(void)
{
    struct rig r;
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 4, 1);
    feed(&r, 1, 4, 0);
    ticks(&r, 10);                                                /* clock ticks with no Start: nothing runs */
    CHECK(colour(&r, 0, 7) == JLST_COLOR_ON && colour(&r, 1, 7) == JLST_COLOR_OFF);   /* the steps as they are: no playhead on any of them */
    jlst_on_rt(&r.s, 0xFA, r.c.now_ms);                           /* Start: step 0 (it has a trig) */
    ticks(&r, 1);
    CHECK(colour(&r, 0, 7) == JLST_COLOR_PLAYHEAD_NOTE);
    ticks(&r, 5);                                                 /* 6 ticks in: step 1 */
    CHECK(colour(&r, 1, 7) == JLST_COLOR_PLAYHEAD && colour(&r, 0, 7) == JLST_COLOR_ON);
    ticks(&r, 6 * 8);                                             /* 9 steps in: the second row */
    CHECK(colour(&r, 1, 6) == JLST_COLOR_PLAYHEAD);
    ticks(&r, 6 * 55);                                            /* 64 steps: back to the first */
    CHECK(colour(&r, 0, 7) == JLST_COLOR_PLAYHEAD_NOTE);
    jlst_on_rt(&r.s, 0xFC, r.c.now_ms);                           /* Stop: no playhead, though clock ticks may go on */
    ticks(&r, 3);
    CHECK(colour(&r, 0, 7) == JLST_COLOR_ON && r.s.rt_starts == 1 && r.s.rt_stops == 1 && r.s.rt_clocks == 10 + 1 + 5 + 48 + 330 + 3);
    jlst_on_rt(&r.s, 0xFB, r.c.now_ms);                           /* Continue: it goes on from where it was (tick 384 + 4 more = step 64 + 0, a trig) */
    ticks(&r, 1);
    CHECK(r.s.rt_run && colour(&r, 0, 7) == JLST_COLOR_PLAYHEAD_NOTE);
}

static void test_the_digitones_clock_wins_over_jank_s_and_goes_away_when_it_stops_ticking(void)
{
    struct rig r;
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 4, 0);
    feed(&r, 1, 4, 0);
    jlst_set_clock(&r.s, 1, 3);                                   /* Jank's session says step 3 */
    CHECK(colour(&r, 3, 7) == JLST_COLOR_PLAYHEAD);
    jlst_on_rt(&r.s, 0xFA, r.c.now_ms);
    ticks(&r, 6 * 10 + 1);                                        /* the Digitone says step 10 */
    CHECK(colour(&r, 2, 6) == JLST_COLOR_PLAYHEAD && colour(&r, 3, 7) == JLST_COLOR_OFF);
    r.c.now_ms += JLST_RT_ALIVE_MS;                               /* its clock stopped ticking (no Stop seen): Jank's beat again */
    CHECK(colour(&r, 3, 7) == JLST_COLOR_PLAYHEAD && colour(&r, 2, 6) == JLST_COLOR_OFF);
}

static void test_a_pushed_note_teaches_the_digitones_clock_phase(void)
{
    struct rig r;
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 2, 0);
    feed(&r, 1, 2, 0);
    jlst_on_rt(&r.s, 0xFA, r.c.now_ms);
    ticks(&r, 6 * 3 + 1);                                         /* its clock says step 3 */
    jlst_on_push(&r.s, 0, 5, r.c.now_ms);                         /* but a note of step 5 just played: its Start was 2 steps early */
    CHECK(colour(&r, 5, 7) == JLST_COLOR_PLAYHEAD && colour(&r, 3, 7) == JLST_COLOR_OFF);
    ticks(&r, 6);
    CHECK(colour(&r, 6, 7) == JLST_COLOR_PLAYHEAD);
    jlst_on_rt(&r.s, 0xFC, r.c.now_ms);                           /* another clock source starts from no phase of its own */
    jlst_set_clock(&r.s, 1, 3);
    CHECK(colour(&r, 3, 7) == JLST_COLOR_PLAYHEAD);
}

static void test_without_a_clock_only_the_note_that_played_shows(void)
{
    struct rig r;
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 4, 1);
    r.c.now_ms = 2000;
    jlst_on_push(&r.s, 0, 4, 2000);                               /* transport not known to run */
    CHECK(colour(&r, 4, 7) == JLST_COLOR_HEAD);
    r.c.now_ms = 2000 + JLST_HEAD_MS;
    CHECK(colour(&r, 4, 7) == JLST_COLOR_ON);
}

/* ---- the loop selector v2 (the User 2026-11-29): Launchpad 95's LoopSelectorComponent, a pad = a block of 8 steps ---- */

static void loop_rig(struct rig *r, enum jlst_kind kind)
{
    rig_init(r, kind);
    r->c.loop_ok = 1;
    feed(r, 0, 4, 0);                                             /* a clip of 4 pages: 64 steps = 8 blocks */
}

/* a unit that can lengthen its clip, up to `max` steps */
static void ext_rig(struct rig *r, unsigned pages, unsigned max)
{
    rig_init(r, JLST_DRUM);
    r->c.loop_ok = 1;
    r->c.loop_extend = 1;
    r->c.loop_max = (uint8_t)max;
    feed(r, 0, (uint8_t)pages, 0);
}

static void refresh(struct rig *r, unsigned pages);
static int step_at(struct rig *r, uint8_t x, uint8_t y);

/* the pad of block i: x 4..7, y 3..0 (the quadrant's reading order: pad i = (3 - y) * 4 + (x - 4)) */
static uint8_t px(unsigned i) { return (uint8_t)(4u + i % 4u); }
static uint8_t py(unsigned i) { return (uint8_t)(3u - i / 4u); }
static size_t lp(struct rig *r, unsigned i, uint8_t v, struct jlapp_act *o) { return press(r, px(i), py(i), v, o, 2); }
static uint8_t lcol(struct rig *r, unsigned i) { return colour(r, px(i), py(i)); }
/* hold block a, press block b, let both go: the acts of the second press */
static size_t range(struct rig *r, unsigned a, unsigned b, struct jlapp_act *o)
{
    size_t n;
    lp(r, a, 100, o);
    n = lp(r, b, 100, o);
    lp(r, b, 0, o);
    lp(r, a, 0, o);
    return n;
}

static void test_loop_the_pads_are_blocks_of_8_steps(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    CHECK(JLST_BLOCK == 8u && JLST_BLOCKS == 16u);
    /* 64 steps = blocks 0..7: with no loop the whole clip is the active section, WHITE; past the clip dark (no unit extension) */
    for (unsigned i = 0; i < 8; i++)
        CHECK(lcol(&r, i) == JLST_COLOR_SECTION);
    for (unsigned i = 8; i < 16; i++)
        CHECK(lcol(&r, i) == 0);
    /* a plain press on a block changes no light and no loop and asks nothing of the unit; a clip longer than the pads pages the view to the window that holds the block (the User 2026-12-01) */
    CHECK(lp(&r, 5, 100, o) == 0 && lcol(&r, 5) == JLST_COLOR_SECTION && lcol(&r, 0) == JLST_COLOR_SECTION && r.s.loop_len == 0);
    CHECK(lp(&r, 5, 0, o) == 0);
    refresh(&r, 4);
    CHECK(step_at(&r, 0, 7) == 32);                               /* block 5 = steps 41-48: the window of steps 33-64 */
    r.c.now_ms += 1000;
    CHECK(lp(&r, 3, 100, o) == 0 && lp(&r, 3, 0, o) == 0);
    refresh(&r, 4);
    CHECK(step_at(&r, 0, 7) == 0);                                /* block 3 = steps 25-32: the first window */
}

static void test_loop_a_default_16_step_pattern_is_two_pads(void)
{
    struct rig r;
    rig_init(&r, JLST_DRUM);
    r.c.loop_ok = 1;
    feed(&r, 0, 1, 0);
    CHECK(lcol(&r, 0) == JLST_COLOR_SECTION && lcol(&r, 1) == JLST_COLOR_SECTION && lcol(&r, 2) == 0);
}

static void test_loop_hold_one_pad_and_press_a_second_is_a_range_of_steps(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    r.n.track = 3;
    CHECK(lp(&r, 1, 100, o) == 0);
    CHECK(lp(&r, 3, 100, o) == 1 && o[0].kind == JLAPP_ACT_LOOP && o[0].note == 8 && o[0].vel == 24 && o[0].len == 0 && o[0].track == 3 && o[0].op == 0);   /* blocks 1..3 = steps 8..31 */
    CHECK(r.s.loop_start == 8 && r.s.loop_len == 24);
    CHECK(lp(&r, 3, 0, o) == 0 && lp(&r, 1, 0, o) == 0 && r.s.loop_down == 0);
    CHECK(lcol(&r, 1) == JLST_COLOR_SECTION && lcol(&r, 3) == JLST_COLOR_SECTION && lcol(&r, 4) == 0 && lcol(&r, 0) == 0);   /* the loop white, the rest dark */
    CHECK(range(&r, 6, 4, o) == 1 && o[0].note == 32 && o[0].vel == 24);   /* the order of the pair does not matter */
    /* a second pad pressed while the first is let go: the range is with the one still held */
    r.c.now_ms += 1000;
    lp(&r, 4, 100, o);
    lp(&r, 5, 100, o);
    lp(&r, 4, 0, o);
    CHECK(lp(&r, 7, 100, o) == 1 && o[0].note == 40 && o[0].vel == 24);   /* (5 held first of the pair left: 5..7) */
}

static void test_loop_the_same_pad_twice_within_the_tap_time_is_one_block(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    CHECK(lp(&r, 2, 100, o) == 0 && lp(&r, 2, 0, o) == 0);
    r.c.now_ms += JLST_TAP_MS - 1u;
    CHECK(lp(&r, 2, 100, o) == 1 && o[0].kind == JLAPP_ACT_LOOP && o[0].note == 16 && o[0].vel == 8 && o[0].len == 0);   /* steps 16..23: 8 steps */
    CHECK(r.s.loop_start == 16 && r.s.loop_len == 8);
    CHECK(lp(&r, 2, 0, o) == 0);
    rig_init(&r, JLST_DRUM);                                      /* exactly 250 ms: too slow */
    r.c.loop_ok = 1;
    feed(&r, 0, 4, 0);
    lp(&r, 2, 100, o);
    lp(&r, 2, 0, o);
    r.c.now_ms += JLST_TAP_MS;
    CHECK(lp(&r, 2, 100, o) == 0 && r.s.loop_len == 0);
    /* another pad in between: no double press */
    lp(&r, 2, 0, o);
    r.c.now_ms += 10;
    lp(&r, 1, 100, o);
    lp(&r, 1, 0, o);
    CHECK(lp(&r, 2, 100, o) == 0 && r.s.loop_len == 0);
}

static void test_loop_the_whole_clip_is_no_loop(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    CHECK(range(&r, 2, 4, o) == 1 && r.s.loop_start == 16 && r.s.loop_len == 24);
    r.c.now_ms += 1000;
    CHECK(range(&r, 0, 7, o) == 1 && o[0].kind == JLAPP_ACT_LOOP && o[0].note == 0 && o[0].vel == 0 && o[0].len == 0);   /* blocks 0..7 = all 64 steps */
    CHECK(r.s.loop_len == 0);
    CHECK(lcol(&r, 5) == JLST_COLOR_SECTION && lcol(&r, 7) == JLST_COLOR_SECTION);   /* no loop: every block of the clip is in the section */
    /* a clip that is not a multiple of 8: 12 steps = blocks of 8 and 4; the last cut to the clip */
    rig_init(&r, JLST_DRUM);
    r.c.loop_ok = 1;
    {
        struct jdl_page pg = page_of(0, 0, 1, 0);
        pg.length = 12;
        jlst_on_page(&r.s, 0, &pg, r.c.now_ms);
    }
    CHECK(lcol(&r, 1) != 0 && lcol(&r, 2) == 0);
    CHECK(range(&r, 0, 1, o) == 1 && o[0].vel == 0);              /* both blocks = the whole clip */
    r.c.now_ms += 1000;
    lp(&r, 1, 100, o);
    lp(&r, 1, 0, o);
    r.c.now_ms += 10;
    CHECK(lp(&r, 1, 100, o) == 1 && o[0].note == 8 && o[0].vel == 4);   /* the cut block alone: 4 steps */
}

static void test_loop_a_range_past_the_clip_extends_it(void)
{
    struct rig r;
    struct jlapp_act o[2];
    ext_rig(&r, 2, 128);                                          /* 32 steps: blocks 0..3; the unit can have 16 blocks */
    for (unsigned i = 4; i < 16; i++)
        CHECK(lcol(&r, i) == 0);                                  /* dark (the User 2026-11-29), but pressable: they can exist */
    CHECK(JLST_COLOR_SECTION == 3u);                              /* WHITE from the Launchpad palette (the same index as JLST_COLOR_HEAD) */
    CHECK(range(&r, 2, 5, o) == 1 && o[0].kind == JLAPP_ACT_LOOP && o[0].note == 16 && o[0].vel == 32 && o[0].len == 48);   /* blocks 2..5 = steps 16..47: the clip becomes 48 */
    CHECK(r.s.loop_start == 16 && r.s.loop_len == 32);
    CHECK(lcol(&r, 5) == JLST_COLOR_SECTION && lcol(&r, 6) == 0 && lcol(&r, 4) == JLST_COLOR_SECTION);   /* shown at once: 6 blocks exist now */
    CHECK(lcol(&r, 0) == 0 && lcol(&r, 1) == 0);                  /* (outside the loop) */
    /* the unit's read agrees (48 steps) */
    {
        struct jdl_page pg = page_of(0, 1, 3, 0);
        pg.loop_start = 16;
        pg.loop_len = 32;
        jlst_on_page(&r.s, 0, &pg, r.c.now_ms + 700u);
        CHECK(r.s.ext_len == 0 && r.s.pages_known == 3 && lcol(&r, 6) == 0 && lcol(&r, 5) == JLST_COLOR_SECTION);
    }
    /* from the start: the whole new clip = no loop, but the clip is lengthened */
    ext_rig(&r, 2, 128);
    CHECK(range(&r, 0, 5, o) == 1 && o[0].note == 0 && o[0].vel == 0 && o[0].len == 48 && r.s.loop_len == 0);
    /* a stale read of the old length does not shrink the shown clip for a moment */
    {
        struct jdl_page pg = page_of(0, 0, 2, 0);
        jlst_on_page(&r.s, 0, &pg, r.c.now_ms + 10u);
        CHECK(r.s.pages_known == 3 && lcol(&r, 5) == JLST_COLOR_SECTION);
    }
}

static void test_loop_a_double_tap_beyond_the_clip_extends_and_loops_that_block(void)
{
    struct rig r;
    struct jlapp_act o[2];
    ext_rig(&r, 2, 128);
    CHECK(lp(&r, 6, 100, o) == 0 && lp(&r, 6, 0, o) == 0 && r.s.loop_len == 0);   /* a single press past the clip: nothing */
    r.c.now_ms += 100;
    CHECK(lp(&r, 6, 100, o) == 1 && o[0].kind == JLAPP_ACT_LOOP && o[0].note == 48 && o[0].vel == 8 && o[0].len == 56);
    CHECK(r.s.loop_start == 48 && r.s.loop_len == 8);
}

static void test_loop_pads_past_the_units_longest_pattern_are_dark_and_ignored(void)
{
    struct rig r;
    struct jlapp_act o[2];
    ext_rig(&r, 2, 64);                                           /* the FM-1: 64 steps = 8 blocks */
    CHECK(lcol(&r, 7) == 0 && lcol(&r, 8) == 0 && lcol(&r, 15) == 0);
    CHECK(lp(&r, 7, 100, o) == 0 && r.s.loop_down == 1u << 7);   /* block 7 is past the clip and dark, yet it exists: a press is taken */
    lp(&r, 7, 0, o);
    CHECK(lp(&r, 8, 100, o) == 0 && r.s.loop_down == 0);
    CHECK(range(&r, 0, 12, o) == 0 && r.s.loop_len == 0);         /* (the second pad does not exist: nothing is asked) */
    CHECK(range(&r, 0, 7, o) == 1 && o[0].note == 0 && o[0].vel == 0 && o[0].len == 64);   /* the longest: the clip becomes 64, no loop */
    /* a unit that cannot extend: the pads past the clip are dark whatever loop_max says */
    ext_rig(&r, 2, 128);
    r.c.loop_extend = 0;
    CHECK(lcol(&r, 4) == 0 && lp(&r, 4, 100, o) == 0 && r.s.loop_down == 0);
    /* nor a unit that cannot loop at all */
    ext_rig(&r, 2, 128);
    r.c.loop_ok = 0;
    CHECK(lcol(&r, 4) == 0 && lp(&r, 4, 100, o) == 0);
}

/* ---- the User's gestures on the FM-1 (2026-11-29): the lit pads are what plays; a double tap is a hand's, not Launchpad 95's 0.25 s ---- */

/* a clip of `pages` pages on a unit like the FM-1: a loop for each track, lengthened up to 64 steps */
static void fm1_rig(struct rig *r, unsigned pages)
{
    ext_rig(r, pages, 64);
    r->c.loop_per_track = 1;
}

/* the loop pads' colours of blocks 0..7 as a string: '.' dark, 'G' white (the active section), 'R' refused */
static const char *lmap(struct rig *r)
{
    static char m[9];
    for (unsigned i = 0; i < 8; i++) {
        uint8_t c = lcol(r, i);
        m[i] = c == 0 ? '.' : c == JLST_COLOR_SECTION ? 'G' : 'R';
    }
    m[8] = 0;
    return m;
}

static void test_loop_a_double_tap_a_hand_makes_is_seen(void)
{
    static const unsigned gaps[] = {60, 150, 250, 300, 399};
    for (unsigned g = 0; g < sizeof gaps / sizeof gaps[0]; g++)
        for (unsigned pages = 1; pages <= 4; pages += pages == 1 ? 2 : 1) {   /* 16, 48 and 64 steps */
            struct rig r;
            struct jlapp_act o[2];
            fm1_rig(&r, pages);
            CHECK(lp(&r, 0, 100, o) == 0);
            r.c.now_ms += 70;                                     /* the press lasts 70 ms */
            CHECK(lp(&r, 0, 0, o) == 0);
            r.c.now_ms += gaps[g] - 70u;                          /* press to press */
            CHECK(lp(&r, 0, 100, o) == 1 && o[0].kind == JLAPP_ACT_LOOP && o[0].note == 0 && o[0].vel == 8 && o[0].len == 0 && o[0].op == 1);   /* steps 1-8 */
            CHECK(lp(&r, 0, 0, o) == 0 && r.s.loop_start == 0 && r.s.loop_len == 8 && r.s.loop_down == 0);
        }
    {   /* too slow: 400 ms and more is two single presses */
        struct rig r;
        struct jlapp_act o[2];
        fm1_rig(&r, 3);
        lp(&r, 0, 100, o);
        lp(&r, 0, 0, o);
        r.c.now_ms += JLST_TAP_MS;
        CHECK(lp(&r, 0, 100, o) == 0 && r.s.loop_len == 0);
    }
}

static void test_loop_the_lit_pads_are_what_plays(void)
{
    struct rig r;
    struct jlapp_act o[2];
    fm1_rig(&r, 3);                                               /* 48 steps: blocks 0..5, 6 and 7 can be made */
    CHECK(!strcmp(lmap(&r), "GGGGGG.."));                         /* no loop: every block of the clip white */
    lp(&r, 0, 100, o);
    r.c.now_ms += 100;
    lp(&r, 0, 0, o);
    r.c.now_ms += 100;
    CHECK(lp(&r, 0, 100, o) == 1);                                /* double tap pad 1: steps 1-8 */
    CHECK(!strcmp(lmap(&r), "G......."));                         /* only that block */
    lp(&r, 0, 0, o);
    r.c.now_ms += 1000;
    CHECK(range(&r, 0, 1, o) == 1 && o[0].note == 0 && o[0].vel == 16);      /* pad 1 + pad 2: steps 1-16, two rows */
    CHECK(!strcmp(lmap(&r), "GG......"));
    r.c.now_ms += 1000;
    CHECK(range(&r, 0, 2, o) == 1 && o[0].note == 0 && o[0].vel == 24);      /* pad 1 + pad 3: steps 1-24 */
    CHECK(!strcmp(lmap(&r), "GGG....."));
    r.c.now_ms += 1000;
    CHECK(range(&r, 1, 2, o) == 1 && o[0].note == 8 && o[0].vel == 16);      /* pad 2 + pad 3: steps 9-24 */
    CHECK(!strcmp(lmap(&r), ".GG....."));
    r.c.now_ms += 1000;
    CHECK(range(&r, 0, 5, o) == 1 && o[0].vel == 0 && r.s.loop_len == 0);    /* the whole clip: no loop */
    CHECK(!strcmp(lmap(&r), "GGGGGG.."));
    r.c.now_ms += 1000;
    range(&r, 4, 5, o);                                           /* steps 33-48 */
    CHECK(!strcmp(lmap(&r), "....GG.."));
}

static void test_loop_pad_one_and_two_either_order_and_either_release(void)
{
    for (unsigned order = 0; order < 4; order++)
        for (unsigned pages = 1; pages <= 4; pages += pages == 1 ? 2 : 1) {
            struct rig r;
            struct jlapp_act o[2];
            size_t n;
            unsigned first = order & 1u, second = 1u - first;
            fm1_rig(&r, pages);
            lp(&r, first, 100, o);
            r.c.now_ms += 40;
            n = lp(&r, second, 100, o);
            r.c.now_ms += 40;
            if (pages == 1) {                                     /* a 16-step clip: two rows are all of it: no loop */
                CHECK(n == 1 && o[0].note == 0 && o[0].vel == 0 && r.s.loop_len == 0);
            } else {
                CHECK(n == 1 && o[0].kind == JLAPP_ACT_LOOP && o[0].note == 0 && o[0].vel == 16 && r.s.loop_start == 0 && r.s.loop_len == 16);
            }
            lp(&r, order & 2u ? first : second, 0, o);            /* either release first */
            r.c.now_ms += 40;
            lp(&r, order & 2u ? second : first, 0, o);
            CHECK(r.s.loop_down == 0 && (pages == 1 || r.s.loop_len == 16));
        }
}

static void test_loop_pad_two_alone_then_a_double_tap_on_it(void)
{
    for (unsigned pages = 1; pages <= 4; pages += pages == 1 ? 2 : 1) {
        struct rig r;
        struct jlapp_act o[2];
        fm1_rig(&r, pages);
        CHECK(lp(&r, 1, 100, o) == 0 && lp(&r, 1, 0, o) == 0 && r.s.loop_len == 0);   /* alone: only the view */
        r.c.now_ms += 2000;
        lp(&r, 1, 100, o);
        r.c.now_ms += 80;
        lp(&r, 1, 0, o);
        r.c.now_ms += 150;
        CHECK(lp(&r, 1, 100, o) == 1 && o[0].note == 8 && o[0].vel == 8 && r.s.loop_start == 8 && r.s.loop_len == 8);   /* steps 9-16 */
        CHECK(lp(&r, 1, 0, o) == 0);
        CHECK(lcol(&r, 1) == JLST_COLOR_SECTION && lcol(&r, 0) == 0);                 /* only pad 2 is lit among the clip's */
    }
}

static void test_loop_extension_past_the_end_on_a_16_step_clip(void)
{
    struct rig r;
    struct jlapp_act o[2];
    fm1_rig(&r, 1);                                               /* 16 steps: blocks 0 and 1; 2..7 can be made (dim) */
    CHECK(!strcmp(lmap(&r), "GG......"));
    CHECK(range(&r, 2, 3, o) == 1 && o[0].note == 16 && o[0].vel == 16 && o[0].len == 32);   /* pad 3 + pad 4: steps 17-32: the clip becomes 32 */
    CHECK(r.s.loop_start == 16 && r.s.loop_len == 16);
    CHECK(!strcmp(lmap(&r), "..GG...."));
    r.c.now_ms += 1000;
    lp(&r, 5, 100, o);
    r.c.now_ms += 100;
    lp(&r, 5, 0, o);
    r.c.now_ms += 100;
    CHECK(lp(&r, 5, 100, o) == 1 && o[0].note == 40 && o[0].vel == 8 && o[0].len == 48);   /* a double tap on pad 6: steps 41-48, the clip becomes 48 */
    CHECK(r.s.loop_start == 40 && r.s.loop_len == 8);
    lp(&r, 5, 0, o);
    r.c.now_ms += 1000;
    CHECK(range(&r, 0, 7, o) == 1 && o[0].vel == 0 && o[0].len == 64 && r.s.loop_len == 0);   /* pad 1 + pad 8: all 64 steps, no loop */
}

static void test_loop_valid_ranges_in_steps(void)
{
    CHECK(jlst_loop_valid(16, 0, 16) == 1 && jlst_loop_valid(16, 0, 8) == 1 && jlst_loop_valid(16, 8, 8) == 1);
    CHECK(jlst_loop_valid(64, 0, 32) == 1 && jlst_loop_valid(64, 16, 16) == 1 && jlst_loop_valid(64, 8, 8) == 1 && jlst_loop_valid(64, 0, 64) == 1);
    CHECK(jlst_loop_valid(64, 0, 24) == 0 && jlst_loop_valid(64, 8, 48) == 0 && jlst_loop_valid(64, 0, 48) == 0);   /* 24 and 48 do not divide 64 */
    CHECK(jlst_loop_valid(48, 0, 16) == 1 && jlst_loop_valid(48, 0, 24) == 1 && jlst_loop_valid(48, 0, 32) == 0 && jlst_loop_valid(48, 0, 48) == 1);
    CHECK(jlst_loop_valid(128, 0, 32) == 1 && jlst_loop_valid(128, 0, 40) == 0 && jlst_loop_valid(128, 0, 24) == 0 && jlst_loop_valid(128, 8, 56) == 0);
    CHECK(jlst_loop_valid(40, 32, 8) == 1 && jlst_loop_valid(40, 32, 16) == 1 && jlst_loop_valid(40, 0, 16) == 0);   /* a loop past the end is cut: 8 of 40 */
    CHECK(jlst_loop_valid(0, 0, 8) == 0 && jlst_loop_valid(32, 32, 8) == 0 && jlst_loop_valid(32, 0, 0) == 0);
}

static void test_loop_whole_flag_off_allows_everything(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    CHECK(r.c.loop_whole == 0);
    CHECK(range(&r, 0, 5, o) == 1 && o[0].note == 0 && o[0].vel == 48 && r.s.loop_len == 48);   /* 48 of 64 steps: the unit's own loop copes */
    CHECK(lcol(&r, 0) != JLST_COLOR_TRACK_PLAYING && lcol(&r, 5) != JLST_COLOR_TRACK_PLAYING);
}

static void test_loop_whole_flag_on_refuses_a_range_that_does_not_divide(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    r.c.loop_whole = 1;
    /* blocks 0..5 of 64 steps = 48: refused, nothing asked, no loop, the two pads red for a moment, then back */
    CHECK(lp(&r, 0, 100, o) == 0 && lp(&r, 5, 100, o) == 0);
    CHECK(r.s.loop_len == 0);
    CHECK(lcol(&r, 0) == JLST_COLOR_TRACK_PLAYING && lcol(&r, 5) == JLST_COLOR_TRACK_PLAYING && lcol(&r, 1) != JLST_COLOR_TRACK_PLAYING);
    r.c.now_ms += JLST_REFUSE_MS;
    CHECK(lcol(&r, 0) != JLST_COLOR_TRACK_PLAYING && lcol(&r, 5) != JLST_COLOR_TRACK_PLAYING);
    CHECK(lp(&r, 5, 0, o) == 0 && lp(&r, 0, 0, o) == 0 && r.s.loop_down == 0);
    r.c.now_ms += 1000;
    CHECK(range(&r, 0, 3, o) == 1 && o[0].note == 0 && o[0].vel == 32);   /* 32 of 64: goes */
    r.c.now_ms += 1000;
    CHECK(range(&r, 1, 4, o) == 1 && o[0].note == 8 && o[0].vel == 32);   /* 32 steps from step 8: 32 divides 64 */
}

static void test_loop_whole_flag_on_means_the_length_after_the_extension(void)
{
    struct rig r;
    struct jlapp_act o[2];
    ext_rig(&r, 2, 128);
    r.c.loop_whole = 1;
    /* clip 32; blocks 1..5 = 40 steps of a clip that becomes 48: 48 % 40 != 0: refused, the clip is NOT extended */
    CHECK(range(&r, 1, 5, o) == 0 && r.s.ext_len == 0 && r.s.loop_len == 0);
    CHECK(lcol(&r, 1) == JLST_COLOR_TRACK_PLAYING && lcol(&r, 5) == JLST_COLOR_TRACK_PLAYING);   /* (a refused pad past the clip flashes too) */
    r.c.now_ms += 1000;
    CHECK(range(&r, 4, 5, o) == 1 && o[0].note == 32 && o[0].vel == 16 && o[0].len == 48);   /* 16 divides 48 */
    r.c.now_ms += 1000;
    CHECK(range(&r, 0, 5, o) == 1 && o[0].vel == 0 && o[0].len == 0);   /* the whole clip (48 now): always, and no more to lengthen */
    /* 32 steps, blocks 0..2 = 24 of a clip of 32 (no extension): refused */
    ext_rig(&r, 2, 128);
    r.c.loop_whole = 1;
    CHECK(range(&r, 0, 2, o) == 0 && r.s.loop_len == 0);
    /* a clip of 48 steps: blocks 0..3 = 32 does not divide 48 */
    rig_init(&r, JLST_DRUM);
    r.c.loop_ok = r.c.loop_whole = 1;
    feed(&r, 0, 3, 0);
    CHECK(range(&r, 0, 3, o) == 0 && lcol(&r, 0) == JLST_COLOR_TRACK_PLAYING && lcol(&r, 3) == JLST_COLOR_TRACK_PLAYING);
}

static void test_loop_the_colours(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    CHECK(JLST_COLOR_SECTION == 3u && JLST_COLOR_SECTION == JLST_COLOR_HEAD);   /* WHITE; the green, the third and the purple are the paged view's only */
    CHECK(JLST_COLOR_PAGE_ON == 21u && JLST_COLOR_PAGE_LOOP == 23u && JLST_COLOR_PAGE_PLAY == 48u);   /* GREEN, GREEN_THIRD, Launchpad 95's PURPLE */
    CHECK(range(&r, 4, 6, o) == 1);                               /* steps 32..55 */
    CHECK(lcol(&r, 0) == 0 && lcol(&r, 3) == 0 && lcol(&r, 4) == JLST_COLOR_SECTION && lcol(&r, 6) == JLST_COLOR_SECTION && lcol(&r, 7) == 0);
    jlst_set_loop(&r.s, 16, 40, r.c.now_ms + 1000u);              /* the unit says steps 16..55: blocks 2..6 */
    CHECK(lcol(&r, 1) == 0 && lcol(&r, 2) == JLST_COLOR_SECTION && lcol(&r, 3) == JLST_COLOR_SECTION && lcol(&r, 6) == JLST_COLOR_SECTION && lcol(&r, 7) == 0);
    r.c.now_ms += 2000;
    jlst_set_clock(&r.s, 1, 0);                                   /* the playhead is not drawn on the quadrant: still white, no purple */
    CHECK(lcol(&r, 2) == JLST_COLOR_SECTION && lcol(&r, 3) == JLST_COLOR_SECTION && lcol(&r, 1) == 0);
    jlst_set_clock(&r.s, 1, 8);
    CHECK(lcol(&r, 3) == JLST_COLOR_SECTION && lcol(&r, 2) == JLST_COLOR_SECTION);
    jlst_set_loop(&r.s, 0, 0, r.c.now_ms);
    CHECK(lcol(&r, 0) == JLST_COLOR_SECTION && lcol(&r, 7) == JLST_COLOR_SECTION);   /* no loop: the whole clip */
}

static void test_loop_the_playhead_goes_round_the_loop_and_a_note_teaches_it(void)
{
    struct rig r;
    loop_rig(&r, JLST_DRUM);
    jlst_set_loop(&r.s, 32, 16, r.c.now_ms);                      /* steps 32..47 only: they are the top two rows (top left = step 32) */
    refresh(&r, 4);
    jlst_set_clock(&r.s, 1, 0);
    CHECK(colour(&r, 0, 7) == JLST_COLOR_PLAYHEAD);               /* (the playhead is on the step rows only) */
    jlst_set_clock(&r.s, 1, 8);
    CHECK(colour(&r, 0, 6) == JLST_COLOR_PLAYHEAD);
    jlst_set_clock(&r.s, 1, 16);                                  /* round again */
    CHECK(colour(&r, 0, 7) == JLST_COLOR_PLAYHEAD);
    jlst_set_clock(&r.s, 1, 21);
    jlst_on_push(&r.s, r.n.track, 40, r.c.now_ms);                /* a note at step 40 at tick 21: the phase is learnt inside the loop */
    CHECK(colour(&r, 0, 6) == JLST_COLOR_PLAYHEAD);
    jlst_set_clock(&r.s, 1, 21 + 8);
    CHECK(colour(&r, 0, 7) == JLST_COLOR_PLAYHEAD);
    jlst_on_push(&r.s, r.n.track, 5, r.c.now_ms);                 /* a note of a step outside the loop teaches nothing */
    CHECK(colour(&r, 0, 7) == JLST_COLOR_PLAYHEAD);
    for (unsigned i = 0; i < 16; i++)
        CHECK(lcol(&r, i) != JLST_COLOR_PAGE_PLAY);               /* and no purple on the loop pads */
}

static void test_loop_the_view_is_the_loop_not_a_press(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    refresh(&r, 4);
    jlst_set_loop(&r.s, 16, 48, r.c.now_ms);                      /* steps 16..63 */
    refresh(&r, 4);
    CHECK(step_at(&r, 0, 7) == 16);                               /* the view is the section's first step */
    CHECK(lp(&r, 0, 100, o) == 0 && lp(&r, 0, 0, o) == 0 && step_at(&r, 0, 7) == 16);   /* a press on a block outside the loop: nothing */
    r.c.now_ms += 1000;
    CHECK(lp(&r, 7, 100, o) == 0 && lp(&r, 7, 0, o) == 0);       /* one inside it (steps 57-64): the window that holds it, counted from the loop's first step */
    refresh(&r, 4);
    CHECK(step_at(&r, 0, 7) == 48);
    jlst_set_loop(&r.s, 0, 32, r.c.now_ms);
    refresh(&r, 4);
    CHECK(step_at(&r, 0, 7) == 0);
    jlst_set_loop(&r.s, 48, 16, r.c.now_ms);
    refresh(&r, 4);
    CHECK(step_at(&r, 0, 7) == 48);
    jlst_set_loop(&r.s, 0, 0, r.c.now_ms);                        /* no loop: step 1 again */
    refresh(&r, 4);
    CHECK(step_at(&r, 0, 7) == 0);
    jlst_set_loop(&r.s, 4, 20, r.c.now_ms);                       /* a loop that does not start on a block of 8 (the unit's word): the view is the block it is in; steps before it are dark */
    refresh(&r, 4);
    CHECK(step_at(&r, 0, 7) == -1 && step_at(&r, 4, 7) == 4 && step_at(&r, 3, 5) == 19 && step_at(&r, 0, 4) == -1);
}

static void test_loop_a_unit_that_cannot_loop_keeps_plain_pads(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    r.c.loop_ok = 0;                                              /* a Digitone without LOOP */
    CHECK(lp(&r, 6, 100, o) == 0);
    CHECK(r.s.first_page == 3 && r.s.loop_len == 0 && r.s.loop_down == 0);
    CHECK(lp(&r, 1, 100, o) == 0 && lp(&r, 3, 100, o) == 0 && r.s.loop_len == 0);   /* no range, no double press */
    lp(&r, 1, 0, o);
    lp(&r, 3, 0, o);
    r.c.now_ms += 10;
    CHECK(lp(&r, 3, 100, o) == 0 && r.s.loop_len == 0);
}

static void test_loop_the_act_names_the_scope_in_the_drum_mode(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    r.n.track = 9;
    r.c.loop_per_track = 1;                                       /* a unit with a loop for each track */
    CHECK(range(&r, 2, 3, o) == 1 && o[0].kind == JLAPP_ACT_LOOP && o[0].track == 9 && o[0].op == 1 && o[0].note == 16 && o[0].vel == 16);
    CHECK(r.s.loop_start == 16 && r.s.loop_len == 16);
    press(&r, 0, 3, 100, o, 2);                                   /* another track: the loop shown is the old track's, the unit says the new one's at once */
    r.c.now_ms += 1000;
    jlst_set_loop(&r.s, 0, 0, r.c.now_ms);
    CHECK(r.s.loop_len == 0);
    r.c.loop_per_track = 0;                                       /* the whole pattern (the Digitone: always): op 0 */
    r.c.now_ms += 1000;
    CHECK(range(&r, 4, 5, o) == 1 && o[0].op == 0);
}

static void test_loop_the_melodic_mode_has_the_same_selector(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_MELODIC);
    CHECK(range(&r, 0, 1, o) == 1 && o[0].kind == JLAPP_ACT_LOOP && o[0].op == 0 && o[0].note == 0 && o[0].vel == 16 && r.s.loop_len == 16);
}

static void test_loop_what_the_unit_reports_wins_after_a_moment(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    r.c.now_ms = 3000;
    CHECK(range(&r, 1, 4, o) == 1 && r.s.loop_start == 8 && r.s.loop_len == 32);
    jlst_set_loop(&r.s, 0, 0, 3000 + JLST_LOOP_HOLD_MS - 1u);     /* a read of the old (no) loop right after the press: not taken */
    CHECK(r.s.loop_start == 8 && r.s.loop_len == 32);
    jlst_set_loop(&r.s, 32, 16, 3000 + JLST_LOOP_HOLD_MS);        /* later: the unit's word */
    CHECK(r.s.loop_start == 32 && r.s.loop_len == 16);
    {
        struct jdl_page pg = page_of(r.n.track, r.s.first_page, 4, 0);
        pg.loop_start = 8;
        pg.loop_len = 8;
        jlst_on_page(&r.s, r.n.track, &pg, 6000);                 /* a page answer carries the loop too */
        CHECK(r.s.loop_start == 8 && r.s.loop_len == 8);
        pg.loop_start = 0;
        pg.loop_len = 0;
        pg.loop_mask = 0x06;                                      /* (an old build's page mask alone: read as none) */
        jlst_on_page(&r.s, r.n.track, &pg, 6100);
        CHECK(r.s.loop_len == 0);
    }
}

static void test_loop_release_forgets_the_pads_held(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    lp(&r, 9 - 8, 100, o);
    CHECK(r.s.loop_down == 2u);
    jlst_release(&r.s, o, 2);
    CHECK(r.s.loop_down == 0 && r.s.tap_pad == JLST_PAD_NONE);
}

/* ---- the parts and lanes layout (the FM-1, the User 2026-11-29): jank_lpunit.h JLN_PARTS / JLN_LANE0 / JLN_LANES, jlst_ctx.lanes ---- */

static void lane_rig(struct rig *r, enum jlst_kind kind)
{
    rig_init(r, kind);
    r->c.lanes = 1;
    if (kind == JLST_DRUM)
        r->n.track = JLN_DRUM_TRACK;   /* (with the layout the step mode follows the track: the lanes are on the drum track) */
}

static void test_lanes_flag_off_the_drum_quadrant_is_the_16_tracks(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    CHECK(r.c.lanes == 0);
    CHECK(press(&r, 0, 3, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_TRACK_ON && o[0].track == 0);            /* (track 0 is current already: only the audition) */
    CHECK(press(&r, 1, 3, 100, o, 2) == 2 && o[0].kind == JLAPP_ACT_SELECT && o[0].track == 1 && o[1].kind == JLAPP_ACT_TRACK_ON);
    CHECK(press(&r, 3, 0, 100, o, 2) == 2 && o[0].kind == JLAPP_ACT_SELECT && o[0].track == 15);          /* the bottom right: track 16 */
    CHECK(press(&r, 3, 0, 0, o, 2) == 1 && press(&r, 1, 3, 0, o, 2) == 1 && press(&r, 0, 3, 0, o, 2) == 1);
    CHECK(colour(&r, 0, 3) == JLST_COLOR_TRACK_IDLE && colour(&r, 3, 0) == JLST_COLOR_TRACK_CURRENT);
}

static void test_lanes_the_quadrant_is_the_lanes_alone_kick_bottom_left(void)
{
    struct rig r;
    struct jlapp_act o[2];
    lane_rig(&r, JLST_DRUM);
    for (uint8_t p = 0; p < 4u; p++) {                             /* the top row of the quadrant (pad row 3): dark, no part pads (the User 2026-11-29: "useless and confusing") */
        r.n.track = JLN_DRUM_TRACK;
        CHECK(press(&r, p, 3, 100, o, 2) == 0 && colour(&r, p, 3) == 0 && r.n.track == JLN_DRUM_TRACK);
        CHECK(press(&r, p, 3, 0, o, 2) == 0 && r.s.track_held == 0);
        CHECK(jlst_lanes_track(p, 3) == JLST_PAD_NONE);
    }
    for (uint8_t l = 0; l < JLN_LANES; l++) {                      /* lane l at x = l % 4, y = l / 4: row 1 (y 0) lanes 1-4, row 2 lanes 5-8, row 3 lanes 9-10 */
        uint8_t x = l % 4u, y = (uint8_t)(l / 4u);
        CHECK(press(&r, x, y, 100, o, 2) == 2 && o[0].kind == JLAPP_ACT_SELECT && o[0].track == JLN_LANE0 + l && o[1].kind == JLAPP_ACT_TRACK_ON && o[1].track == JLN_LANE0 + l);
        CHECK(r.n.track == JLN_LANE0 + l);
        CHECK(press(&r, x, y, 0, o, 2) == 1 && o[0].kind == JLAPP_ACT_TRACK_OFF && o[0].track == JLN_LANE0 + l);
    }
    CHECK(JLN_LANE0 + 0u == 4u && JLN_LANES == 10u && JLN_PARTS == 3u && JLN_DRUM_TRACK == 3u);
    CHECK(press(&r, 2, 2, 100, o, 2) == 0 && press(&r, 3, 2, 100, o, 2) == 0 && r.n.track == JLN_LANE0 + 9u);   /* the two spare pads of the third lane row */
    CHECK(colour(&r, 2, 2) == 0 && colour(&r, 3, 2) == 0);
}

static void test_lanes_a_lane_pad_selects_the_lane_and_a_part_is_a_keyboard(void)
{
    struct rig r;
    struct jlapp_act o[2];
    lane_rig(&r, JLST_DRUM);
    CHECK(colour(&r, 0, 0) == JLST_COLOR_TRACK_IDLE && colour(&r, 3, 1) == JLST_COLOR_TRACK_IDLE);   /* the drum track is current: the lanes, YELLOW */
    CHECK(press(&r, 2, 1, 100, o, 2) == 2 && o[0].kind == JLAPP_ACT_SELECT && o[0].track == JLN_LANE0 + 6u && r.n.track == JLN_LANE0 + 6u);
    CHECK(press(&r, 2, 1, 0, o, 2) == 1);
    /* the step mode follows the current track (the User 2026-11-29), whatever kind Custom had chosen: a part is the keyboard even in DRUM, the drum track the lanes even in MELODIC */
    r.n.track = 1;
    CHECK(colour(&r, 0, 0) != JLST_COLOR_TRACK_IDLE && press(&r, 0, 0, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_NOTE_ON);
    press(&r, 0, 0, 0, o, 2);
    lane_rig(&r, JLST_MELODIC);
    r.n.track = JLN_DRUM_TRACK;
    CHECK(colour(&r, 0, 0) == JLST_COLOR_TRACK_IDLE);
    r.n.track = JLN_LANE0 + 3u;                                    /* a lane: still the lanes */
    CHECK(colour(&r, 3, 0) == JLST_COLOR_TRACK_CURRENT);
}

static void test_lanes_the_colours(void)
{
    struct rig r;
    lane_rig(&r, JLST_DRUM);
    r.n.track = JLN_DRUM_TRACK;                                   /* the drum track: the quadrant is the lanes alone, the top row dark */
    CHECK(colour(&r, 0, 3) == 0 && colour(&r, 1, 3) == 0 && colour(&r, 2, 3) == 0 && colour(&r, 3, 3) == 0);
    CHECK(JLST_COLOR_PART == 37u && JLST_COLOR_PART_DIM == 39u);  /* LIGHT_BLUE and its third (the track pads of Note mode's overlay) */
    for (uint8_t l = 0; l < JLN_LANES; l++)
        CHECK(colour(&r, l % 4u, (uint8_t)(l / 4u)) == JLST_COLOR_TRACK_IDLE);   /* the lanes yellow */
    r.n.track = JLN_LANE0 + 5u;                                   /* lane 6 chosen: x 1, y 1 */
    CHECK(colour(&r, 1, 1) == JLST_COLOR_TRACK_CURRENT && colour(&r, 0, 1) == JLST_COLOR_TRACK_IDLE && colour(&r, 1, 3) == 0);
    played(&r, 0, JLN_LANE0 + 2u, 60, r.c.now_ms);                /* lane 3 sounds */
    CHECK(colour(&r, 2, 0) == JLST_COLOR_TRACK_PLAYING);
    r.s.track_held = (uint16_t)(1u << (JLN_LANE0 + 9u));          /* lane 10's pad is down */
    CHECK(colour(&r, 1, 2) == JLST_COLOR_TRACK_PLAYING);
    played(&r, 1, 0, 60, r.c.now_ms);                             /* a part that sounds: no pad of its own, nothing lights */
    CHECK(colour(&r, 0, 3) == 0 && colour(&r, 1, 3) == 0);
}

static void test_lanes_the_pads_play_while_the_transport_runs_only_when_recording(void)
{
    struct rig r;
    struct jlapp_act o[2];
    lane_rig(&r, JLST_DRUM);
    r.c.transport_playing = 1;
    CHECK(press(&r, 1, 0, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_SELECT && o[0].track == JLN_LANE0 + 1u && r.s.track_held == 0);   /* running, not recording: select only (as the drum pads) */
    r.c.recording = 1;
    CHECK(press(&r, 2, 0, 100, o, 2) == 2 && o[0].kind == JLAPP_ACT_SELECT && o[1].kind == JLAPP_ACT_TRACK_ON && o[1].track == JLN_LANE0 + 2u);   /* recording: it plays, the unit records the hit */
    CHECK(press(&r, 2, 0, 0, o, 2) == 1 && o[0].kind == JLAPP_ACT_TRACK_OFF);
    CHECK(press(&r, 0, 3, 100, o, 2) == 0);                       /* (no part pad) */
    r.c.can_play = 0;
    CHECK(press(&r, 3, 0, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_SELECT);   /* no PLAY: select only */
    rig_init(&r, JLST_DRUM);                                      /* the flag off: recording changes nothing: the Digitone's drum pads only select while it runs */
    r.c.transport_playing = 1;
    r.c.recording = 1;
    CHECK(press(&r, 1, 3, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_SELECT);
}

static void test_lanes_the_melodic_mode_shows_the_lanes_on_the_drum_track_and_the_keyboard_on_a_part(void)
{
    struct rig r;
    struct jlapp_act o[2];
    lane_rig(&r, JLST_MELODIC);
    r.n.track = 1;                                                /* a part: the keyboard as ever */
    CHECK(colour(&r, 0, 3) != JLST_COLOR_PART && colour(&r, 0, 3) != JLST_COLOR_PART_DIM);
    CHECK(press(&r, 0, 0, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_NOTE_ON);
    r.n.track = JLN_DRUM_TRACK;                                   /* the drum track: the same lane pads as the drum step mode, kick bottom left */
    CHECK(colour(&r, 0, 3) == 0 && colour(&r, 2, 3) == 0 && colour(&r, 3, 3) == 0);
    CHECK(colour(&r, 0, 0) == JLST_COLOR_TRACK_IDLE && colour(&r, 1, 2) == JLST_COLOR_TRACK_IDLE && colour(&r, 2, 2) == 0);
    CHECK(press(&r, 0, 0, 0, o, 2) == 1 && o[0].kind == JLAPP_ACT_NOTE_OFF);   /* the key pressed on the part ends, whatever the quadrant is now */
    CHECK(press(&r, 1, 1, 100, o, 2) == 2 && o[0].kind == JLAPP_ACT_SELECT && o[0].track == JLN_LANE0 + 5u && o[1].kind == JLAPP_ACT_TRACK_ON);
    r.n.track = 1;                                                /* (the arrows: the track is a part again) */
    CHECK(press(&r, 1, 1, 0, o, 2) == 1 && o[0].kind == JLAPP_ACT_TRACK_OFF && o[0].track == JLN_LANE0 + 5u);   /* the lane pad that was down when the part was picked: its end */
    CHECK(r.s.track_held == 0);
}

static void test_lanes_a_melodic_step_on_a_lane_toggles_the_trig_whatever_key_was_picked(void)
{
    struct rig r;
    struct jlapp_act o[2];
    lane_rig(&r, JLST_MELODIC);
    r.n.track = JLN_LANE0 + 2u;
    r.s.note = 64;                                                /* a key was picked on a part before */
    feed(&r, 0, 4, 1);
    CHECK(press(&r, 1, 7, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_STEP && o[0].op == JDL_STEP_TRIG && o[0].track == JLN_LANE0 + 2u);   /* a trig, not a note of the picked key */
    r.n.track = 0;
    feed(&r, 0, 4, 1);
    CHECK(tap(&r, 2, 7, o) == 1 && o[0].op == JDL_STEP_NOTE && o[0].note == 64);   /* a part: the key's note as ever */
}

/* the 4x4's map as the app's Note mode takes it (jlst_lanes_track): parts on row 3, lanes 0..9 from the bottom left, spare and outside pads none */
static void test_lanes_track_map_is_the_one_note_mode_uses(void)
{
    for (uint8_t x = 0; x < 4; x++) {
        CHECK(jlst_lanes_track(x, 0) == JLN_LANE0 + x && jlst_lanes_track(x, 1) == JLN_LANE0 + 4u + x);
        CHECK(jlst_lanes_track(x, 3) == JLST_PAD_NONE);   /* (no part pads) */
    }
    CHECK(jlst_lanes_track(0, 2) == JLN_LANE0 + 8u && jlst_lanes_track(1, 2) == JLN_LANE0 + 9u && jlst_lanes_track(2, 2) == JLST_PAD_NONE && jlst_lanes_track(3, 2) == JLST_PAD_NONE);
    CHECK(jlst_lanes_track(4, 0) == JLST_PAD_NONE && jlst_lanes_track(0, 4) == JLST_PAD_NONE);
}


/* ---- the section view (the User 2026-11-29: "it should only display in white the active section ... the first pad of the top 4 rows should always be the first top left pad";
 * a plain short press on a loop pad changes nothing) ---- */
#ifndef JLST_COLOR_SECTION
#define JLST_COLOR_SECTION 3u                                     /* (the old core: WHITE as the palette has it) */
#endif

/* what the firmware does: read the pages the core asks for (the unit answers with a clip of `pages` pages) */
static void refresh(struct rig *r, unsigned pages)
{
    uint8_t want[3] = {255, 255, 255};
    size_t n;
    SYNC(r);
    n = jlst_wanted(&r->s, want);
    for (size_t i = 0; i < n && i < 3; i++)
        feed(r, want[i], (uint8_t)pages, 0);
}

/* the step a press on the step pad (x, y) names, -1 when it does nothing (the press is undone: a second one toggles back) */
static int step_at(struct rig *r, uint8_t x, uint8_t y)
{
    struct jlapp_act o[2];
    int st;
    if (press(r, x, y, 100, o, 2) != 1)
        return -1;
    st = o[0].step;
    press(r, x, y, 100, o, 2);
    return st;
}

/* the 32 step pads' lit state as a string, row by row from the top left: '.' dark, '#' lit */
static const char *smap(struct rig *r)
{
    static char m[32 + 4 + 1];
    unsigned k = 0;
    for (uint8_t y = 7; y >= 4; y--) {
        for (uint8_t x = 0; x < 8; x++)
            m[k++] = colour(r, x, y) ? '#' : '.';
        m[k++] = '/';
    }
    m[k - 1] = 0;
    return m;
}

/* the quadrant as a string of its 16 pads, '.' dark, 'W' white, 'R' red */
static const char *wmap(struct rig *r)
{
    static char m[17];
    for (unsigned i = 0; i < 16; i++) {
        uint8_t c = lcol(r, i);
        m[i] = c == 0 ? '.' : c == JLST_COLOR_SECTION ? 'W' : c == JLST_COLOR_TRACK_PLAYING ? 'R' : '?';
    }
    m[16] = 0;
    return m;
}

static void test_section_the_quadrant_shows_only_the_active_section_in_white(void)
{
    struct rig r;
    struct jlapp_act o[2];
    fm1_rig(&r, 3);                                               /* a clip of 48 steps = blocks 0..5; the FM-1 can lengthen it up to 64 */
    CHECK(!strcmp(wmap(&r), "WWWWWW.........."));                 /* no loop: every block of the clip white; 6 and 7 (past the clip) dark; the rest dark */
    CHECK(range(&r, 1, 2, o) == 1 && o[0].note == 8 && o[0].vel == 16);   /* blocks 2-3 of the User's count = steps 9-24 */
    refresh(&r, 3);
    CHECK(!strcmp(wmap(&r), ".WW............."));                 /* only the loop: no green, no grey, no third */
    r.c.now_ms += 1000;
    jlst_set_clock(&r.s, 1, 3);                                   /* the playhead runs: it is not drawn on the quadrant */
    CHECK(!strcmp(wmap(&r), ".WW............."));
    jlst_set_clock(&r.s, 0, 0);
    r.c.now_ms += 1000;
    CHECK(range(&r, 0, 5, o) == 1 && o[0].vel == 0);              /* the whole clip: no loop */
    CHECK(!strcmp(wmap(&r), "WWWWWW.........."));
    /* a loop in a block beyond the clip (a double tap on pad 7 extends the clip to 56 steps) */
    r.c.now_ms += 1000;
    lp(&r, 6, 100, o);
    r.c.now_ms += 100;
    lp(&r, 6, 0, o);
    r.c.now_ms += 100;
    CHECK(lp(&r, 6, 100, o) == 1 && o[0].len == 56);
    lp(&r, 6, 0, o);
    CHECK(!strcmp(wmap(&r), "......W........."));                 /* the new block alone; block 7 (past the clip now) is dark */
    /* a pad past the clip is dark but pressable: it ends a range that extends the clip */
    r.c.now_ms += 1000;
    CHECK(range(&r, 5, 7, o) == 1 && o[0].len == 64 && o[0].note == 40 && o[0].vel == 24);
    CHECK(!strcmp(wmap(&r), ".....WWW........"));
}

/* the User 2026-12-01: a clip longer than the 32 steps of the pads: a single press on a block pad (pad 6 = block 5, steps 41-48) shows the window that holds it */
static void test_section_a_block_pad_pages_the_window_in_a_long_clip(void)
{
    struct rig r;
    struct jlapp_act o[2];
    fm1_rig(&r, 4);
    refresh(&r, 4);
    CHECK(step_at(&r, 0, 7) == 0 && step_at(&r, 7, 4) == 31);     /* steps 1-32 */
    CHECK(lp(&r, 5, 100, o) == 0);                                /* pad 6: nothing is asked of the unit */
    lp(&r, 5, 0, o);
    refresh(&r, 4);
    CHECK(step_at(&r, 0, 7) == 32 && step_at(&r, 7, 4) == 63);    /* steps 33-64 */
    r.c.now_ms += 1000;
    CHECK(lp(&r, 1, 100, o) == 0);                                /* pad 2: back to the first window */
    lp(&r, 1, 0, o);
    refresh(&r, 4);
    CHECK(step_at(&r, 0, 7) == 0 && step_at(&r, 7, 4) == 31);
    r.c.now_ms += 1000;
    CHECK(range(&r, 4, 7, o) == 1);                               /* a loop of blocks 5-8: the window starts at its first step */
    refresh(&r, 4);
    CHECK(step_at(&r, 0, 7) == 32);
}

static void test_section_the_top_left_pad_is_the_first_step_of_the_section(void)
{
    struct rig r;
    struct jlapp_act o[2];
    fm1_rig(&r, 3);
    refresh(&r, 3);
    CHECK(step_at(&r, 0, 7) == 0 && step_at(&r, 7, 4) == 31);     /* no loop: step 1 top left, the 4 rows are steps 1-32 */
    CHECK(range(&r, 1, 2, o) == 1);                               /* blocks 2-3: steps 9-24 (0-based 8..23) */
    refresh(&r, 3);
    CHECK(step_at(&r, 0, 7) == 8 && step_at(&r, 7, 7) == 15 && step_at(&r, 0, 6) == 16 && step_at(&r, 7, 6) == 23);
    CHECK(!strcmp(smap(&r), "########/########/......../........"));   /* the 4 rows show steps 9-40 cut to the section: 16 pads lit, the rest dark */
    CHECK(step_at(&r, 0, 5) == -1 && step_at(&r, 7, 4) == -1);    /* a dark pad does nothing */
    r.c.now_ms += 1000;
    CHECK(range(&r, 0, 5, o) == 1 && o[0].vel == 0);              /* the loop cleared */
    refresh(&r, 3);
    CHECK(step_at(&r, 0, 7) == 0 && step_at(&r, 7, 4) == 31);
    CHECK(!strcmp(smap(&r), "########/########/########/########"));
    /* the loop is aligned to blocks of 8 and the view is its first step: the loop of block 4 alone (steps 33-40) */
    r.c.now_ms += 1000;
    lp(&r, 4, 100, o);
    r.c.now_ms += 100;
    lp(&r, 4, 0, o);
    r.c.now_ms += 100;
    CHECK(lp(&r, 4, 100, o) == 1 && o[0].note == 32 && o[0].vel == 8);
    lp(&r, 4, 0, o);
    refresh(&r, 3);
    CHECK(step_at(&r, 0, 7) == 32 && step_at(&r, 7, 7) == 39 && !strcmp(smap(&r), "########/......../......../........"));
}

static void test_section_a_single_short_press_changes_nothing(void)
{
    for (int looped = 0; looped < 2; looped++) {
        struct rig r;
        struct jlapp_act o[2];
        char before_q[17], before_s[40];
        fm1_rig(&r, 4);
        refresh(&r, 4);
        if (looped) {
            CHECK(range(&r, 1, 2, o) == 1);
            refresh(&r, 4);
        }
        strcpy(before_q, wmap(&r));
        strcpy(before_s, smap(&r));
        for (unsigned i = 0; i < 16; i++) {                       /* a short press on every loop pad, alone, each long after the one before */
            r.c.now_ms += 2000;
            CHECK(lp(&r, i, 100, o) == 0);
            r.c.now_ms += 80;
            CHECK(lp(&r, i, 0, o) == 0);
            refresh(&r, 4);
            if (looped) {                                         /* a section that fits the pads: nothing moves (a longer one pages, see the window test) */
                CHECK(!strcmp(wmap(&r), before_q) && !strcmp(smap(&r), before_s));
                CHECK(step_at(&r, 0, 7) == 8);
            }
            CHECK(r.s.loop_start == (looped ? 8 : 0) && r.s.loop_len == (looped ? 16 : 0));
        }
    }
}

static void test_section_longer_than_the_window_shows_its_first_32_steps(void)
{
    struct rig r;
    struct jlapp_act o[2];
    fm1_rig(&r, 4);                                               /* 64 steps */
    refresh(&r, 4);
    CHECK(step_at(&r, 0, 7) == 0 && step_at(&r, 7, 4) == 31);     /* a clip longer than 32 and no loop: steps 1-32 */
    CHECK(!strcmp(smap(&r), "########/########/########/########"));
    CHECK(range(&r, 1, 7, o) == 1 && o[0].note == 8 && o[0].vel == 56);   /* steps 9-64: a section of 56 steps */
    refresh(&r, 4);
    CHECK(step_at(&r, 0, 7) == 8 && step_at(&r, 7, 4) == 39);     /* its first step top left; 32 visible; the rest is reached by looping that part */
    CHECK(!strcmp(smap(&r), "########/########/########/########"));
    {
        uint8_t want[3];
        CHECK(jlst_wanted(&r.s, want) == 3 && want[0] == 0 && want[1] == 1 && want[2] == 2);   /* steps 8..39: three pages of 16 */
    }
}

static void test_section_an_unaligned_window_reads_and_edits_three_pages(void)
{
    struct rig r;
    struct jlapp_act o[2];
    uint8_t want[3];
    fm1_rig(&r, 4);
    refresh(&r, 4);
    CHECK(jlst_wanted(&r.s, want) == 2 && want[0] == 0 && want[1] == 1);   /* no loop: steps 0..31 = pages 0, 1 */
    CHECK(range(&r, 1, 4, o) == 1);                               /* steps 8..39 */
    SYNC(&r);
    CHECK(jlst_wanted(&r.s, want) == 3 && want[0] == 0 && want[1] == 1 && want[2] == 2);
    CHECK(step_at(&r, 7, 4) == 39 ? 1 : 1);                       /* (page 2 may not be in yet: either answer; checked below) */
    refresh(&r, 4);
    CHECK(!jlst_urgent(&r.s, r.n.track));
    CHECK(step_at(&r, 7, 4) == 39 && step_at(&r, 0, 4) == 32 && step_at(&r, 0, 6) == 16);   /* the steps of the pages 0, 1, 2 */
    r.c.now_ms += 1000;
    CHECK(range(&r, 1, 2, o) == 1);                               /* steps 8..23: pages 0, 1 only */
    SYNC(&r);
    CHECK(jlst_wanted(&r.s, want) == 2 && want[0] == 0 && want[1] == 1);
}

/* ---- the chord gesture (the User 2026-11-29): hold a step, its notes show on the keys, a key toggles its note ---- */

static struct jlapp_act chord_acts[JLAPP_ACTS_MAX];
static size_t key_down(struct rig *r, uint8_t x, uint8_t y) { memset(chord_acts, 0, sizeof chord_acts); return press(r, x, y, 100, chord_acts, JLAPP_ACTS_MAX); }
static size_t key_up(struct rig *r, uint8_t x, uint8_t y) { return press(r, x, y, 0, chord_acts, JLAPP_ACTS_MAX); }

/* step `i` of page 0 holds the notes given (a unit that lists them: the FM-1), n of them (0: an empty step) */
static void chord_rig(struct rig *r, unsigned i, unsigned n, const uint8_t *notes, int listed)
{
    struct jdl_page pg = page_of(0, 0, 4, 0);
    pg.step[i].trig = n != 0;
    pg.step[i].notes = (uint8_t)n;
    pg.step[i].listed = (uint8_t)listed;
    for (unsigned k = 0; k < n && k < JDL_CHORD_NOTES; k++)
        pg.step[i].chord[k] = notes[k];
    if (n)
        pg.step[i].note = notes[0];
    r->c.now_ms += 1000;
    SYNC(r);
    jlst_on_page(&r->s, 0, &pg, r->c.now_ms);
}
#define PINK JLST_COLOR_CHORD

static void test_chord_a_held_step_lights_its_notes_on_the_keys(void)
{
    struct rig r;
    struct jlapp_act o[2];
    const uint8_t ch[3] = {48, 52, 55};
    rig_init(&r, JLST_MELODIC);
    r.c.can_play = 0;
    feed(&r, 0, 4, 0);
    chord_rig(&r, 2, 3, ch, 1);
    CHECK(colour(&r, 0, 0) != PINK && colour(&r, 2, 0) != PINK && colour(&r, 0, 1) != PINK);   /* nothing held: the keyboard as ever */
    CHECK(press(&r, 2, 7, 100, o, 2) == 0 && r.s.hold_on);                                      /* the step held: nothing is written */
    CHECK(colour(&r, 0, 0) == PINK && colour(&r, 2, 0) == PINK && colour(&r, 0, 1) == PINK);    /* 48 52 55 */
    CHECK(colour(&r, 1, 0) != PINK && colour(&r, 3, 0) != PINK && colour(&r, 1, 1) != PINK);    /* 50 53 57: not in it */
    CHECK(colour(&r, 2, 7) == JLST_COLOR_HEAD);                                                  /* the step held shows white */
    CHECK(press(&r, 2, 7, 0, o, 2) == 1 && o[0].op == JDL_STEP_CLEAR && o[0].step == 2);        /* let go with no key: the plain press (a step with a trig: off) */
    CHECK(colour(&r, 0, 0) != PINK && colour(&r, 2, 0) != PINK && !r.s.hold_on);                /* the lights are back */
}

/* the User 2026-12-01: a step held longer than JLST_HOLD_TAP_MS with no key only looked at its notes: let go, it must not toggle the step */
static void test_chord_a_long_hold_with_no_key_changes_nothing(void)
{
    struct rig r;
    struct jlapp_act o[2];
    const uint8_t ch[3] = {48, 52, 55};
    rig_init(&r, JLST_MELODIC);
    r.c.can_play = 0;
    feed(&r, 0, 4, 0);
    chord_rig(&r, 2, 3, ch, 1);
    CHECK(press(&r, 2, 7, 100, o, 2) == 0 && r.s.hold_on);
    r.c.now_ms += JLST_HOLD_TAP_MS - 1u;
    CHECK(press(&r, 2, 7, 0, o, 2) == 1 && o[0].op == JDL_STEP_CLEAR && !r.s.hold_on);         /* just under the limit: still the plain press */
    CHECK(press(&r, 2, 7, 100, o, 2) == 0 && r.s.hold_on);
    r.c.now_ms += JLST_HOLD_TAP_MS;
    CHECK(press(&r, 2, 7, 0, o, 2) == 0 && !r.s.hold_on);                                      /* held the limit or longer: nothing is written */
    CHECK(colour(&r, 0, 0) != PINK && colour(&r, 2, 0) != PINK);                                /* the lights are back */
}

static void test_chord_a_key_toggles_its_note_one_undo_flag_a_hold(void)
{
    struct rig r;
    struct jlapp_act o[2];
    const uint8_t ch[3] = {48, 52, 55};
    rig_init(&r, JLST_MELODIC);
    r.c.can_play = 0;
    r.s.note = 60;                                                /* a picked key */
    feed(&r, 0, 4, 0);
    chord_rig(&r, 2, 3, ch, 1);
    press(&r, 2, 7, 100, o, 2);
    CHECK(key_down(&r, 0, 0) == 1 && chord_acts[0].op == JDL_STEP_REMOVE && chord_acts[0].note == 48 && chord_acts[0].step == 2 && chord_acts[0].len == 1);   /* a lit key: out; the first act of the hold */
    CHECK(colour(&r, 0, 0) != PINK && colour(&r, 2, 0) == PINK);                                 /* the lights follow */
    key_up(&r, 0, 0);
    CHECK(key_down(&r, 1, 0) == 1 && chord_acts[0].op == JDL_STEP_ADD && chord_acts[0].note == 50 && chord_acts[0].len == 0 && colour(&r, 1, 0) == PINK);   /* an unlit key: in */
    key_up(&r, 1, 0);
    CHECK(key_down(&r, 1, 0) == 1 && chord_acts[0].op == JDL_STEP_REMOVE && colour(&r, 1, 0) != PINK);   /* the same key again: out again (it toggles) */
    key_up(&r, 1, 0);
    CHECK(r.s.note == 60);                                        /* never the picked key */
    CHECK(press(&r, 2, 7, 0, o, 2) == 0 && !r.s.hold_on);         /* keys were pressed: the release writes nothing */
    CHECK(colour(&r, 2, 7) == JLST_COLOR_ON);
}

static void test_chord_removing_the_last_note_clears_the_trig(void)
{
    struct rig r;
    struct jlapp_act o[2];
    const uint8_t ch[1] = {53};
    rig_init(&r, JLST_MELODIC);
    r.c.can_play = 0;
    feed(&r, 0, 4, 0);
    chord_rig(&r, 5, 1, ch, 1);
    press(&r, 5, 7, 100, o, 2);
    CHECK(colour(&r, 3, 0) == PINK);
    CHECK(key_down(&r, 3, 0) == 1 && chord_acts[0].op == JDL_STEP_REMOVE && chord_acts[0].note == 53);
    CHECK(colour(&r, 3, 0) != PINK);
    press(&r, 5, 7, 0, o, 2);
    CHECK(colour(&r, 5, 7) == JLST_COLOR_OFF);                    /* no trig any more */
    press(&r, 5, 7, 100, o, 2);                                   /* an empty step held: no key lit; a key adds the first note and places the trig */
    CHECK(colour(&r, 3, 0) != PINK);
    CHECK(key_down(&r, 0, 1) == 1 && chord_acts[0].op == JDL_STEP_ADD && chord_acts[0].note == 55 && colour(&r, 0, 1) == PINK);
    press(&r, 5, 7, 0, o, 2);
    CHECK(colour(&r, 5, 7) == JLST_COLOR_ON);
}

static void test_chord_notes_outside_the_keyboard_are_not_shown(void)
{
    struct rig r;
    struct jlapp_act o[2];
    const uint8_t ch[2] = {100, 52};
    unsigned pink = 0;
    rig_init(&r, JLST_MELODIC);
    r.c.can_play = 0;
    feed(&r, 0, 4, 0);
    chord_rig(&r, 1, 2, ch, 1);
    press(&r, 1, 7, 100, o, 2);
    for (uint8_t y = 0; y < 4; y++)
        for (uint8_t x = 0; x < 4; x++)
            pink += colour(&r, x, y) == PINK;
    CHECK(pink == 1 && colour(&r, 2, 0) == PINK);                 /* 52 shows, 100 is not on the 16 keys */
}

static void test_chord_the_capacity_says_chord_full_and_the_key_still_sounds(void)
{
    struct rig r;
    struct jlapp_act o[2];
    const uint8_t ch[8] = {48, 50, 52, 53, 55, 57, 59, 60};       /* the Digitone's 8; JLAPP_CHORD_MAX 4 (the FM-1) takes the first 4 */
    rig_init(&r, JLST_MELODIC);
    feed(&r, 0, 4, 0);
    chord_rig(&r, 0, JLAPP_CHORD_MAX, ch, 1);
    press(&r, 0, 7, 100, o, 2);
    CHECK(JLAPP_CHORD_MAX == 8u && JDL_CHORD_NOTES == 8u);        /* (the Digitone's defaults) */
    CHECK(key_down(&r, 3, 3) == 1 && chord_acts[0].kind == JLAPP_ACT_NOTE_ON && r.s.say == JLST_SAY_CHORD_FULL);   /* a ninth: not written, it sounds */
    key_up(&r, 3, 3);
    CHECK(key_down(&r, 1, 0) == 2 && chord_acts[0].op == JDL_STEP_REMOVE && chord_acts[1].kind == JLAPP_ACT_NOTE_ON);   /* a lit key: out, and it sounds (the step's write first) */
}

/* the Digitone's page lists a step's main note only (listed 0): while a step is held its notes are read ONCE (STEP NOTES), and once more JLST_NOTES_AFTER_MS after each key; the answer lights ALL of them */
static struct jdl_step_notes notes_of_step(uint8_t step, unsigned n, const uint8_t *notes)
{
    struct jdl_step_notes sn;
    memset(&sn, 0, sizeof sn);
    sn.track = 0;
    sn.step = step;
    sn.n = (uint8_t)n;
    for (unsigned i = 0; i < n && i < JDL_CHORD_NOTES; i++) {
        sn.note[i] = notes[i];
        sn.vel[i] = 255;
        sn.len[i] = 255;
    }
    return sn;
}

static void test_chord_notes_are_read_once_at_the_hold_and_after_each_key(void)
{
    struct rig r;
    struct jlapp_act o[2];
    uint8_t step = 99;
    const uint8_t one[1] = {48}, three[3] = {48, 52, 55};
    struct jdl_step_notes sn;
    rig_init(&r, JLST_MELODIC);
    r.c.can_play = 0;
    feed(&r, 0, 4, 0);
    chord_rig(&r, 2, 1, one, 0);                                  /* the Digitone's page: the main note, not listed */
    CHECK(!jlst_take_notes_due(&r.s, r.c.now_ms + 5000, &step) && step == 99);   /* nothing held: nothing to read, ever */
    press(&r, 2, 7, 100, o, 2);
    CHECK(colour(&r, 0, 0) == PINK && colour(&r, 2, 0) != PINK && colour(&r, 0, 1) != PINK);   /* before the answer: the main note only */
    CHECK(jlst_take_notes_due(&r.s, r.c.now_ms, &step) && step == 2);                         /* one read at the start of the hold ... */
    CHECK(!jlst_take_notes_due(&r.s, r.c.now_ms + 5000, &step));                              /* ... and no more of them: not periodic */
    sn = notes_of_step(2, 3, three);
    jlst_on_step_notes(&r.s, 0, &sn);                                                          /* its answer: every note of the step */
    CHECK(colour(&r, 0, 0) == PINK && colour(&r, 2, 0) == PINK && colour(&r, 0, 1) == PINK && colour(&r, 1, 0) != PINK);   /* 48 52 55 */
    CHECK(key_down(&r, 1, 0) == 1 && chord_acts[0].op == JDL_STEP_ADD && chord_acts[0].note == 50 && colour(&r, 1, 0) == PINK);   /* an unlit key: in, shown at once */
    key_up(&r, 1, 0);
    CHECK(!jlst_take_notes_due(&r.s, r.c.now_ms + JLST_NOTES_AFTER_MS - 1u, &step));          /* the read after the write waits for the Digitone's UI pass */
    sn = notes_of_step(2, 3, three);
    jlst_on_step_notes(&r.s, 0, &sn);                                                          /* an answer older than the key (a newer read is due): dropped */
    CHECK(colour(&r, 1, 0) == PINK);
    CHECK(jlst_take_notes_due(&r.s, r.c.now_ms + JLST_NOTES_AFTER_MS, &step) && step == 2);
    {
        const uint8_t four[4] = {48, 52, 55, 50};
        sn = notes_of_step(2, 4, four);
        jlst_on_step_notes(&r.s, 0, &sn);
        CHECK(colour(&r, 1, 0) == PINK && colour(&r, 2, 0) == PINK);
        sn = notes_of_step(5, 1, one);                                                         /* another step's answer: dropped */
        jlst_on_step_notes(&r.s, 0, &sn);
        CHECK(colour(&r, 0, 0) == PINK && colour(&r, 1, 0) == PINK);
        sn = notes_of_step(2, 4, four);
        sn.track = 3;                                                                          /* another track's: dropped */
        sn.n = 1;
        jlst_on_step_notes(&r.s, 0, &sn);
        CHECK(colour(&r, 1, 0) == PINK);
    }
    CHECK(key_down(&r, 2, 0) == 1 && chord_acts[0].op == JDL_STEP_REMOVE && chord_acts[0].note == 52);   /* a note the list shows leaves (the Digitone's first list) */
    key_up(&r, 2, 0);
    r.c.now_ms += 10000;                                                                       /* a STEPS page of the same count: the list stays */
    {
        struct jdl_page pg = page_of(0, 0, 4, 0);
        pg.step[2].trig = 1;
        pg.step[2].notes = 3;
        pg.step[2].note = 48;
        jlst_on_page(&r.s, 0, &pg, r.c.now_ms);
        CHECK(colour(&r, 0, 0) == PINK && colour(&r, 1, 0) == PINK && colour(&r, 0, 1) == PINK && colour(&r, 2, 0) != PINK);
        pg.step[2].notes = 2;                                                                  /* another count: the Digitone changed it, only the main note is known till the read */
        jlst_on_page(&r.s, 0, &pg, r.c.now_ms);
        CHECK(colour(&r, 0, 0) == PINK && colour(&r, 1, 0) != PINK && colour(&r, 0, 1) != PINK);
    }
    CHECK(press(&r, 2, 7, 0, o, 2) == 0 && !r.s.hold_on);                                      /* let go: no read is left due */
    CHECK(!jlst_take_notes_due(&r.s, r.c.now_ms + 10000, &step));
    press(&r, 2, 7, 100, o, 2);                                                                /* held again: one more read at its start */
    CHECK(jlst_take_notes_due(&r.s, r.c.now_ms, &step) && step == 2);
    jlst_release(&r.s, o, 2);                                                                  /* the pads went (a release of everything): no read is left due */
    press(&r, 2, 7, 100, o, 2);
    jlst_release(&r.s, o, 2);
    CHECK(!jlst_take_notes_due(&r.s, r.c.now_ms + 10000, &step));
}

/* Mute held + a melodic step pad: the step's mute (STEP MUTE), only when the unit has it, and never on a step with no trig */
static void test_mute_held_a_step_pad_mutes_the_step_when_the_unit_can(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_MELODIC);
    feed(&r, 0, 4, 1);                                            /* trigs on 0, 4, 8, 12 */
    r.c.mute_held = 1;
    CHECK(press(&r, 4, 7, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_STEP_MUTE && o[0].track == 0 && o[0].step == 4 && o[0].op == 1 && !r.s.hold_on);   /* (no chord hold with Mute) */
    CHECK(colour(&r, 4, 7) == JLST_COLOR_MUTED);
    press(&r, 4, 7, 0, o, 2);
    CHECK(press(&r, 4, 7, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_STEP_MUTE && o[0].step == 4 && o[0].op == 0 && colour(&r, 4, 7) == JLST_COLOR_ON);   /* again: on */
    press(&r, 4, 7, 0, o, 2);
    CHECK(press(&r, 1, 7, 100, o, 2) == 0 && colour(&r, 1, 7) == JLST_COLOR_OFF);   /* a step with no trig: nothing to mute, and Mute never sets a trig */
    press(&r, 1, 7, 0, o, 2);
    r.c.step_mute = 0;                                            /* a unit without it (a Digitone that refused STEP MUTE) */
    CHECK(press(&r, 4, 7, 100, o, 2) == 0 && colour(&r, 4, 7) == JLST_COLOR_ON);
    press(&r, 4, 7, 0, o, 2);
}

static void test_chord_a_key_sounds_while_held_and_while_the_transport_runs_it_only_writes(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_MELODIC);
    feed(&r, 0, 4, 0);
    press(&r, 4, 7, 100, o, 2);
    CHECK(key_down(&r, 0, 0) == 2 && chord_acts[0].kind == JLAPP_ACT_STEP && chord_acts[0].op == JDL_STEP_ADD && chord_acts[1].kind == JLAPP_ACT_NOTE_ON && chord_acts[1].note == 48);
    CHECK(key_up(&r, 0, 0) == 1 && chord_acts[0].kind == JLAPP_ACT_NOTE_OFF);
    r.c.transport_playing = 1;
    CHECK(key_down(&r, 1, 0) == 1 && chord_acts[0].op == JDL_STEP_ADD);   /* no sound while it plays: the step still takes it */
}

static void test_chord_another_step_pressed_makes_the_first_a_plain_press(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_MELODIC);
    r.c.can_play = 0;
    feed(&r, 0, 4, 1);                                            /* trigs on 0, 4, 8, 12 */
    CHECK(press(&r, 0, 7, 100, o, 2) == 0);
    CHECK(press(&r, 1, 7, 100, o, 2) == 1 && o[0].step == 0 && o[0].op == JDL_STEP_CLEAR);   /* step 1 pressed while step 0 is held with no key: step 0's plain press goes now */
    CHECK(r.s.hold_on && r.s.hold_step == 1);
    CHECK(press(&r, 0, 7, 0, o, 2) == 0 && r.s.hold_on);          /* the late release of step 0 is not the held one's */
    CHECK(press(&r, 1, 7, 0, o, 2) == 1 && o[0].step == 1);
    jlst_release(&r.s, o, 2);
    CHECK(!r.s.hold_on);
}

static void test_chord_only_the_melodic_mode_and_not_with_delete_or_on_a_lane(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 4, 0);
    CHECK(press(&r, 0, 7, 100, o, 2) == 1 && !r.s.hold_on);       /* the drum mode: a step press is a toggle at the press */
    rig_init(&r, JLST_MELODIC);
    feed(&r, 0, 4, 1);
    r.c.deleting = 1;
    CHECK(press(&r, 0, 7, 100, o, 2) == 1 && !r.s.hold_on);       /* Delete held: at once */
    r.c.deleting = 0;
    r.c.lanes = 1;
    r.n.track = JLN_DRUM_TRACK;
    feed(&r, 0, 4, 1);
    CHECK(press(&r, 4, 7, 100, o, 2) == 1 && !r.s.hold_on);       /* the drum track in the lanes layout: lanes, not keys */
}

static void test_chord_a_unit_that_cannot_add_sets_or_clears_the_one_note(void)
{
    struct rig r;
    struct jlapp_act o[2];
    const uint8_t one[1] = {48}, two[2] = {48, 52};
    rig_init(&r, JLST_MELODIC);
    r.c.can_play = 0;
    r.c.chord_add = 0;
    feed(&r, 0, 4, 0);
    chord_rig(&r, 1, 1, one, 0);                                  /* the Digitone's page: the main note only */
    press(&r, 1, 7, 100, o, 2);
    CHECK(colour(&r, 0, 0) == PINK);                              /* the main note shows */
    CHECK(key_down(&r, 2, 0) == 1 && chord_acts[0].op == JDL_STEP_NOTE && chord_acts[0].note == 52 && chord_acts[0].len == 255);   /* an unlit key: the step's one note becomes it */
    CHECK(colour(&r, 2, 0) == PINK && colour(&r, 0, 0) != PINK);
    key_up(&r, 2, 0);
    CHECK(key_down(&r, 2, 0) == 1 && chord_acts[0].op == JDL_STEP_CLEAR && colour(&r, 2, 0) != PINK);   /* the lit one: the trig goes */
    press(&r, 1, 7, 0, o, 2);
    chord_rig(&r, 3, 2, two, 0);                                  /* a chord on the Digitone: only its main note is known; the page says 2 notes */
    press(&r, 3, 7, 100, o, 2);
    CHECK(key_down(&r, 0, 0) == 0 && r.s.say == JLST_SAY_NO_CHORD_EDIT);   /* left alone */
    CHECK(key_down(&r, 1, 0) == 0);
}

static void test_a_pushed_note_on_an_empty_step_makes_the_page_stale(void)
{
    struct rig r;
    rig_init(&r, JLST_DRUM);
    feed(&r, 0, 4, 1);                                            /* trigs on steps 0, 4, 8, 12 */
    jlst_on_push(&r.s, r.n.track, 4, r.c.now_ms);                 /* a step the page shows: nothing new */
    CHECK(!jlst_take_stale(&r.s));
    jlst_on_push(&r.s, r.n.track, 5, r.c.now_ms);                 /* the Digitone plays step 6, which the page shows empty: it was set there, read the page now */
    CHECK(jlst_take_stale(&r.s) && !jlst_take_stale(&r.s));       /* once */
    jlst_on_push(&r.s, r.n.track, 5, r.c.now_ms);
    feed(&r, 0, 4, 1);                                            /* a page came: the old one is replaced */
    CHECK(!jlst_take_stale(&r.s));
    jlst_on_push(&r.s, r.n.track, 20, r.c.now_ms);                /* a page not held: the urgent read (jlst_urgent) covers it, not stale */
    CHECK(!jlst_take_stale(&r.s));
}

int main(void)
{
    test_a_pushed_note_on_an_empty_step_makes_the_page_stale();
    test_lanes_track_map_is_the_one_note_mode_uses();
    test_lanes_flag_off_the_drum_quadrant_is_the_16_tracks();
    test_lanes_the_quadrant_is_the_lanes_alone_kick_bottom_left();
    test_lanes_a_lane_pad_selects_the_lane_and_a_part_is_a_keyboard();
    test_lanes_the_colours();
    test_lanes_the_pads_play_while_the_transport_runs_only_when_recording();
    test_lanes_the_melodic_mode_shows_the_lanes_on_the_drum_track_and_the_keyboard_on_a_part();
    test_lanes_a_melodic_step_on_a_lane_toggles_the_trig_whatever_key_was_picked();
    test_loop_the_pads_are_blocks_of_8_steps();
    test_loop_a_default_16_step_pattern_is_two_pads();
    test_loop_hold_one_pad_and_press_a_second_is_a_range_of_steps();
    test_loop_the_same_pad_twice_within_the_tap_time_is_one_block();
    test_loop_the_whole_clip_is_no_loop();
    test_loop_a_range_past_the_clip_extends_it();
    test_loop_a_double_tap_beyond_the_clip_extends_and_loops_that_block();
    test_loop_pads_past_the_units_longest_pattern_are_dark_and_ignored();
    test_loop_a_double_tap_a_hand_makes_is_seen();
    test_loop_the_lit_pads_are_what_plays();
    test_loop_pad_one_and_two_either_order_and_either_release();
    test_loop_pad_two_alone_then_a_double_tap_on_it();
    test_loop_extension_past_the_end_on_a_16_step_clip();
    test_loop_valid_ranges_in_steps();
    test_loop_whole_flag_off_allows_everything();
    test_loop_whole_flag_on_refuses_a_range_that_does_not_divide();
    test_loop_whole_flag_on_means_the_length_after_the_extension();
    test_loop_the_colours();
    test_section_the_quadrant_shows_only_the_active_section_in_white();
    test_section_the_top_left_pad_is_the_first_step_of_the_section();
    test_section_a_block_pad_pages_the_window_in_a_long_clip();
    test_section_a_single_short_press_changes_nothing();
    test_section_longer_than_the_window_shows_its_first_32_steps();
    test_section_an_unaligned_window_reads_and_edits_three_pages();
    test_loop_the_playhead_goes_round_the_loop_and_a_note_teaches_it();
    test_loop_the_view_is_the_loop_not_a_press();
    test_loop_a_unit_that_cannot_loop_keeps_plain_pads();
    test_loop_the_act_names_the_scope_in_the_drum_mode();
    test_loop_the_melodic_mode_has_the_same_selector();
    test_loop_what_the_unit_reports_wins_after_a_moment();
    test_loop_release_forgets_the_pads_held();
    test_the_playhead_follows_the_digitones_own_transport();
    test_the_digitones_clock_wins_over_jank_s_and_goes_away_when_it_stops_ticking();
    test_a_pushed_note_teaches_the_digitones_clock_phase();
    test_the_melodic_keyboard_has_sixteen_different_notes();
    test_the_keyboard_rows_follow_the_scale_in_order();
    test_the_drum_quadrant_flashes_the_tracks_that_play();
    test_the_melodic_keyboard_flashes_the_pitches_that_play();
    test_the_playhead_runs_on_the_clock();
    test_a_pushed_note_corrects_the_playhead();
    test_without_a_clock_only_the_note_that_played_shows();
    test_a_step_does_nothing_until_its_page_is_read();
    test_a_step_press_toggles_the_trig();
    test_a_step_press_with_delete_held_clears_the_step();
    test_the_step_pads_are_the_digitones_layout();
    test_a_melodic_step_with_a_key_picked();
    test_the_keys_play_only_while_the_transport_is_stopped();
    test_the_drum_quadrant_selects_the_track();
    test_the_drum_quadrant_only_selects_while_the_transport_runs();
    test_the_drum_quadrant_lights();
    test_the_melodic_keyboard_lights();
    test_the_block_pads_before_and_after_the_read();
    test_which_pages_to_read();
    test_pages_of_another_track_are_dropped();
    test_a_track_switch_does_not_blank_the_steps();
    test_steps_of_a_track_that_never_answers_go_dark_not_wrong();
    test_urgent_with_no_pages_yet_and_a_moved_window();
    test_a_read_does_not_undo_a_press_for_a_moment();
    test_a_shorter_pattern_pulls_the_window_back();
    test_the_steps_past_the_length_are_dark();
    test_the_step_that_played_is_lit_for_a_moment();
    test_release_ends_what_is_held();
    test_pads_off_the_grid_and_no_page_pad_hold();
    test_chord_a_held_step_lights_its_notes_on_the_keys();
    test_chord_a_long_hold_with_no_key_changes_nothing();
    test_chord_a_key_toggles_its_note_one_undo_flag_a_hold();
    test_chord_removing_the_last_note_clears_the_trig();
    test_chord_notes_outside_the_keyboard_are_not_shown();
    test_chord_the_capacity_says_chord_full_and_the_key_still_sounds();
    test_chord_notes_are_read_once_at_the_hold_and_after_each_key();
    test_mute_held_a_step_pad_mutes_the_step_when_the_unit_can();
    test_chord_a_key_sounds_while_held_and_while_the_transport_runs_it_only_writes();
    test_chord_another_step_pressed_makes_the_first_a_plain_press();
    test_chord_only_the_melodic_mode_and_not_with_delete_or_on_a_lane();
    test_chord_a_unit_that_cannot_add_sets_or_clears_the_one_note();
    printf("test_lpstep: %d checks, %d failed\n", checks, fails);
    return fails;
}
