/* SPDX-License-Identifier: GPL-3.0-only */
/* The unit's scale list as the Launchpad core names it (docs/launchpad.md, "Using the core on another unit": another unit puts its own file here): jank's is the Digitone II's,
 * jank_lpscales_dn2.h, under the core's names. JLS_COUNT, the JLS_ indexes below (a unit without one of them gives it JLS_COUNT) and the four functions. */
#ifndef JANK_LPSCALES_H
#define JANK_LPSCALES_H
#include "jank_lpscales_dn2.h"

#define JLS_COUNT JLS_DN2_COUNT

enum jls_index {
    JLS_CHROMATIC = JLS_DN2_CHROMATIC,
    JLS_MAJOR = JLS_DN2_MAJOR,
    JLS_MINOR = JLS_DN2_MINOR,
    JLS_MINOR_PENTATONIC = JLS_DN2_MINOR_PENTATONIC,
    JLS_MAJOR_PENTATONIC = JLS_DN2_MAJOR_PENTATONIC,
    JLS_MELODIC_MINOR = JLS_DN2_MELODIC_MINOR,
    JLS_HARMONIC_MINOR = JLS_DN2_HARMONIC_MINOR
};

static inline unsigned jls_count(void) { return jls_dn2_count(); }
static inline const struct jln_scale *jls_get(unsigned i) { return jls_dn2_get(i); }
static inline int jls_index_of(const struct jln_scale *s) { return jls_dn2_index_of(s); }
static inline unsigned jls_mask(unsigned i) { return jls_dn2_mask(i); }
#endif
