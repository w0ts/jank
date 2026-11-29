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
    r->c.loop_ok = 0;                  /* (the loop gestures are on only in the tests of them: loop_rig) */
    r->c.loop_per_track = 0;
    r->c.loop_whole = 0;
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

static void feed(struct rig *r, uint8_t page, uint8_t pages, int every4)
{
    struct jdl_page pg = page_of(r->n.track, page, pages, every4);
    pg.loop_mask = (uint8_t)r->s.loop_mask;                       /* (the unit agrees with the loop shown) */
    jlst_on_page(&r->s, r->n.track, &pg, r->c.now_ms);
}

static size_t press(struct rig *r, uint8_t x, uint8_t y, uint8_t v, struct jlapp_act *o, size_t max)
{
    return jlst_pad(&r->s, &r->c, x, y, v, o, max);
}

static uint8_t colour(struct rig *r, uint8_t x, uint8_t y)
{
    struct jlx_frame f;
    memset(&f, 0, sizeof f);
    jlst_frame(&r->s, &r->c, &f);
    return f.led[y * 8u + x].color;
}

static void test_a_step_does_nothing_until_its_page_is_read(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_MELODIC);
    CHECK(press(&r, 0, 7, 100, o, 2) == 0);                       /* nothing read yet: nothing to toggle */
    CHECK(colour(&r, 0, 7) == 0);                                 /* and the pad is dark */
    feed(&r, 0, 4, 1);
    CHECK(press(&r, 0, 7, 100, o, 2) == 1);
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
        CHECK(press(&r, 1, 7, 100, o, 2) == 1 && o[0].op != JDL_STEP_CLEAR);   /* Delete let go: a press sets again */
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
    CHECK(press(&r, 1, 7, 100, o, 2) == 1 && o[0].op == JDL_STEP_NOTE && o[0].note == 48 && o[0].step == 1);   /* an empty step gets the trig with the note */
    CHECK(press(&r, 1, 7, 100, o, 2) == 1 && o[0].op == JDL_STEP_CLEAR);   /* the same note again: off */
    CHECK(press(&r, 0, 7, 100, o, 2) == 1 && o[0].op == JDL_STEP_NOTE && o[0].note == 48 && o[0].step == 0);   /* a step with another note (40): the picked note replaces it */
    CHECK(press(&r, 0, 7, 100, o, 2) == 1 && o[0].op == JDL_STEP_CLEAR);   /* now it is 48: off */
    press(&r, 1, 0, 100, o, 2);                                   /* the next key, D (50) */
    CHECK(r.s.note == 50);
    CHECK(press(&r, 2, 7, 100, o, 2) == 1 && o[0].op == JDL_STEP_NOTE && o[0].note == 50);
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

static void test_the_page_pads(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    CHECK(colour(&r, 4, 3) == JLST_COLOR_PAGE_ON && colour(&r, 5, 3) == JLST_COLOR_PAGE_ON && colour(&r, 6, 3) == JLST_COLOR_PAGE_LOOP);   /* before the read: all four, 1 and 2 shown */
    feed(&r, 0, 3, 1);                                            /* a pattern of 3 pages */
    CHECK(colour(&r, 7, 3) == 0 && colour(&r, 6, 3) == JLST_COLOR_PAGE_LOOP);   /* page 4 does not exist */
    CHECK(press(&r, 7, 3, 100, o, 2) == 0 && r.s.first_page == 0);            /* and cannot be picked */
    CHECK(press(&r, 6, 3, 100, o, 2) == 0 && r.s.first_page == 2);
    CHECK(colour(&r, 6, 3) == JLST_COLOR_PAGE_ON && colour(&r, 4, 3) == JLST_COLOR_PAGE_LOOP);
    CHECK(colour(&r, 0, 7) == 0);                                 /* the page changed: its steps are not read yet */
    CHECK(colour(&r, 4, 2) == 0 && colour(&r, 7, 0) == 0);        /* the rest of the quadrant is free */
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
    press(&r, 6, 3, 100, o, 2);
    CHECK(jlst_wanted(&r.s, pg) == 2 && pg[0] == 2 && pg[1] == 3);
    press(&r, 7, 3, 100, o, 2);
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
    press(&r, 6, 3, 100, o, 2);                                   /* the window moves before the first read: page 0 is still what is wanted */
    CHECK(jlst_urgent(&r.s, 0));
    feed(&r, 0, 4, 0);
    feed(&r, 1, 4, 0);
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
    press(&r, 7, 3, 100, o, 2);                                   /* page 4 */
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

/* ---- the loop selector (the owner 2026-11-29): Launchpad 95's LoopSelectorComponent ---- */

static void loop_rig(struct rig *r, enum jlst_kind kind)
{
    rig_init(r, kind);
    r->c.loop_ok = 1;
    feed(r, 0, 4, 0);                                             /* a pattern of 4 pages */
}

/* the pad of page i: x 4..7, y 3 for pages 0..3 (the quadrant's reading order: pad i = (3 - y) * 4 + (x - 4)) */
static uint8_t px(unsigned i) { return (uint8_t)(4u + i % 4u); }
static uint8_t py(unsigned i) { return (uint8_t)(3u - i / 4u); }
static size_t lp(struct rig *r, unsigned i, uint8_t v, struct jlapp_act *o) { return press(r, px(i), py(i), v, o, 2); }
static uint8_t lcol(struct rig *r, unsigned i) { return colour(r, px(i), py(i)); }

static void test_loop_hold_one_pad_and_press_a_second(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    r.n.track = 3;
    CHECK(lp(&r, 1, 100, o) == 0 && r.s.first_page == 1);        /* the first pad of a pair: a plain press, the view moves */
    CHECK(lp(&r, 3, 100, o) == 1 && o[0].kind == JLAPP_ACT_LOOP && o[0].note == 1 && o[0].vel == 3 && o[0].track == 3 && o[0].op == 0);
    CHECK(r.s.loop_mask == 0x0E && r.s.first_page == 1);         /* pages 2..4; the view: the first of them */
    CHECK(jlapp_loop_mask(&o[0]) == 0x0E);
    CHECK(lp(&r, 3, 0, o) == 0 && lp(&r, 1, 0, o) == 0 && r.s.loop_down == 0);   /* the second let go first, then the first: no more acts */
    CHECK(lcol(&r, 0) == 0);                                      /* outside the loop: dark */
    CHECK(lcol(&r, 1) == JLST_COLOR_PAGE_ON && lcol(&r, 2) == JLST_COLOR_PAGE_ON);   /* the pages in the view */
    CHECK(lcol(&r, 3) == JLST_COLOR_PAGE_LOOP);                   /* in the loop, not in the view */
}

static void test_loop_the_release_order_and_the_order_of_the_pair(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    CHECK(lp(&r, 3, 100, o) == 0 && lp(&r, 1, 100, o) == 1);     /* the higher pad first: the same range */
    CHECK(o[0].note == 1 && o[0].vel == 3 && r.s.loop_mask == 0x0E && r.s.first_page == 1);
    CHECK(lp(&r, 3, 0, o) == 0 && lp(&r, 1, 0, o) == 0 && r.s.loop_down == 0);   /* the first pad is let go last: the loop stays */
    CHECK(r.s.loop_mask == 0x0E);
    r.c.now_ms += 1000;
    CHECK(lp(&r, 2, 100, o) == 0 && lp(&r, 2, 0, o) == 0);       /* nothing is held now: a pad pressed alone is no range with the old ones */
    loop_rig(&r, JLST_DRUM);
    CHECK(lp(&r, 0, 100, o) == 0 && lp(&r, 2, 100, o) == 1 && o[0].note == 0 && o[0].vel == 2);   /* 1, 3 */
    CHECK(lp(&r, 0, 0, o) == 0 && r.s.loop_down == 4u);          /* the first let go: the second is still held, the range can be changed with a third */
    CHECK(lp(&r, 3, 100, o) == 1 && o[0].note == 2 && o[0].vel == 3 && r.s.loop_mask == 0x0C && r.s.first_page == 2);
    CHECK(lp(&r, 2, 0, o) == 0 && lp(&r, 3, 0, o) == 0 && r.s.loop_down == 0);
}

static void test_loop_the_whole_pattern_is_no_loop(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    lp(&r, 1, 100, o);
    lp(&r, 2, 100, o);
    CHECK(r.s.loop_mask == 0x06);
    lp(&r, 1, 0, o);
    lp(&r, 2, 0, o);
    r.c.now_ms += 1000;
    CHECK(lp(&r, 3, 100, o) == 0 && r.s.first_page == 1);        /* (3 is outside the loop: the view stays) */
    lp(&r, 3, 0, o);
    CHECK(lp(&r, 0, 100, o) == 0 && lp(&r, 3, 100, o) == 1);     /* the first and the last page: the whole pattern */
    CHECK(o[0].kind == JLAPP_ACT_LOOP && o[0].vel == JLST_LOOP_NONE && o[0].note == 0 && jlapp_loop_mask(&o[0]) == 0);
    CHECK(r.s.loop_mask == 0 && r.s.first_page == 0);
    CHECK(lcol(&r, 2) == JLST_COLOR_PAGE_LOOP && lcol(&r, 3) == JLST_COLOR_PAGE_LOOP);   /* no loop: every page of the pattern shows as inside */
}

static void test_loop_the_same_pad_twice_within_250_ms_loops_that_page(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    r.c.now_ms = 5000;
    CHECK(lp(&r, 2, 100, o) == 0 && lp(&r, 2, 0, o) == 0);
    r.c.now_ms = 5000 + JLST_TAP_MS - 1u;
    CHECK(lp(&r, 2, 100, o) == 1 && o[0].kind == JLAPP_ACT_LOOP && o[0].note == 2 && o[0].vel == 2);
    CHECK(r.s.loop_mask == 0x04 && r.s.first_page == 2 && jlapp_loop_mask(&o[0]) == 0x04);
    lp(&r, 2, 0, o);
    r.c.now_ms += 10;
    CHECK(lp(&r, 2, 100, o) == 0);                               /* a third press at once is not another double: the tap was used up */
    lp(&r, 2, 0, o);
    loop_rig(&r, JLST_DRUM);                                      /* exactly 250 ms: too slow */
    r.c.now_ms = 5000;
    lp(&r, 2, 100, o);
    lp(&r, 2, 0, o);
    r.c.now_ms = 5000 + JLST_TAP_MS;
    CHECK(lp(&r, 2, 100, o) == 0 && r.s.loop_mask == 0);
    lp(&r, 2, 0, o);
    r.c.now_ms = 5000 + JLST_TAP_MS + 100u;                      /* two different pads quickly: no double press */
    CHECK(lp(&r, 1, 100, o) == 0 && r.s.first_page == 1 && r.s.loop_mask == 0);
}

static void test_loop_a_double_press_on_a_page_outside_the_loop_moves_the_loop_there(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    jlst_set_loop(&r.s, 0x03, r.c.now_ms);                       /* the unit loops pages 1 and 2 */
    r.c.now_ms = 9000;
    CHECK(lp(&r, 3, 100, o) == 0 && r.s.first_page == 0);        /* a single press outside the loop: the view does not leave it */
    lp(&r, 3, 0, o);
    r.c.now_ms += 100;
    CHECK(lp(&r, 3, 100, o) == 1 && o[0].note == 3 && o[0].vel == 3 && r.s.loop_mask == 0x08 && r.s.first_page == 3);
}

static void test_loop_a_single_press_moves_the_view_inside_the_loop_only(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    jlst_set_loop(&r.s, 0x0E, r.c.now_ms);                       /* pages 2..4 */
    CHECK(r.s.first_page == 1);                                  /* the view was on page 1 (outside): it went into the loop */
    CHECK(lp(&r, 0, 100, o) == 0 && r.s.first_page == 1);        /* page 1: outside */
    lp(&r, 0, 0, o);
    r.c.now_ms += 1000;
    CHECK(lp(&r, 3, 100, o) == 0 && r.s.first_page == 3 && !r.s.have[0]);   /* inside: the view goes there, its steps are read again */
    lp(&r, 3, 0, o);
    jlst_set_loop(&r.s, 0x03, r.c.now_ms);                       /* a loop of pages 1, 2 reported while the view is on page 4: the view comes back to its first page */
    CHECK(r.s.first_page == 0);
    jlst_set_loop(&r.s, 0x0C, r.c.now_ms);                       /* 3, 4: the view moves on to the first page at or after it */
    CHECK(r.s.first_page == 2);
    r.s.first_page = 1;
    jlst_set_loop(&r.s, 0x0A, r.c.now_ms);                       /* 2, 4 with the view on 2: stays */
    CHECK(r.s.first_page == 1);
    r.s.first_page = 2;
    jlst_set_loop(&r.s, 0x0A, r.c.now_ms);                       /* the view on 3, outside: the next page of the loop */
    CHECK(r.s.first_page == 3);
    jlst_set_loop(&r.s, 0, r.c.now_ms);                          /* no loop: the view stays where it is */
    CHECK(r.s.first_page == 3);
}

static void test_loop_the_colours(void)
{
    struct rig r;
    loop_rig(&r, JLST_DRUM);
    CHECK(lcol(&r, 0) == JLST_COLOR_PAGE_ON && lcol(&r, 1) == JLST_COLOR_PAGE_ON && lcol(&r, 2) == JLST_COLOR_PAGE_LOOP && lcol(&r, 3) == JLST_COLOR_PAGE_LOOP);
    CHECK(JLST_COLOR_PAGE_ON == 21u && JLST_COLOR_PAGE_LOOP == 23u && JLST_COLOR_PAGE_PLAY == 48u);   /* GREEN, GREEN_THIRD, Launchpad 95's PURPLE */
    jlst_set_loop(&r.s, 0x0E, r.c.now_ms);                       /* 2..4; the view is 2, 3 */
    CHECK(lcol(&r, 0) == 0 && lcol(&r, 1) == JLST_COLOR_PAGE_ON && lcol(&r, 2) == JLST_COLOR_PAGE_ON && lcol(&r, 3) == JLST_COLOR_PAGE_LOOP);
    CHECK(colour(&r, 4, 2) == 0 && colour(&r, 7, 0) == 0);       /* the other rows of the quadrant: no pages there */
    jlst_set_clock(&r.s, 1, 0);                                  /* the playhead: the loop's first step is step 16 (page 2) */
    CHECK(lcol(&r, 1) == JLST_COLOR_PAGE_PLAY && lcol(&r, 2) == JLST_COLOR_PAGE_ON && lcol(&r, 3) == JLST_COLOR_PAGE_LOOP && lcol(&r, 0) == 0);
    jlst_set_clock(&r.s, 1, 16);
    CHECK(lcol(&r, 1) == JLST_COLOR_PAGE_ON && lcol(&r, 2) == JLST_COLOR_PAGE_PLAY);
    jlst_set_clock(&r.s, 1, 32);
    CHECK(lcol(&r, 3) == JLST_COLOR_PAGE_PLAY && lcol(&r, 2) == JLST_COLOR_PAGE_ON);   /* a page outside the view with the playhead: purple too */
    jlst_set_clock(&r.s, 1, 48);                                 /* the loop is 48 steps: wraps to page 2 */
    CHECK(lcol(&r, 1) == JLST_COLOR_PAGE_PLAY);
    jlst_set_clock(&r.s, 0, 0);                                  /* stopped: no purple */
    CHECK(lcol(&r, 1) == JLST_COLOR_PAGE_ON);
}

static void test_loop_the_playhead_goes_round_the_loop_not_the_pattern(void)
{
    struct rig r;
    loop_rig(&r, JLST_DRUM);
    feed(&r, 1, 4, 0);
    jlst_set_loop(&r.s, 0x04, r.c.now_ms);                       /* only page 3 (steps 32..47) */
    CHECK(r.s.first_page == 2);
    feed(&r, 2, 4, 0);
    feed(&r, 3, 4, 0);
    jlst_set_clock(&r.s, 1, 5);
    CHECK(colour(&r, 5, 7) == JLST_COLOR_PLAYHEAD);              /* step 32 + 5: the first row of the first page shown */
    CHECK(lcol(&r, 2) == JLST_COLOR_PAGE_PLAY);
    jlst_set_clock(&r.s, 1, 16 + 5);
    CHECK(colour(&r, 5, 7) == JLST_COLOR_PLAYHEAD);              /* the loop is 16 steps: round again */
    jlst_on_push(&r.s, r.n.track, 40, r.c.now_ms);               /* a pushed note at step 40, at tick 21: the phase is learnt inside the loop */
    jlst_set_clock(&r.s, 1, 21 + 3);
    CHECK(colour(&r, 3, 6) == JLST_COLOR_PLAYHEAD);              /* 40 + 3 = 43: the second row, step 11 */
    jlst_on_push(&r.s, r.n.track, 5, r.c.now_ms);                /* a note of a step outside the loop teaches nothing */
    jlst_set_clock(&r.s, 1, 21 + 4);
    CHECK(colour(&r, 4, 6) == JLST_COLOR_PLAYHEAD);              /* 44 */
}

static void test_loop_pads_exist_only_for_the_pages_known(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    feed(&r, 0, 2, 0);                                           /* a pattern of 2 pages */
    CHECK(lcol(&r, 2) == 0 && lcol(&r, 3) == 0 && lcol(&r, 1) == JLST_COLOR_PAGE_ON);
    CHECK(lp(&r, 3, 100, o) == 0 && r.s.first_page == 0 && r.s.loop_down == 0);   /* a pad that is not there: nothing, not even held */
    CHECK(lp(&r, 0, 100, o) == 0 && lp(&r, 1, 100, o) == 1 && r.s.loop_mask == 0 && o[0].vel == JLST_LOOP_NONE);   /* 1..2 of a pattern of 2: the whole */
    CHECK(press(&r, 4, 2, 100, o, 2) == 0 && press(&r, 7, 0, 100, o, 2) == 0 && colour(&r, 4, 2) == 0);   /* pads 4..15 never exist (the Digitone has 4 pages) */
    jlst_set_loop(&r.s, 0x0C, r.c.now_ms);                       /* bits past the pages are dropped */
    CHECK(r.s.loop_mask == 0);
}

static void test_loop_a_unit_that_cannot_loop_keeps_plain_page_pads(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    r.c.loop_ok = 0;                                             /* (the FM-1 until its sequencer has a loop range; a Digitone without PAGES) */
    CHECK(lp(&r, 1, 100, o) == 0 && lp(&r, 3, 100, o) == 0);     /* a pad held and a second: no act */
    CHECK(r.s.first_page == 3 && r.s.loop_mask == 0 && r.s.loop_down == 0);
    lp(&r, 3, 0, o);
    lp(&r, 3, 100, o);
    CHECK(lp(&r, 3, 100, o) == 0 && r.s.loop_mask == 0);         /* no double press either */
}

static void test_loop_the_act_names_the_scope_in_the_drum_mode(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    r.c.transport_playing = 1;                                   /* the track pads only select */
    CHECK(press(&r, 1, 1, 100, o, 2) == 1 && o[0].kind == JLAPP_ACT_SELECT && r.n.track == 9);   /* track 10 (the second row from the bottom, x 1) */
    press(&r, 1, 1, 0, o, 2);
    r.c.loop_per_track = 1;                                      /* a pattern in per-track mode: a loop for each track */
    lp(&r, 1, 100, o);
    CHECK(lp(&r, 2, 100, o) == 1 && o[0].kind == JLAPP_ACT_LOOP && o[0].track == 9 && o[0].op == 1 && o[0].note == 1 && o[0].vel == 2);
    lp(&r, 1, 0, o);
    lp(&r, 2, 0, o);
    CHECK(r.s.loop_mask == 0x06);
    press(&r, 0, 3, 100, o, 2);                                  /* another track: the loop shown is the old track's, the unit says the new one's at once */
    press(&r, 0, 3, 0, o, 2);
    CHECK(r.n.track == 0);
    jlst_set_loop(&r.s, 0x08, r.c.now_ms);
    CHECK(r.s.loop_mask == 0x08);
    r.c.loop_per_track = 0;                                      /* the whole pattern (the Digitone: always): op 0, still carrying the shown track */
    lp(&r, 0, 100, o);
    CHECK(lp(&r, 1, 100, o) == 1 && o[0].op == 0 && o[0].track == 0 && o[0].note == 0 && o[0].vel == 1);
}

static void test_loop_the_melodic_mode_has_the_same_selector(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_MELODIC);
    lp(&r, 0, 100, o);
    CHECK(lp(&r, 1, 100, o) == 1 && o[0].kind == JLAPP_ACT_LOOP && o[0].op == 0 && o[0].note == 0 && o[0].vel == 1 && r.s.loop_mask == 0x03);
}

static void test_loop_what_the_unit_reports_wins_after_a_moment(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    r.c.now_ms = 3000;
    lp(&r, 1, 100, o);
    lp(&r, 2, 100, o);
    CHECK(r.s.loop_mask == 0x06);
    jlst_set_loop(&r.s, 0, 3000 + JLST_LOOP_HOLD_MS - 1u);       /* a read of the old (no) loop right after the press: not taken */
    CHECK(r.s.loop_mask == 0x06);
    jlst_set_loop(&r.s, 0x0C, 3000 + JLST_LOOP_HOLD_MS);         /* later: the unit's word */
    CHECK(r.s.loop_mask == 0x0C);
    {
        struct jdl_page pg = page_of(r.n.track, 0, 4, 0);        /* a STEPS answer carries the mask; an old Digitone's carries none: 0 */
        pg.loop_mask = 0x05;
        jlst_on_page(&r.s, r.n.track, &pg, 5000);
        CHECK(r.s.loop_mask == 0x05);
        pg.loop_mask = 0;
        jlst_on_page(&r.s, r.n.track, &pg, 5100);
        CHECK(r.s.loop_mask == 0);                               /* mask 0: no loop shown */
        CHECK(lcol(&r, 0) == JLST_COLOR_PAGE_LOOP && lcol(&r, 1) == JLST_COLOR_PAGE_LOOP);   /* (the view is on pages 3, 4) */
    }
}

static void test_loop_release_forgets_the_pads_held(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    lp(&r, 1, 100, o);
    CHECK(r.s.loop_down == 2u);
    jlst_release(&r.s, o, 2);                                    /* the mode changed: nothing stays held, no double press carries over */
    CHECK(r.s.loop_down == 0);
    CHECK(lp(&r, 1, 100, o) == 0);
}

static void test_jlapp_loop_mask_of_other_acts(void)
{
    struct jlapp_act a;
    jlapp_act(&a, JLAPP_ACT_STEP, 0, 0);
    a.vel = 3;
    CHECK(jlapp_loop_mask(&a) == 0);                              /* only a LOOP act has a mask */
    jlapp_act(&a, JLAPP_ACT_LOOP, 0, 2);
    a.vel = 1;
    CHECK(jlapp_loop_mask(&a) == 0);                              /* lo past hi: none */
}

/* ---- a unit that needs whole repeats (the Digitone's page-set routine plays 48 of 64 steps wrongly): jlst_loop_valid, the refusal and its red flash ---- */

static void test_loop_valid_ranges_by_pattern_length(void)
{
    /* 16 steps: one page, the whole pattern */
    CHECK(jlst_loop_valid(16, 0, 0) == 1);
    /* 32 steps: a page alone (16 divides 32), both pages (the whole) */
    CHECK(jlst_loop_valid(32, 0, 0) == 1 && jlst_loop_valid(32, 1, 1) == 1 && jlst_loop_valid(32, 0, 1) == 1);
    /* 48 steps: single pages ok, two pages = 32 does not divide 48, all three = the whole */
    CHECK(jlst_loop_valid(48, 0, 0) == 1 && jlst_loop_valid(48, 2, 2) == 1);
    CHECK(jlst_loop_valid(48, 0, 1) == 0 && jlst_loop_valid(48, 1, 2) == 0 && jlst_loop_valid(48, 0, 2) == 1);
    /* 64 steps: 1 page ok, 2 pages ok, 3 pages = 48 refused (the measured quirk), 4 = the whole */
    CHECK(jlst_loop_valid(64, 0, 0) == 1 && jlst_loop_valid(64, 3, 3) == 1);
    CHECK(jlst_loop_valid(64, 0, 1) == 1 && jlst_loop_valid(64, 1, 2) == 1 && jlst_loop_valid(64, 2, 3) == 1);
    CHECK(jlst_loop_valid(64, 0, 2) == 0 && jlst_loop_valid(64, 1, 3) == 0 && jlst_loop_valid(64, 0, 3) == 1);
    /* 128 steps (8 pages): 1, 2, 4 pages ok; 3, 5, 6, 7 refused; 8 the whole */
    CHECK(jlst_loop_valid(128, 3, 3) == 1 && jlst_loop_valid(128, 2, 3) == 1 && jlst_loop_valid(128, 4, 7) == 1 && jlst_loop_valid(128, 1, 4) == 1);
    CHECK(jlst_loop_valid(128, 0, 2) == 0 && jlst_loop_valid(128, 0, 4) == 0 && jlst_loop_valid(128, 1, 6) == 0 && jlst_loop_valid(128, 0, 6) == 0 && jlst_loop_valid(128, 0, 7) == 1);
    /* a last page cut short: 40 steps = pages of 16, 16, 8: the cut page alone (8) divides 40; pages 2..3 = 24 does not; pages 1..2 = 32 does not; 1 page of 16 does not divide 40 */
    CHECK(jlst_loop_valid(40, 2, 2) == 1 && jlst_loop_valid(40, 1, 2) == 0 && jlst_loop_valid(40, 0, 1) == 0 && jlst_loop_valid(40, 0, 0) == 0 && jlst_loop_valid(40, 0, 2) == 1);
    /* 24 steps (16, 8): the cut page alone is 8, 3 repeats; the first page alone is 16, no */
    CHECK(jlst_loop_valid(24, 1, 1) == 1 && jlst_loop_valid(24, 0, 0) == 0);
    /* 20 steps (16, 4): page 2 alone is 4: 5 repeats */
    CHECK(jlst_loop_valid(20, 1, 1) == 1 && jlst_loop_valid(20, 0, 0) == 0);
    /* a length not known, or a page that does not exist */
    CHECK(jlst_loop_valid(0, 0, 0) == 0 && jlst_loop_valid(32, 2, 2) == 0);
}

static void test_loop_whole_flag_off_allows_everything(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    CHECK(r.c.loop_whole == 0);
    CHECK(lp(&r, 0, 100, o) == 0 && lp(&r, 2, 100, o) == 1 && o[0].note == 0 && o[0].vel == 2 && r.s.loop_mask == 0x07);   /* 48 of 64 steps: the unit's own loop copes */
    CHECK(lcol(&r, 0) != JLST_COLOR_TRACK_PLAYING && lcol(&r, 2) != JLST_COLOR_TRACK_PLAYING);
}

static void test_loop_whole_flag_on_refuses_a_range_that_does_not_divide(void)
{
    struct rig r;
    struct jlapp_act o[2];
    loop_rig(&r, JLST_DRUM);
    r.c.loop_whole = 1;
    /* pages 1-3 of 64 steps: refused, nothing asked, no loop, the two pads red for a moment, then back */
    CHECK(lp(&r, 0, 100, o) == 0 && lp(&r, 2, 100, o) == 0);
    CHECK(r.s.loop_mask == 0 && r.s.first_page == 0);
    CHECK(lcol(&r, 0) == JLST_COLOR_TRACK_PLAYING && lcol(&r, 2) == JLST_COLOR_TRACK_PLAYING && lcol(&r, 1) != JLST_COLOR_TRACK_PLAYING);
    r.c.now_ms += JLST_REFUSE_MS;
    CHECK(lcol(&r, 0) != JLST_COLOR_TRACK_PLAYING && lcol(&r, 2) != JLST_COLOR_TRACK_PLAYING);
    CHECK(lp(&r, 2, 0, o) == 0 && lp(&r, 0, 0, o) == 0 && r.s.loop_down == 0);
    /* pages 2-4 refused too; pages 3-4 and 1-2 go (32 of 64); the view goes to the first */
    r.c.now_ms += 1000;
    CHECK(lp(&r, 1, 100, o) == 0 && lp(&r, 3, 100, o) == 0 && r.s.loop_mask == 0);
    CHECK(lp(&r, 3, 0, o) == 0 && lp(&r, 1, 0, o) == 0);
    r.c.now_ms += 1000;
    CHECK(lp(&r, 2, 100, o) == 0 && lp(&r, 3, 100, o) == 1 && o[0].note == 2 && o[0].vel == 3 && r.s.loop_mask == 0x0C && r.s.first_page == 2);
    CHECK(lp(&r, 3, 0, o) == 0 && lp(&r, 2, 0, o) == 0);
    /* the whole pattern always goes (it clears the loop); a page alone by a double press goes */
    r.c.now_ms += 1000;
    CHECK(lp(&r, 0, 100, o) == 0 && lp(&r, 3, 100, o) == 1 && o[0].vel == JLST_LOOP_NONE && r.s.loop_mask == 0);
    CHECK(lp(&r, 3, 0, o) == 0 && lp(&r, 0, 0, o) == 0);
    r.c.now_ms += 1000;
    CHECK(lp(&r, 1, 100, o) == 0 && lp(&r, 1, 0, o) == 0 && lp(&r, 1, 100, o) == 1 && o[0].note == 1 && o[0].vel == 1 && r.s.loop_mask == 0x02);
    /* a single press (the view) is unchanged: inside the loop only */
    CHECK(lp(&r, 1, 0, o) == 0);
    r.c.now_ms += 1000;
    CHECK(lp(&r, 3, 100, o) == 0 && r.s.first_page == 1);
}

static void test_loop_whole_flag_on_a_three_page_pattern(void)
{
    struct rig r;
    struct jlapp_act o[2];
    rig_init(&r, JLST_DRUM);
    r.c.loop_ok = 1;
    r.c.loop_whole = 1;
    feed(&r, 0, 3, 0);                                            /* 48 steps */
    CHECK(lp(&r, 0, 100, o) == 0 && lp(&r, 1, 100, o) == 0 && r.s.loop_mask == 0);   /* pages 1-2 = 32 of 48: refused */
    CHECK(lcol(&r, 0) == JLST_COLOR_TRACK_PLAYING && lcol(&r, 1) == JLST_COLOR_TRACK_PLAYING);
}

int main(void)
{
    test_loop_valid_ranges_by_pattern_length();
    test_loop_whole_flag_off_allows_everything();
    test_loop_whole_flag_on_refuses_a_range_that_does_not_divide();
    test_loop_whole_flag_on_a_three_page_pattern();
    test_loop_hold_one_pad_and_press_a_second();
    test_loop_the_release_order_and_the_order_of_the_pair();
    test_loop_the_whole_pattern_is_no_loop();
    test_loop_the_same_pad_twice_within_250_ms_loops_that_page();
    test_loop_a_double_press_on_a_page_outside_the_loop_moves_the_loop_there();
    test_loop_a_single_press_moves_the_view_inside_the_loop_only();
    test_loop_the_colours();
    test_loop_the_playhead_goes_round_the_loop_not_the_pattern();
    test_loop_pads_exist_only_for_the_pages_known();
    test_loop_a_unit_that_cannot_loop_keeps_plain_page_pads();
    test_loop_the_act_names_the_scope_in_the_drum_mode();
    test_loop_the_melodic_mode_has_the_same_selector();
    test_loop_what_the_unit_reports_wins_after_a_moment();
    test_loop_release_forgets_the_pads_held();
    test_jlapp_loop_mask_of_other_acts();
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
    test_the_page_pads();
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
    printf("test_lpstep: %d checks, %d failed\n", checks, fails);
    return fails;
}
