// SPDX-License-Identifier: GPL-3.0-only
// jank usbusb (the "mini"): the printed cap for the XIAO ESP32-S3 riding on a 4-in-1 aluminium USB-C hub stick.
//
// The stack (the User, 2026-11-27): the hub's male USB-C (on a short stub at its front end) goes into the U adapter's
// female leg; the adapter turns 180 degrees; its male leg goes into the XIAO, so the XIAO lies back over the hub,
// component side DOWN (towards the hub). A charger in the hub's PD port powers everything; a Launchpad X and a
// Digitone II go into the hub's USB-A ports. Every hub port stays open.
//
// ONE printed part, no screw: the CAP. It comes down over the plugged-together stack and SNAPS onto the hub: its two
// side walls grab the hub's two long sides, a lip under each bottom edge, a ledge over each top edge (both follow the
// edge's radius). Every side port has a slot in the wall, open at the bottom and as wide as a cable's overmold. Inside:
// a rim round the XIAO (it does not press it: 0.2 clear, the USB joints carry no load from the cap), the front bay round
// the adapter (open below), a lead bay with a post to wind the FPC's 65 mm lead round, and the FPC itself stuck in a
// recess under the roof, along the hub, 5+ mm over its aluminium and past its far end (antenna = "fpc"), or an SMA
// bulkhead standing up through the roof (antenna = "rod"). To take it off: spread the walls at a port slot and lift.
//
// Frame: X along the hub from its body's front face (0, the stub's side) to its far end (hub_l, the USB 3.0 face); Y
// across, 0 on the hub's centre line; Z up from the hub's bottom face. side = +1: the +Y wall (the XIAO's RESET side).
// EVERY hub, adapter and antenna size is an ESTIMATE (unmeasured: MEASURE.md lists the caliper measurements).

include <usb_lib.scad>

/* [What to render] */
part = "assembly";   // [assembly, closed, exploded, cut_x, cut_y, cap, print, check_cap, check_plugs, near_lips, near_ledges]
antenna = "fpc";     // [fpc, rod]

/* [Hub: AliExpress 1005006955083287, colour "TYPE C PD 60W"] */
hub_l = 57.0;        // ESTIMATE: a 4-in-1 aluminium hub of this family listed at 56.7 x 24.7 x 10 mm (Newegg, via search)
hub_w = 25.0;        // ESTIMATE: same source
hub_t = 10.0;        // ESTIMATE: same source
hub_r = 2.0;         // ESTIMATE: the long edges' radius (extruded aluminium, typical)
stub = [5.0, 12.0, 6.5];   // ESTIMATE: the stub carrying the plug: length past the body, width (Y), height (Z)
stub_z = hub_t / 2;  // ESTIMATE: the plug's axis height (centred)
port_z = hub_t / 2;  // ESTIMATE: the side ports' axis height (centred)
pd = [-1, 9.0];      // ESTIMATE: the PD 60W USB-C input: side, its centre's X ("on the side near that end")
usb2 = [[1, 16.0], [1, 36.0]];   // ESTIMATE: the two USB 2.0-A: side, centre X ("on the side")

/* [U adapter: AliExpress 1005009174100984, colour "C-Type-c"] */
ad_pitch = 10.0;     // ESTIMATE: the two legs' axes apart (Delock 60737 U adapter's face photo: about 10.7)
ad_w = 13.5;         // ESTIMATE: the body across (Y)
ad_h = 18.5;         // ESTIMATE: the body's height (Z), centred between the legs (Delock: 21 x 15 x 14 for its metal one)
ad_d = 9.0;          // ESTIMATE: the body's depth behind its face (X)

/* [Cap] */
clr = 0.15;          // the hub's sides to the walls
play_z = 0.1;        // the hub between its lips and ledges
wall = 1.6;
roof = 1.4;
r_out = 2.0;
lip_t = 1.0;         // the lips under the hub: thickness
lip_d = 1.0;         // and how far they reach in (the snap's travel)
ledge_d = 1.5;       // the ledges over the hub's top edges: how far they reach in
ad_clr = 0.4;        // round the adapter
xiao_rim_clr = 0.3;  // the rim round the XIAO
xiao_roof_gap = 0.2; // the roof's pads to the XIAO's back (no load)
mold_clr = 0.5;      // a port's slot round a cable's overmold, each side
ant_standoff = 5.0;  // the FPC at least this far over the hub's aluminium
lead_bay = 10.0;     // between the XIAO and the FPC: the lead's post
post_d = 6.0;
fpc_clr = 0.3;
fpc_recess = 0.3;

fpc_mode = antenna == "fpc";
x_face = -stub[0];                     // the adapter's face (the plug home)
z_lo = stub_z;  z_hi = stub_z + ad_pitch;
ad_z0 = (z_lo + z_hi) / 2 - ad_h / 2;  ad_z1 = ad_z0 + ad_h;
xiao_x0 = x_face + usbc_over;  xiao_x1 = xiao_x0 + xiao_l;
z_cf = z_hi + usbc_h / 2;              // the XIAO's component face (down)
z_xb = z_cf + xiao_t;                  // its back (up)
fpc_x0 = xiao_x1 + lead_bay;
post_x = xiao_x1 + lead_bay / 2 + 0.5;
sma_x = fpc_x0 + 6;
z_ru = max(z_xb + xiao_roof_gap, ad_z1 + ad_clr, hub_t + ant_standoff + fpc[2] - fpc_recess, fpc_mode ? 0 : hub_t + sma_rear + 1.0);
z_top = z_ru + roof;
z_bot = -play_z - lip_t;
y_i = hub_w / 2 + clr;  y_o = y_i + wall;
x_i0 = x_face - ad_d - ad_clr;  x_o0 = x_i0 - wall;
x_i1 = fpc_mode ? max(fpc_x0 + fpc[0] + fpc_clr, hub_l + clr) : hub_l + clr;
x_o1 = x_i1 + wall;
z_end = hub_t + 0.2;                   // past the hub's far face, the cap stays over this (the USB 3.0 plug under it)
fpc_at = [fpc_x0, -fpc[1] / 2, z_ru + fpc_recess - fpc[2]];
shield_gap = z_cf - shield_h - hub_t;
ufl_gap = z_cf - ufl_mated - hub_t;

echo(str("jank usbusb cap (", antenna, "): outer ", x_o1 - x_o0, " x ", 2 * y_o, " x ", z_top - z_bot, " mm (length x width x height)",
         fpc_mode ? str("; the FPC ", fpc_at[2] - hub_t, " mm over the hub, ", fpc_x0 + fpc[0] - hub_l, " mm past its far end")
                  : str("; the SMA ", sma_x, " mm from the hub's front face, its body ", z_ru - sma_rear - hub_t, " mm over the hub"),
         "; the XIAO's shield ", shield_gap, " and its U.FL ", ufl_gap, " mm over the hub"));
if (shield_gap < 0.3 || ufl_gap < 0.3) echo("WARNING: the XIAO does not clear the hub: the adapter's pitch is too small for this hub");

// ---- the parts (ghosts) ----
module hub_shape(g = 0, gz = 0, x0 = 0, x1 = hub_l) {   // the hub's body: long edges rounded; g grows it a side, gz up and down
    hull() for (y = [-1, 1], z = [hub_r, hub_t - hub_r]) translate([x0, y * (hub_w / 2 - hub_r), z]) rotate([0, 90, 0])
        scale([(hub_r + gz) / (hub_r + g), 1, 1]) cylinder(r = hub_r + g, h = x1 - x0);
}
module side_port(s, x, w, h) translate([x - w / 2, s > 0 ? hub_w / 2 - 0.6 : -hub_w / 2 - 0.4, port_z - h / 2]) cube([w, 1.0, h]);
module hub_model() {
    color("#b9bcc2") difference() {
        hub_shape();
        side_port(pd[0], pd[1], usbc_w, usbc_h);
        for (p = usb2) side_port(p[0], p[1], usba_open[0], usba_open[1]);
        translate([hub_l - 0.6, -usba_open[0] / 2, port_z - usba_open[1] / 2]) cube([1, usba_open[0], usba_open[1]]);
    }
    color("#2a6cc4") translate([hub_l - 0.5, -usba_open[0] / 2 + 0.6, port_z - 0.6]) cube([0.3, usba_open[0] - 1.2, 1.2]);   // USB 3.0's blue tongue
    color("#222222") translate([0, 0, stub_z]) slot_x(-stub[0], 0.01, stub[1], stub[2], 1.5);
    color("silver") translate([0, 0, stub_z]) slot_x(-stub[0] - plugc[2], -stub[0] + 0.01, plugc[0], plugc[1], 1.2);
}
module adapter_model() {
    color("#202020") translate([0, 0, (ad_z0 + ad_z1) / 2]) slot_x(x_face - ad_d, x_face, ad_w, ad_h, 3);
    color("silver") translate([0, 0, z_hi]) slot_x(x_face - 0.01, x_face + plugc[2], plugc[0], plugc[1], 1.2);
}
module xiao_placed() translate([xiao_x0, usbc_y, z_cf + xiao_t]) rotate([180, 0, 0]) children();
lead_pts = concat(
    [[xiao_x0 + ufl[0] + 1.7, usbc_y - ufl[1], z_cf - 1.6], [xiao_x1 + 1.0, usbc_y - ufl[1] - 1, z_cf - 2.2]],
    [for (a = [100 : 40 : 620]) [post_x + 4.1 * cos(a), 4.1 * sin(a), hub_t + 2.0 + (a - 100) / 520 * 4.0]],
    [[fpc_x0 - 1.0, -fpc[1] / 2 + fpc_feed[1], z_ru - 1.5], [fpc_x0 + fpc_feed[0], -fpc[1] / 2 + fpc_feed[1], fpc_at[2] - 0.6]]);
function plen(p, i = 0) = i >= len(p) - 1 ? 0 : norm(p[i + 1] - p[i]) + plen(p, i + 1);
if (fpc_mode) echo(str("the lead's drawn path: ", round(plen(lead_pts)), " mm of ", lead_len));
module stack(lead = true) {
    hub_model();
    adapter_model();
    xiao_placed() xiao_model();
    if (fpc_mode) { translate(fpc_at) fpc_model(); if (lead) color("#333333") path(lead_pts, lead_d); }
    else translate([sma_x, 0, z_top]) sma_model(roof);
}
module stack_solid() {
    hub_shape();
    translate([0, 0, stub_z]) slot_x(-stub[0], 0.01, stub[1], stub[2], 1.5);
    translate([0, 0, (ad_z0 + ad_z1) / 2]) slot_x(x_face - ad_d, x_face + 0.01, ad_w, ad_h, 3);
    translate([0, 0, z_hi]) slot_x(x_face, x_face + plugc[2], plugc[0], plugc[1], 1.2);
    xiao_placed() xiao_solid();
    if (fpc_mode) translate(fpc_at - [0, 0, 0.01]) cube(fpc);
}
module plug_molds(len = 25) {   // the cables' overmolds, plugged in
    for (p = concat([[pd[0], pd[1], moldc]], [for (q = usb2) [q[0], q[1], molda]]))
        translate([p[1], 0, port_z]) rotate([0, 0, p[0] > 0 ? 90 : -90]) rotate([0, 0, 0]) translate([0, 0, 0])
            slot_x(hub_w / 2, hub_w / 2 + len, p[2][0], p[2][1], 1.5);
    translate([0, 0, port_z]) slot_x(hub_l, hub_l + len, molda[0], molda[1], 1.5);
}

// ---- the cap ----
module rail(y0, x0, x1, pts) {   // a profile (pts in (inward from the wall's inner face, z)) along X on both walls
    for (s = [-1, 1]) translate([x0, 0, 0]) rotate([90, 0, 90]) linear_extrude(x1 - x0)
        polygon([for (p = pts) [s * (y0 - p[0]), p[1]]]);
}
module slots() {   // each side port's slot: open at the bottom, an overmold wide
    for (p = concat([[pd[0], pd[1], moldc]], [for (q = usb2) [q[0], q[1], molda]]))
        translate([p[1] - p[2][0] / 2 - mold_clr, p[0] > 0 ? y_i - lip_d - 0.5 : -y_o - 1, z_bot - 1])
            cube([p[2][0] + 2 * mold_clr, wall + lip_d + 1.5, port_z + p[2][1] / 2 + mold_clr - z_bot + 1]);
}
module cap() {
    difference() {
        union() {
            difference() {
                rbox(x_o0, -y_o, z_bot, x_o1, y_o, z_top, r_out);
                translate([x_i0, -y_i, z_bot - 1]) cube([x_i1 - x_i0, 2 * y_i, z_ru - z_bot + 1]);
            }
            // the lips under the hub's bottom edges (a lead-in chamfer below), the ledges over its top edges (45 degrees
            // above: they print without support upside down)
            rail(y_i + 0.01, 0, hub_l, [[-0.01, z_bot], [lip_d - 0.5, z_bot], [lip_d, z_bot + 0.5], [lip_d, hub_r], [-0.01, hub_r]]);
            rail(y_i + 0.01, 0, hub_l, [[-0.01, hub_t - hub_r], [ledge_d, hub_t - hub_r], [ledge_d, hub_t + 0.8], [-0.01, hub_t + 0.8 + ledge_d + 0.01]]);
            // the rim round the XIAO (three sides), the pads over its back
            translate([0, 0, z_xb - 1.0]) difference() {
                rbox(xiao_x0, -xiao_w / 2 - xiao_rim_clr - 1.0, 0, xiao_x1 + xiao_rim_clr + 1.0, xiao_w / 2 + xiao_rim_clr + 1.0, z_ru - z_xb + 1.01, 1.5);
                rbox(xiao_x0 - 1, -xiao_w / 2 - xiao_rim_clr, -1, xiao_x1 + xiao_rim_clr, xiao_w / 2 + xiao_rim_clr, 30, xiao_r + xiao_rim_clr);
            }
            if (z_ru - z_xb - xiao_roof_gap > 0.2)
                for (x = [xiao_x0 + 4, xiao_x1 - 3], y = [-6.5, 6.5]) translate([x, y, z_xb + xiao_roof_gap]) cylinder(d = 2.5, h = z_ru - z_xb - xiao_roof_gap + 0.01);
            // the lead's post
            translate([post_x, 0, hub_t + 1.0]) cylinder(d = post_d, h = z_ru - hub_t - 1.0 + 0.01);
            // past the hub's far end: a floor under the antenna's room
            if (x_i1 > hub_l + clr + 1) translate([hub_l + clr, -y_i - 0.01, z_end]) cube([x_i1 - hub_l - clr + 0.01, 2 * y_i + 0.02, 1.0]);
        }
        hub_shape(clr, play_z, -0.5, hub_l + 0.5);
        slots();
        translate([hub_l + clr, -y_o - 1, z_bot - 1]) cube([x_o1 - hub_l + 1, 2 * y_o + 2, z_end - z_bot + 1]);   // the USB 3.0's end open
        if (fpc_mode) translate([fpc_x0 - fpc_clr, -fpc[1] / 2 - fpc_clr, z_ru - 0.01]) cube([fpc[0] + 2 * fpc_clr, fpc[1] + 2 * fpc_clr, fpc_recess + 0.01]);
        else translate([sma_x, 0, z_ru]) sma_hole(roof);
    }
}

module cut(axis, v) intersection() {
    children();
    if (axis == "x") translate([v, -60, -60]) cube([200, 120, 120]);
    else translate([-60, v, -60]) cube([200, 120, 120]);
}
module cut_view(axis, v) {
    color("#7aa7d6") cut(axis, v) cap();
    color("#b9bcc2") cut(axis, v) hub_shape();
    color("#202020") cut(axis, v) translate([0, 0, (ad_z0 + ad_z1) / 2]) slot_x(x_face - ad_d, x_face, ad_w, ad_h, 3);
    color("#555555") cut(axis, v) translate([0, 0, stub_z]) slot_x(-stub[0], 0.01, stub[1], stub[2], 1.5);
    color("#2f7d3f") cut(axis, v) xiao_placed() xiao_solid();
    if (fpc_mode) color("#c9a227") cut(axis, v) translate(fpc_at) cube(fpc);
}

if (part == "assembly") { stack(); color("#7aa7d6", 0.3) cap(); }
if (part == "closed") { stack(false); color("#7aa7d6") cap(); color("#555555", 0.6) plug_molds(); }
if (part == "exploded") { stack(); translate([0, 0, 30]) color("#7aa7d6") cap(); }
if (part == "cut_x") cut_view("x", 1.5);   // across, through the XIAO (at its USB-C) and both walls between their slots: the lips, the ledges
if (part == "cut_y") cut_view("y", 0);               // along the centre line: the stack, the adapter, the FPC
if (part == "cap") translate([0, 0, z_top]) rotate([180, 0, 0]) cap();   // print orientation: roof on the bed
if (part == "print") color("#7aa7d6") translate([0, 0, z_top]) rotate([180, 0, 0]) cap();
if (part == "check_cap") intersection() { cap(); stack_solid(); }
if (part == "check_plugs") intersection() { cap(); plug_molds(); }
if (part == "near_lips") intersection() { cap(); translate([0, 0, -0.2]) hub_shape(); }
if (part == "near_ledges") intersection() { cap(); translate([0, 0, 0.2]) hub_shape(); }
