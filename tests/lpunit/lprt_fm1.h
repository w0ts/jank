/* SPDX-License-Identifier: GPL-3.0-only */
/* tests/test_lpunit.c built with the unit chosen at run time (JLAPP_UNIT_RT 1): every jlapp it makes drives the FM-1's descriptor (jlunit_fm1, jank_lpscales.c here), and the
 * checks read the unit's settings under the names of the compile-time build (after the core's headers: the core itself never sees these) */
#undef JLN_TRACKS
#define JLN_TRACKS 15u                 /* (JLAPP_TRACK_ROWS, JLMX_BANKS: 2 either way) */
#define JLN_NO_TRACK(t) ((unsigned)(t) >= JLN_TRACKS)
#define JLAPP_CLIPS 1
#define JLAPP_UNDO 1
#define JLAPP_RECHOLD_UNIT 1
#define JLAPP_CHORD_MAX 4u
#define jlapp_init(a, scale) (jlapp_init)((a), &jlunit_fm1, (scale))
