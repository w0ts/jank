#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The jank dac case: exports the two STLs (print orientation) into stl/, runs the collision checks (check_*: must be
# EMPTY) and the contact checks (near_*: must NOT be empty), checks that every STL is one closed, manifold solid
# (../check_stl.py), renders the PNGs into renders/. Needs OpenSCAD (2024+, --backend=manifold) and python3.
#   sh hardware/dac-case/make_stl.sh
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="$HERE/stl"
REN="$HERE/renders"
SCAD="$HERE/dac_case.scad"
OPENSCAD="${OPENSCAD:-openscad}"
command -v "$OPENSCAD" >/dev/null || { echo "openscad not found: install OpenSCAD, or set OPENSCAD=/path/to/openscad"; exit 2; }
"$OPENSCAD" --help 2>&1 | grep -q -- "--backend" || { echo "this OpenSCAD has no --backend: use a 2024+ build (manifold)"; exit 2; }
O() { nice -n 19 "$OPENSCAD" --backend=manifold "$@"; }
mkdir -p "$OUT" "$REN"
LOG="$(mktemp "$OUT/.log.XXXXXX")"
trap 'rm -f "${LOG:?}" "${OUT:?}"/.check.stl' EXIT
fail=0

exp() {   # part, stl name
    O -q -D "part=\"$1\"" -o "$OUT/$2.stl" "$SCAD" 2>"$LOG" || { cat "$LOG"; exit 1; }
    if grep -qi "warning" "$LOG"; then cat "$LOG"; fail=1; fi
}
chk() {   # part
    O -D "part=\"$1\"" -o "$OUT/.check.stl" "$SCAD" >"$LOG" 2>&1 || true
    if grep -qi "assert" "$LOG"; then cat "$LOG"; fail=1; return; fi
    empty=0; grep -q "top level object is empty" "$LOG" && empty=1
    case "$1" in check_*) want=1 ;; *) want=0 ;; esac
    if [ "$empty" = "$want" ]; then echo "$1 ok ($([ $empty = 1 ] && echo empty || echo contact))"
    else echo "$1 FAILED ($([ $empty = 1 ] && echo empty || echo not empty)): render part=\"$1\" to see where"; fail=1; fi
}

exp base_print dac_case_base
exp lid_print dac_case_lid
for c in check_base check_lid check_lidbase check_drop check_plugs check_wire near_ledges near_tabs near_jtabs; do chk "$c"; done
O -D 'part="base"' -o "$OUT/.check.stl" "$SCAD" 2>&1 | grep -o "jank dac case[^\"]*" || true

# renders: P = preview (the see-through lid), R = full render (the cuts keep each part's colour)
P() { O --colorscheme=Tomorrow "$@" >/dev/null 2>&1 || fail=1; }
R() { O --render --colorscheme=Tomorrow "$@" >/dev/null 2>&1 || fail=1; }
P --imgsize=1400,900 --camera=11,16,8,55,0,35,120 -D 'part="assembly"' -o "$REN/assembly.png" "$SCAD"
P --imgsize=1400,900 --camera=11,16,8,60,0,35,110 -D 'part="closed"' -o "$REN/closed_usb.png" "$SCAD"
P --imgsize=1400,900 --camera=11,16,8,60,0,215,110 -D 'part="closed"' -o "$REN/closed_jack.png" "$SCAD"
P --imgsize=1400,900 --camera=11,16,14,55,0,35,150 -D 'part="exploded"' -o "$REN/exploded.png" "$SCAD"
P --imgsize=1400,900 --camera=11,16,-2,200,0,35,110 -D 'part="closed"' -o "$REN/bottom.png" "$SCAD"
R --imgsize=1400,900 --camera=11,-16,8,50,0,30,175 -D 'part="print"' -o "$REN/print.png" "$SCAD"
P --imgsize=1400,900 --camera=11,6,8,90,0,0,60 --projection=ortho -D 'part="cut_x"' -o "$REN/cut_x.png" "$SCAD"
P --imgsize=1400,900 --camera=7,16,8,90,0,90,70 --projection=ortho -D 'part="cut_y"' -o "$REN/cut_y.png" "$SCAD"
P --imgsize=1400,900 --camera=11,31,8,90,0,0,60 --projection=ortho -D 'part="cut_j"' -o "$REN/cut_j.png" "$SCAD"
python3 "$HERE/../check_stl.py" "$OUT"/*.stl || fail=1
exit $fail
