/* SPDX-License-Identifier: GPL-3.0-only */
/* jank's single-unit Launchpad tests (test_lpapp.c, test_lpsess.c, test_lptrans.c) built with the unit chosen at run time (JLAPP_UNIT_RT 1, jank_lpunit.h): tests/run.sh
 * -includes this, and every jlapp they make drives the Digitone II's descriptor (jlunit_dn2). The checks are the same as jank's own build's: the run-time core must do
 * exactly what the compile-time one does for that unit. */
#include "jank_lpapp.h"
#include "jank_lpscales_dn2.h"
#define jlapp_init(a, scale) (jlapp_init)((a), &jlunit_dn2, (scale))
#define JLAPP_UNDO 0                   /* (the checks of the configuration: the Digitone's, jlunit_dn2.undo) */
