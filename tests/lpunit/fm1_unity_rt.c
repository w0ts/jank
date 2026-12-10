/* SPDX-License-Identifier: GPL-3.0-only */
/* Jank's Launchpad core as the FM-1 builds it with the unit chosen at run time (the FM-1 drives itself OR a Digitone II, the User 2026-12-04): ONE translation unit, every
 * file #included in the FM-1's order (Optimist launchpad.c), its own scale list (tests/lpunit/) and the Digitone's, the switch and the Digitone side. tests/run.sh compiles it
 * freestanding with the FM-1's flags, -DJLAPP_UNIT_RT=1 -DJDL_STAGE9=1 -DJLPD2_DIAG=0 (LINK MODE: the Digitone's PLAY / STOP ask the FM-1, 2026-12-05): two files with a static of the same name fail jank's tests, not the FM-1's build. */
#include "jank_lpx.c"
#include "jank_lpnote.c"
#include "jank_lpscales.c"
#include "jank_lpmix.c"
#include "jank_lpstep.c"
#include "jank_lpclips.c"
#include "jank_lpapp.c"
#include "jank_lpsess.c"
#include "jank_lpsessapp.c"
#include "jank_lptrans.c"
#include "jank_lpscales_dn2.c"
#include "jank_lpswitch.c"
#include "jank_lpout.c"
#include "jank_dn2rpc.c"
#include "jank_dn2live.c"
#include "jank_dn2live9.c"
#include "jank_dn2menu.c"
#include "jank_lpdn2.c"
