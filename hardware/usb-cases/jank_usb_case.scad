// SPDX-License-Identifier: GPL-3.0-only
// jank usb (the "nano"): the printed case for a bare Seeed XIAO ESP32-S3 and its antenna.
//
// A stick: the XIAO lies component side UP at the USB end, its USB-C through the end face; past its far edge the
// antenna: Seeed's FPC lying flat in a recess in the floor (antenna = "fpc", the default), or the SMA bulkhead of the
// rod antenna standing up through the lid (antenna = "rod"). The FPC's 65 mm lead is folded in a flat space over the
// XIAO's shield, round an island that hangs from the lid (a loop, no kink).
//
// Two printed parts, no screw: the BASE (a tray: the XIAO stands 0.05 over two rails along its long edges, two stops
// at its far edge, the receptacle's overhang rests over the end wall) and the LID (the roof: two pads press the board's
// edges, two tubes lead a pin to RESET and BOOT, two holes over the LEDs). They meet at the board's top face with a
// half lap (the base's inner half rises, the lid's outer half comes down) and four snap ridges; a notch at the far end
// lets a fingernail open it.
//
// Frame = the XIAO frame of usb_lib.scad: X from the board's USB edge, Y from its RESET side, Z from its back face.
// Every size marked ESTIMATE in usb_lib.scad is unmeasured (MEASURE.md).

include <usb_lib.scad>

/* [What to render] */
part = "assembly";   // [assembly, closed, exploded, cut_x, cut_y, base, lid, print, check_base, check_lid, check_lidbase, check_plug, near_rails, near_pads, near_stops]
antenna = "fpc";     // [fpc, rod]

/* [Case] */
clr = 0.15;          // the XIAO in its cavity, each side
wall = 1.4;
floor_t = 1.0;
roof = 1.2;
r_out = 2.0;
gap_under = 0.4;     // air under the XIAO's back: the rails' height
rail_play = 0.05;    // the XIAO over its rails, and under the lid's pads
lead_h = 2.4;        // over the shield: the folded lead (two layers of 1.13 coax where the loop crosses itself)
usb_proud = 0.1;     // the USB-C's mouth this far proud of the end face (a plug's overmold stays outside)
usb_hole_clr = 0.3;  // round the receptacle in the end face
ant_gap = 4.0;       // the XIAO's far edge to the FPC's feed end: the lead comes down here
fpc_clr = 0.3;
fpc_pocket = 0.3;    // the FPC lies in a recess this deep in the floor
rod_zone = 16.0;     // rod: the room past the XIAO for the SMA bulkhead (and the pigtail's fold)
lap_h = 2.0;  lap_play = 0.1;  bump_h = 0.25;  bump_len = 10;
pin_d = 1.4;  tube_d = 2.6;   // the pin holes (a paperclip is 1.0) and their tubes
led_d = 1.4;

fpc_mode = antenna == "fpc";
z_floor = -gap_under;
z_bot = z_floor - floor_t;
z_seam = xiao_t;
z_ru = max(xiao_t + shield_h + 0.2 + lead_h, xiao_t + usbc_h + 0.3, fpc_mode ? 0 : z_floor + sma_rear + 0.5);
z_top = z_ru + roof;
x_o0 = -usbc_over + usb_proud;
x_i0 = -clr;
x_fpc0 = xiao_l + ant_gap;
x_i1 = fpc_mode ? x_fpc0 + fpc[0] + fpc_clr : xiao_l + rod_zone;
x_o1 = x_i1 + wall;
y_i0 = -clr;  y_i1 = xiao_w + clr;
y_o0 = y_i0 - wall;  y_o1 = y_i1 + wall;
lap_t = wall / 2;
z_tube = xiao_t + usbc_h + 0.25;      // the tubes stop over the USB-C's top
sma_at = [xiao_l + rod_zone / 2 + 1, usbc_y];
fpc_at = [x_fpc0, usbc_y - fpc[1] / 2, z_floor - fpc_pocket];

echo(str("jank usb case (", antenna, "): outer ", x_o1 - x_o0, " x ", y_o1 - y_o0, " x ", z_top - z_bot,
         " mm; the USB-C ", usb_proud, " proud"));

module outer(z0, z1, inset = 0) rbox(x_o0 + inset, y_o0 + inset, z0, x_o1 - inset, y_o1 - inset, z1, r_out - inset);
module cavity(z0, z1) rbox(x_i0, y_i0, z0, x_i1, y_i1, z1, 0.5);

// ---- the snap ridges: on the base's lap (outer face), the grooves in the lid's skirt ----
bump_x = [x_o0 + (x_o1 - x_o0) * 0.25, x_o0 + (x_o1 - x_o0) * 0.75];
module bump(g = 0) {   // local: x along the wall, y outward from the lap's face, z up from the seam
    hull() {
        translate([-bump_len / 2 - g, -0.01, lap_h / 2 - 0.45 - g]) cube([bump_len + 2 * g, 0.01, 0.9 + 2 * g]);
        translate([-bump_len / 2 + 0.5 - g, bump_h + g - 0.01, lap_h / 2 - 0.1 - g]) cube([bump_len - 1 + 2 * g, 0.01, 0.2 + 2 * g]);
    }
}
module bumps(g = 0) for (x = bump_x) {
    translate([x, y_o0 + lap_t, z_seam]) mirror([0, 1, 0]) bump(g);
    translate([x, y_o1 - lap_t, z_seam]) bump(g);
}

// ---- the base ----
module base() {
    difference() {
        union() {
            outer(z_bot, z_seam);
            difference() { outer(z_seam - 0.01, z_seam + lap_h, lap_t); cavity(z_seam - 1, z_seam + lap_h + 1); }
            bumps();
        }
        cavity(z_floor, z_seam + lap_h + 1);
        if (fpc_mode) translate([x_fpc0 - fpc_clr, y_i0, z_floor - fpc_pocket]) cube([x_i1 - x_fpc0 + fpc_clr, y_i1 - y_i0, 1]);
        // under the receptacle: no lap, the end wall 0.1 under it
        translate([x_o0 - 1, usbc_y - usbc_w / 2 - usb_hole_clr, z_seam - 0.1]) cube([x_i0 - x_o0 + 1.5, usbc_w + 2 * usb_hole_clr, lap_h + 1]);
        // the fingernail notch, far end, under the seam
        translate([x_o1 - 0.6, usbc_y - 4, z_seam - 1.0]) cube([1, 8, 1.01]);
    }
    // the rails under the board's long edges, the stops at its far edge
    for (y = [[y_i0 - 0.01, 1.0], [xiao_w - 1.0, y_i1 + 0.01]])
        translate([1.0, y[0], z_floor - 0.01]) cube([19.0, y[1] - y[0], gap_under - rail_play + 0.01]);
    for (y = [[y_i0 - 0.01, 2.0], [14.0, y_i1 + 0.01]])
        translate([xiao_l + clr, y[0], z_floor - 0.01]) cube([1.2, y[1] - y[0], z_seam + 1.0 - z_floor + 0.01]);
}

// ---- the lid ----
holes = [btn_r, btn_b, led_chg, led_usr];
module lid() {
    difference() {
        union() {
            difference() {
                outer(z_seam, z_top);
                cavity(z_seam - 1, z_ru);
                outer(z_seam - 1, z_seam + lap_h + lap_play, lap_t - lap_play);   // the room for the base's lap
                bumps(0.1);
            }
            // the pads on the board's long edges (outside the shield)
            for (y = [[y_i0 + 0.1, 1.1], [xiao_w - 1.1, y_i1 - 0.1]])
                translate([7.0, y[0], xiao_t + rail_play]) cube([9.0, y[1] - y[0], z_ru - xiao_t - rail_play + 0.01]);
            // the pin and LED tubes, one block a side
            for (s = [[btn_r, led_chg], [btn_b, led_usr]]) hull() for (p = s)
                translate([p[0], p[1], z_tube]) cylinder(d = tube_d, h = z_ru - z_tube + 0.01);
            // the island the lead loops round
            rbox(8.5, usbc_y - 3.5, xiao_t + shield_h + 0.3, 15.0, usbc_y + 3.5, z_ru + 0.01, 2.5);
            // the FPC's hold-down ribs (across it, 0.2 over it)
            if (fpc_mode) for (x = [x_fpc0 + 8, x_fpc0 + fpc[0] - 4])
                translate([x, y_i0 + 0.1, fpc_at[2] + fpc[2] + 0.2]) cube([1.2, y_i1 - y_i0 - 0.2, z_ru - fpc_at[2] - fpc[2] - 0.2 + 0.01]);
        }
        // the USB-C's hole, open down to the seam
        translate([0, usbc_y, xiao_t + usbc_h / 2]) slot_x(x_o0 - 1, x_i0 + 1, usbc_w + 2 * usb_hole_clr, usbc_h + 2 * usb_hole_clr, usbc_h / 2 + usb_hole_clr);
        translate([x_o0 - 1, usbc_y - usbc_w / 2 - usb_hole_clr, z_seam - 1]) cube([x_i0 - x_o0 + 2, usbc_w + 2 * usb_hole_clr, usbc_h / 2 + 1 + xiao_t - z_seam]);
        for (p = holes) translate([p[0], p[1], z_tube - 1]) cylinder(d = p[0] > 3 ? led_d : pin_d, h = z_top - z_tube + 2, $fn = 24);
        if (!fpc_mode) translate([sma_at[0], sma_at[1], z_ru]) sma_hole(roof);
    }
}

// ---- what goes in ----
lead_pts = [[ufl[0] + 1.6, ufl[1], xiao_t + 1.6], [18.0, 3.0, z_ru - 1.9], [16.4, 3.9, z_ru - 1.8], [16.4, 13.9, z_ru - 1.8],
            [7.2, 13.9, z_ru - 1.8], [7.2, 3.9, z_ru - 1.8], [16.0, 3.9, z_ru - 0.6], [19.8, 3.9, z_ru - 0.6],
            [x_fpc0 - 1.5, fpc_at[1] + fpc_feed[1], fpc_at[2] + 1.5], [x_fpc0 + fpc_feed[0], fpc_at[1] + fpc_feed[1], fpc_at[2] + fpc[2] + 0.6]];
function plen(p, i = 0) = i >= len(p) - 1 ? 0 : norm(p[i + 1] - p[i]) + plen(p, i + 1);
if (fpc_mode) echo(str("the lead's drawn path: ", round(plen(lead_pts)), " mm of ", lead_len, " (the rest: a second turn round the island)"));
module contents(lead = true) {
    xiao_model();
    if (fpc_mode) { translate(fpc_at) fpc_model(); if (lead) color("#444444") path(lead_pts, lead_d); }
    else translate([sma_at[0], sma_at[1], z_top]) sma_model(roof);
}
module contents_solid() {
    xiao_solid();
    if (fpc_mode) translate(fpc_at + [0, 0, 0.01]) cube(fpc);
}
module plug_mold() translate([0, usbc_y, xiao_t + usbc_h / 2]) slot_x(-usbc_over - 30, -usbc_over, moldc[0], moldc[1], 1.5);

module cut(axis, v) intersection() {
    children();
    if (axis == "x") translate([v, -50, -50]) cube([200, 100, 100]);
    else translate([-50, v, -50]) cube([200, 100, 100]);
}

if (part == "assembly") { base_c(); contents(); color("#7aa7d6", 0.35) lid(); }
if (part == "closed") { base_c(); lid_c(); contents(false); plug_view(); }
if (part == "exploded") { base_c(); translate([0, 0, 8]) contents(); translate([0, 0, 24]) lid_c(); }
module cut_view(axis, v) {   // each part cut on its own, so the cut faces keep the part's colour
    color("#e8e3d8") cut(axis, v) base();
    color("#7aa7d6") cut(axis, v) lid();
    color("#2f7d3f") cut(axis, v) xiao_solid();
    if (fpc_mode) {
        color("#c9a227") cut(axis, v) translate(fpc_at) cube(fpc);
        color("#333333") cut(axis, v) path(lead_pts, lead_d);
    }
}
if (part == "cut_x") cut_view("x", 11.5);       // across: the rails, the pads, the lap and its ridge, the island
if (part == "cut_y") cut_view("y", btn_r[1]);   // along RESET's line: the USB-C in its hole, the pin tube, the FPC
if (part == "base") translate([0, 0, -z_bot]) base();
if (part == "lid") translate([0, 0, z_top]) rotate([180, 0, 0]) lid();   // print orientation: the roof on the bed
if (part == "print") { translate([0, 0, -z_bot]) base_c(); translate([0, 2 * (y_o1 - y_o0) + 4, z_top]) rotate([180, 0, 0]) lid_c(); }
if (part == "check_base") intersection() { base(); contents_solid(); }
if (part == "check_lid") intersection() { lid(); contents_solid(); }
if (part == "check_lidbase") intersection() { lid(); base(); }
if (part == "check_plug") intersection() { union() { base(); lid(); } plug_mold(); }
if (part == "near_rails") intersection() { base(); translate([0, 0, -0.1]) rbox(0, 0, 0, xiao_l, xiao_w, xiao_t, xiao_r); }
if (part == "near_pads") intersection() { lid(); translate([0, 0, 0.1]) rbox(0, 0, 0, xiao_l, xiao_w, xiao_t, xiao_r); }
if (part == "near_stops") intersection() { base(); translate([0.2, 0, 0]) rbox(0, 0, 0, xiao_l, xiao_w, xiao_t, xiao_r); }

module base_c() color("#e8e3d8") base();
module lid_c() color("#7aa7d6") lid();
module plug_view() color("#555555", 0.5) translate([-14, 0, 0]) plug_mold();   // a cable, pulled back 14 mm
