#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The jank usb and jank usbusb cases: exports the STLs (print orientation) into stl/, runs the collision checks (check_*:
# must be EMPTY) and the contact checks (near_*: must NOT be empty: the part is held within 0.1..0.2 mm), checks that every
# STL is one closed, manifold solid (../check_stl.py), renders the PNGs into renders/. Both antennas (fpc, rod).
# Needs OpenSCAD (a 2024+ build with --backend=manifold) and python3. Renders run one at a time, at nice 19.
#   sh hardware/usb-cases/make_stl.sh
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="$HERE/stl"
REN="$HERE/renders"
OPENSCAD="${OPENSCAD:-openscad}"
command -v "$OPENSCAD" >/dev/null || { echo "openscad not found: install OpenSCAD, or set OPENSCAD=/path/to/openscad"; exit 2; }
"$OPENSCAD" --help 2>&1 | grep -q -- "--backend" || { echo "this OpenSCAD has no --backend: use a 2024+ build (manifold)"; exit 2; }
O() { nice -n 19 "$OPENSCAD" --backend=manifold "$@"; }
mkdir -p "$OUT" "$REN"
LOG="$(mktemp "$OUT/.log.XXXXXX")"
trap 'rm -f "${LOG:?}" "${OUT:?}"/.check.stl' EXIT
fail=0
USB="$HERE/jank_usb_case.scad"
USBUSB="$HERE/jank_usbusb_case.scad"

exp() {   # scad, stl name, part, antenna
    O -q -D "part=\"$3\"" -D "antenna=\"$4\"" -o "$OUT/$2.stl" "$1" 2>"$LOG" || { cat "$LOG"; exit 1; }
    if grep -qi "warning" "$LOG"; then cat "$LOG"; fail=1; fi
}
chk() {   # scad, antenna, part
    O -D "part=\"$3\"" -D "antenna=\"$2\"" -o "$OUT/.check.stl" "$1" >"$LOG" 2>&1 || true
    empty=0; grep -q "top level object is empty" "$LOG" && empty=1
    case "$3" in check_*) want=1 ;; *) want=0 ;; esac
    n="$(basename "$1" .scad) $2 $3"
    if [ "$empty" = "$want" ]; then echo "$n ok ($([ $empty = 1 ] && echo empty || echo contact))"
    else echo "$n FAILED ($([ $empty = 1 ] && echo empty || echo not empty)): render part=\"$3\" to see where"; fail=1; fi
}

for a in fpc rod; do
    s=""; [ "$a" = rod ] && s="_rod"
    exp "$USB" "jank_usb_base$s" base "$a"
    exp "$USB" "jank_usb_lid$s" lid "$a"
    exp "$USBUSB" "jank_usbusb_cap$s" cap "$a"
    for c in check_base check_lid check_lidbase check_plug near_rails near_pads near_stops; do chk "$USB" "$a" "$c"; done
    for c in check_cap check_plugs near_lips near_ledges; do chk "$USBUSB" "$a" "$c"; done
    O -D "part=\"check_base\"" -D "antenna=\"$a\"" -o "$OUT/.check.stl" "$USB" 2>&1 | grep -o "jank usb case[^\"]*" || true
    O -D "part=\"check_cap\"" -D "antenna=\"$a\"" -o "$OUT/.check.stl" "$USBUSB" 2>&1 | grep -o "jank usbusb cap[^\"]*\|WARNING[^\"]*" || true
done

# renders: P = preview (the ghosts and the see-through lid/cap), R = full render (the cuts keep each part's colour)
P() { O --colorscheme=Tomorrow "$@" >/dev/null 2>&1 || fail=1; }
R() { O --render --colorscheme=Tomorrow "$@" >/dev/null 2>&1 || fail=1; }
P --imgsize=1400,900 --camera=30,9,3,55,0,320,115 -D 'part="assembly"' -o "$REN/usb_assembly.png" "$USB"
P --imgsize=1400,900 --camera=20,9,3,60,0,245,100 -D 'part="closed"' -o "$REN/usb_closed.png" "$USB"
P --imgsize=1400,900 --camera=30,9,11,55,0,320,150 -D 'part="exploded"' -o "$REN/usb_exploded.png" "$USB"
R --imgsize=1400,900 --camera=30,23,3,50,0,330,135 -D 'part="print"' -o "$REN/usb_print.png" "$USB"
R --imgsize=1200,800 --camera=12,9,3,70,0,295,45 -D 'part="cut_x"' -o "$REN/usb_cut_x.png" "$USB"
R --imgsize=1400,700 --camera=24,3,3.5,90,0,0,72 --projection=ortho -D 'part="cut_y"' -o "$REN/usb_cut_y.png" "$USB"
P --imgsize=1400,900 --camera=16,9,10,55,0,320,110 -D 'part="closed"' -D 'antenna="rod"' -o "$REN/usb_rod_closed.png" "$USB"
P --imgsize=1400,900 --camera=30,0,8,60,0,330,170 -D 'part="assembly"' -o "$REN/usbusb_assembly.png" "$USBUSB"
P --imgsize=1400,900 --camera=30,0,8,60,0,150,190 -D 'part="assembly"' -o "$REN/usbusb_assembly_back.png" "$USBUSB"
P --imgsize=1400,900 --camera=30,0,8,60,0,330,190 -D 'part="closed"' -o "$REN/usbusb_closed.png" "$USBUSB"
P --imgsize=1400,900 --camera=30,0,18,60,0,330,215 -D 'part="exploded"' -o "$REN/usbusb_exploded.png" "$USBUSB"
R --imgsize=1400,900 --camera=25,0,5,50,0,330,175 -D 'part="print"' -o "$REN/usbusb_print.png" "$USBUSB"
R --imgsize=1200,900 --camera=1.5,0,9,80,0,290,70 -D 'part="cut_x"' -o "$REN/usbusb_cut_x.png" "$USBUSB"
R --imgsize=1600,800 --camera=25,0,8,78,0,340,120 -D 'part="cut_y"' -o "$REN/usbusb_cut_y.png" "$USBUSB"
P --imgsize=1400,900 --camera=25,0,10,60,0,330,190 -D 'part="closed"' -D 'antenna="rod"' -o "$REN/usbusb_rod_closed.png" "$USBUSB"
python3 "$HERE/../check_stl.py" "$OUT"/*.stl || fail=1
exit $fail
