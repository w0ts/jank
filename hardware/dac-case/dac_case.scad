// SPDX-License-Identifier: GPL-3.0-only
// jank dac case: the ESP32-S3-N16R8 MINI and the Adafruit TLV320DAC3100 breakout (6309), stacked back to back
// (docs/dn2-dac.md, "The back-to-back stack"), in a two-part snap case. Headphones only: the USB-C to the Digitone II
// (which also powers the stack, through a powered hub), the 3.5 mm jack, a thin floor under the LEDs. No other opening.
//
// Frame (the stack seen from above, the DAC face up): X across, Y along from the N16R8's USB-C edge (Y = 0) to the jack
// end, Z up from the floor's inside face (Z = 0). X = 0 is the N16R8's edge on the DAC's MIC/BIAS side.
// Every size is tagged: MEASURED (caliper, the User), REAL (a datasheet or Adafruit's board file), SCALED (read off the
// maker's drawing of the N16R8), ESTIMATE (a guess: README.md lists what to measure).
//
// Parts: base (floor, the USB-C end, both long walls, the ledges the DAC sits on), lid (top, the jack-end wall with the
// jack's slot, four snap tabs that also press the DAC down). The stack drops into the base from above.

part = "assembly";   // [assembly, closed, exploded, cut_x, cut_y, cut_j, base, lid, base_print, lid_print, print, check_base, check_lid, check_lidbase, check_drop, check_plugs, check_wire, near_ledges, near_tabs, near_jtabs]

$fn = 64;
e = 0.01;
clr = 0.2;               // clearance round the boards and between the two parts

// ---- the N16R8 (face down in the stack)
n_w = 22.44;             // MEASURED (2026-12-11)
n_len = 32.55;           // MEASURED end to end. The drawing says 31.96, so 32.55 may include the USB-C's lip: the case
                         // allows both (the board up to 32.55 long AND a lip of usb_lip in front of Y = 0)
usb_lip = 0.59;          // SCALED: 32.55 - 31.96, the USB-C's mouth in front of the board's edge
n_t = 1.6;               // ESTIMATE: board thickness
n_under = 3.26;          // ESTIMATE: the tallest part on its component face = the USB-C receptacle (pin stubs trimmed <= 2.5)
usbc = [8.94, 3.26, 7.35];   // ESTIMATE: receptacle width, height, length (as usb_lib.scad)
row0 = 1.02;             // SCALED: the VIN row's centre from the USB-C edge (rows every 2.54)
col_vin = 1.04;          // SCALED: the VIN column's centre from the board's VIN-side edge
led_zone = [5, 19, 4, 18];   // SCALED + margin: the RGB and power LEDs lie in x 5..19 (from the VIN-side edge,
                             // component side), y 4..18 (from the USB-C edge)

// ---- the DAC (face up). Its own frame (Adafruit's board file): x along its 10-pin edge from the VIN end, y across.
d_l = 31.9;  d_w = 25.7;     // MEASURED (2026-12-11)
f_l = 31.75; f_w = 25.4;     // REAL: the outline in Adafruit's file (the measured extra is split over both edges)
d_t = 1.6;               // ESTIMATE: board thickness (Adafruit's usual)
jp3 = [1.905, 2.54];     // REAL: JP3 pin 1 (VIN)
jp_pitch = 20.32;        // REAL: JP3 to JP1
jack_x = [19.63, 31.54, 33.53];  // REAL (footprint silk): body start, body end = barrel start, barrel mouth
jack_y = [13.67, 19.98];         // REAL: body sides
jack_d = 5.04;           // REAL (silk): the barrel's diameter
jack_h = 5.0;            // ESTIMATE: body height over the DAC
jack_ax = 2.5;           // ESTIMATE: barrel axis over the DAC
ph_x = [23.63, 31.13];   // REAL: the PH2.0 socket (X1), along
ph_y = [5.02, 13.02];    // REAL: across
ph_h = 5.0;              // ESTIMATE: its height (the socket is fitted; its plug stays out)
low_h = 2.5;             // ESTIMATE: everything else on the DAC's face: chips, the pin stubs once trimmed
gap = 2.5;               // the User, 2026-12-11: the header's plastic spacer stays between the boards (nominal 2.5)

// ---- cables
mold = [15.0, 9.0];      // the User, 2026-12-11: room for big overmolds (12.5 x 7.0 was too tight: the plug did not seat, jank_dac1 dropped off USB)
mold_clr = 0.3;
handle_r = 5.0;          // the User, 2026-12-11: a headphone plug's body up to 10 mm across goes fully in (check_plugs)
recess_r = handle_r + 0.2;   // the recess in the jack face that the plug's body goes into: round below, open through
                             // the lid's top edge (a U), as the case stays as tall as it was (the User)

// ---- case
floor_t = 1.6;
led_t = 0.6;             // the floor under the LEDs: 3 layers of 0.2 in grey lets the light through
wall = 1.6;
wall_j = 1.4;            // the lid's jack-end wall's inner part, over the barrel (its slot open at the foot); the jack-end tabs' width
r_out = 2.0;
lid_t = 1.6;
tab_t = 1.0;  tab_w = 7.0;
bump = 0.5;              // the snap bump; 0.3 of it is interference (clr = 0.2 is free)
groove = 0.6;
press = 0.05;            // the tabs' feet over the DAC's face (they hold it down)
// The SCL wire (the User, 2026-12-11): it leaves the N16R8's component face beside the USB-C, on its X+ side, and goes
// round the board's USB-C edge up to the DAC. 1.2 .. 1.6 mm thick. Its channel is cut into the USB-C end wall's inside,
// from the receptacle's X+ side (the User, 2026-12-11: "should extend till the usb socket") to the X+ wall; that wall is
// thicker by the channel's depth. The channel meets the cable's opening there: a plug's overmold reaches over the wire.
wire_d = 1.6 + 0.2;      // the User: 1.2 .. 1.6 mm (ESTIMATE until measured) + clearance
wall_u = wall + wire_d;  // the USB-C end wall
tabs_xm = [[1.5, 8.5], [21.5, 28.5]];     // tab spans (Y) on the X- wall
tabs_xp = [[14.5, 21.5], [23.0, 29.5]];   // on the X+ wall
// The jack-end tabs (the User, 2026-12-11: the lid's jack end moved, not locked): one at each corner of the lid's jack-end
// wall, down into the pocket beside the N16R8's end (between the ledges' end and the base's end wall), a bump into a
// groove of the base's long wall. Long and with a small bump: they bend little (0.2 of interference over 6.5 mm)
jtab_z0 = 1.0;           // their foot, over the floor
jbump = 0.4;             // 0.2 of it is interference
jt_in = 0.6;             // the User, 2026-12-11: wider tabs. They reach this far into the base's end wall (a notch there
                         // takes them), as the DAC's edge above stops them growing inwards

// ---- derived: the DAC in the case frame (rotated 90 degrees: its x runs along +Y, its y along -X)
jp3_X = n_w - col_vin;
function dX(yd) = jp3_X + jp3[1] - yd;
function dY(xd) = row0 + xd - jp3[0];
el = (d_l - f_l) / 2;  ew = (d_w - f_w) / 2;
X0 = dX(f_w + ew);  X1 = dX(-ew);
Y0 = dY(-el);       Y1 = dY(f_l + el);
jack_X = dX((jack_y[0] + jack_y[1]) / 2);
mouth_Y = dY(jack_x[2]);

z_ax = mold[1] / 2 + mold_clr + 0.2;     // the USB-C's axis: the overmold's opening keeps 0.2 of sill
z_nb = z_ax + usbc[1] / 2;               // the N16R8's component face (down)
z_nt = z_nb + n_t;
z_db = z_nt + gap;
z_dt = z_db + d_t;
z_jax = z_dt + jack_ax;
z_lid = z_dt + max(jack_h, ph_h, low_h) + 0.4;
z_top = z_lid + lid_t;
z_bot = -floor_t;
z_fw = z_nt + 0.1;                       // the base's jack-end wall stops here; the lid's wall comes down to it

cx0 = X0 - clr;  cx1 = X1 + clr;
ox0 = cx0 - wall; ox1 = cx1 + wall;
cy0 = min(Y0, -usb_lip) - clr;  oy0 = cy0 - wall_u;
wire_x0 = n_w / 2 + usbc[0] / 2;                    // the wire channel: X wire_x0 .. cx1, Y cy0 - wire_d .. cy0
fy_in = n_len + clr;  fy_out = fy_in + wall;   // the base's lower jack end (the N16R8 reaches further than the DAC)
jy0 = Y1 + clr;  jy1 = jy0 + wall_j;           // the lid's jack-end wall: its inner part, over the barrel
jt1 = fy_in + jt_in;     // the jack-end tabs: Y jy0 .. jt1
ly1 = fy_out;    // the lid's jack face, flush with the base's (the User, 2026-12-11: "the top lid and bottom are not the same length")
by1 = jy0 - clr;                               // where the base's long walls end, above z_fw
ledge_in = 0.35;                               // the ledges keep this off the N16R8's edges
bump_z = z_dt + press + 0.3;
jbump_z = jtab_z0 + 0.6;

assert(mouth_Y >= jy1 && mouth_Y < ly1, "the jack's mouth lies between the inner part and the face (in the recess)");
assert(z_jax - recess_r >= z_fw + clr + 0.6, "the recess keeps 0.6 of the jack wall under it");
assert(z_fw + clr > z_nt, "the lid's wall must clear the N16R8");
assert(z_jax - handle_r > z_fw, "a plug body of 2 x handle_r must pass over the base's step");
assert(jy0 - clr >= by1 && jt1 + clr <= fy_out - 0.8, "the jack-end tabs fit between the ledges' end and the end wall's last 0.8");
assert(cx0 + clr + tab_t + 0.5 <= 0 && cx1 - clr - tab_t - 0.5 >= n_w, "the jack-end tabs keep 0.5 off the N16R8");

echo(str("jank dac case: outer ", ox1 - ox0, " x ", fy_out - oy0, " (top ", ly1 - oy0, ") x ", z_top - z_bot,
         " mm; DAC X ", X0, "..", X1, " Y ", Y0, "..", Y1, "; jack axis X ", jack_X, " Z ", z_jax,
         " (", z_jax - z_bot, " over the bottom), mouth ", ly1 - mouth_Y, " inside the face; USB-C axis X ", n_w / 2, " Z ", z_ax,
         " (", z_ax - z_bot, " over the bottom)"));

// ---- helpers
module box(x0, x1, y0, y1, z0, z1) { translate([x0, y0, z0]) cube([x1 - x0, y1 - y0, z1 - z0]); }
module rbox(x0, x1, y0, y1, z0, z1, r) {
    translate([0, 0, z0]) linear_extrude(z1 - z0)
        translate([x0 + r, y0 + r]) offset(r) square([x1 - x0 - 2 * r, y1 - y0 - 2 * r]);
}
module rslot(cx, cz, w, h, r, y0, y1) {   // a rounded rectangle in the XZ plane, through Y y0..y1
    translate([cx, y1, cz]) rotate([90, 0, 0]) linear_extrude(y1 - y0)
        offset(r) square([w - 2 * r, h - 2 * r], center = true);
}

// ---- the contents, piece by piece (for the ghost, the checks and the drop sweep)
N_PIECES = 10;
module piece(i) {
    if (i == 0) box(0, n_w, 0, n_len, z_nb, z_nt);                                   // N16R8
    if (i == 1) box(0, n_w, 0, n_len, z_nb - n_under, z_nb);                         // its parts (envelope)
    if (i == 2) box(n_w / 2 - usbc[0] / 2, n_w / 2 + usbc[0] / 2, -usb_lip, usbc[2] - usb_lip,
                    z_nb - usbc[1], z_nb);                                           // its USB-C
    if (i == 3) box(jp3_X - 1.27, jp3_X + 1.27, row0 - 1.27, row0 + 9 * 2.54 + 1.27, z_nt, z_db);   // JP3 spacer
    if (i == 4) box(jp3_X - jp_pitch - 1.27, jp3_X - jp_pitch + 1.27, row0 + 2 * 2.54 - 1.27,
                    row0 + 9 * 2.54 + 1.27, z_nt, z_db);                             // JP1 spacer
    if (i == 5) box(X0, X1, Y0, Y1, z_db, z_dt);                                     // DAC
    if (i == 6) box(X0 + tab_t + clr + 0.2, X1 - tab_t - clr - 0.2, Y0, Y1, z_dt, z_dt + low_h);   // its low parts
    if (i == 7) box(dX(jack_y[1]), dX(jack_y[0]), dY(jack_x[0]), dY(jack_x[1]), z_dt, z_dt + jack_h);  // jack body
    if (i == 8) translate([jack_X, dY(jack_x[1]) - e, z_jax]) rotate([-90, 0, 0])
                    cylinder(d = jack_d, h = jack_x[2] - jack_x[1] + e);              // jack barrel
    if (i == 9) box(dX(ph_y[1]), dX(ph_y[0]), dY(ph_x[0]), dY(ph_x[1]), z_dt, z_dt + ph_h);   // PH2.0 socket
}
module contents() { for (i = [0 : N_PIECES - 1]) piece(i); }
module drop_sweep() { for (i = [0 : N_PIECES - 1]) hull() { piece(i); translate([0, 0, 40]) piece(i); } }
module plugs() {
    translate([n_w / 2, -usb_lip, z_ax]) rotate([90, 0, 0]) linear_extrude(40)
        offset(1.5) square([mold[0] - 3, mold[1] - 3], center = true);              // USB-C overmold
    translate([jack_X, mouth_Y, z_jax]) rotate([-90, 0, 0]) cylinder(r = handle_r, h = 40);   // headphone plug body
}

// ---- base
module base() {
    difference() {
        union() {
            rbox(ox0, ox1, oy0, fy_out, z_bot, z_fw, r_out);                              // floor + low walls
            intersection() {                                                              // the walls above
                rbox(ox0, ox1, oy0, by1 + r_out + 1, z_fw - e, z_lid, r_out);
                box(ox0 - 1, ox1 + 1, oy0 - 1, by1, z_fw - 2 * e, z_lid);
            }
        }
        box(cx0, cx1, cy0, fy_in, 0, z_fw + e);                                           // lower cavity
        box(cx0, cx1, cy0, by1 + 1, 0, z_lid + 1);                                        // upper cavity, open at the jack end
        rslot(n_w / 2, z_ax, mold[0] + 2 * mold_clr, mold[1] + 2 * mold_clr, 1.8,
              oy0 - 1, cy0 + e);                                                          // USB-C plug
        box(n_w - led_zone[1], n_w - led_zone[0], led_zone[2], led_zone[3],
            z_bot + led_t, e);                                                            // thin floor under the LEDs
        box(wire_x0, cx1 + e, cy0 - wire_d, cy0 + e, 0, z_lid + 1);                      // SCL wire channel
        for (t = tabs_xm) box(cx0 - groove, cx0 + e, t[0] - 0.5, t[1] + 0.5, bump_z - 0.1,
                              bump_z + 2 * bump + 0.3);                                   // snap grooves
        for (t = tabs_xp) box(cx1 - e, cx1 + groove, t[0] - 0.5, t[1] + 0.5, bump_z - 0.1,
                              bump_z + 2 * bump + 0.3);
        box(n_w / 2 - 3, n_w / 2 + 3, oy0 - 1, oy0 + 0.8, z_lid - 0.8, z_lid + 1);       // pry notch under the lid
        box(cx0 - groove, cx0 + e, jy0 - 0.3, jt1 + clr, jbump_z - 0.1, jbump_z + 2 * jbump + 0.3);   // jack-end tab grooves
        box(cx1 - e, cx1 + groove, jy0 - 0.3, jt1 + clr, jbump_z - 0.1, jbump_z + 2 * jbump + 0.3);
        box(cx0 - e, cx0 + 2 * clr + tab_t, fy_in - e, jt1 + clr, 0, z_fw + e);     // the end wall's notches for them
        box(cx1 - 2 * clr - tab_t, cx1 + e, fy_in - e, jt1 + clr, 0, z_fw + e);
    }
    // ledges the DAC rests on (its 1.6 mm overhang past the N16R8 on both long sides)
    box(cx0 - e, -ledge_in, cy0 - e, by1, 0, z_db - 0.05);
    box(n_w + ledge_in, cx1 + e, cy0 - e, by1, 0, z_db - 0.05);
}

// ---- lid
module tab(xo, sgn, y0, y1, z0 = z_dt + press, z1 = z_lid + e, bz = bump_z, b = bump) {
    // xo = the tab's outer face; sgn = -1 on the X- wall, +1 on X+
    xi = xo - sgn * tab_t;
    box(min(xo, xi), max(xo, xi), y0, y1, z0, z1);
    // the bump: 45 degrees both ways, prints upside down without support
    translate([0, y1, 0]) rotate([90, 0, 0]) linear_extrude(y1 - y0)
        polygon([[xo - sgn * 0.1, bz - 0.1], [xo, bz], [xo + sgn * b, bz + b],
                 [xo + sgn * b, bz + b + 0.2], [xo, bz + 2 * b + 0.2],
                 [xo - sgn * 0.1, bz + 2 * b + 0.3]]);   // starts 0.1 inside the tab: one body
}
module lid() {
    difference() {
        union() {
            rbox(ox0, ox1, oy0, ly1, z_lid, z_top, r_out);
            difference() {   // the jack-end wall, down to the base's end wall, the barrel's slot open at its foot
                intersection() {
                    rbox(ox0, ox1, oy0, ly1, z_fw + clr, z_lid + e, r_out);
                    box(ox0 - 1, ox1 + 1, jy0, ly1 + 1, z_fw, z_lid + 1);
                }
                hull() {   // over the barrel (it ends at the mouth): the lid drops over it
                    translate([jack_X, jy0 - 1, z_jax]) rotate([-90, 0, 0]) cylinder(d = jack_d + 0.6, h = mouth_Y + clr - jy0 + 1);
                    box(jack_X - (jack_d + 0.6) / 2, jack_X + (jack_d + 0.6) / 2, jy0 - 1, mouth_Y + clr, z_fw - 1, z_fw);
                }
            }
        }
        hull() {   // the plug body's recess: round at the foot, open through the top edge
            translate([jack_X, mouth_Y - 0.1, z_jax]) rotate([-90, 0, 0]) cylinder(r = recess_r, h = ly1 - mouth_Y + 1.1);
            box(jack_X - recess_r, jack_X + recess_r, mouth_Y - 0.1, ly1 + 1, z_jax, z_top + 1);
        }
    }
    for (t = tabs_xm) tab(cx0 + clr, -1, t[0], t[1]);
    for (t = tabs_xp) tab(cx1 - clr, 1, t[0], t[1]);
    tab(cx0 + clr, -1, jy0, jt1, jtab_z0, z_fw + clr + e, jbump_z, jbump);   // the jack-end tabs
    tab(cx1 - clr, 1, jy0, jt1, jtab_z0, z_fw + clr + e, jbump_z, jbump);
}

// ---- views
module ghost() { %color("green", 0.5) contents(); }
if (part == "base") base();
if (part == "lid") lid();
if (part == "assembly") { color("silver") base(); color("lightgrey", 0.35) lid(); color("darkgreen") contents(); }
if (part == "closed") { color("silver") base(); color("lightgrey") lid(); }
if (part == "exploded") { color("silver") base(); color("darkgreen") contents(); translate([0, 0, 22]) color("lightgrey") lid(); }
if (part == "cut_x") intersection() {   // across, at a lid tab
    union() { color("silver") base(); color("lightgrey") lid(); color("darkgreen") contents(); }
    box(ox0 - 5, ox1 + 5, 6, 60, z_bot - 5, z_top + 5);
}
if (part == "cut_j") intersection() {   // across, through the jack-end tabs
    union() { color("silver") base(); color("lightgrey") lid(); color("darkgreen") contents(); }
    box(ox0 - 5, ox1 + 5, (jy0 + jt1) / 2, 60, z_bot - 5, z_top + 5);
}
if (part == "cut_y") intersection() {   // along, through the jack's axis
    union() { color("silver") base(); color("lightgrey") lid(); color("darkgreen") contents(); }
    box(ox0 - 5, jack_X, oy0 - 5, fy_out + 5, z_bot - 5, z_top + 5);
}
module base_print() { translate([0, 0, -z_bot]) base(); }                // floor down
module lid_print() { translate([0, 0, z_top]) rotate([180, 0, 0]) lid(); }   // top down
if (part == "base_print") base_print();
if (part == "lid_print") lid_print();
if (part == "print") { color("silver") base_print(); translate([0, 2 * oy0 - 6, 0]) color("lightgrey") lid_print(); }

// ---- checks (check_*: must be EMPTY; near_*: must NOT be empty)
if (part == "check_base") intersection() { base(); contents(); }
if (part == "check_lid") intersection() { lid(); contents(); }
if (part == "check_lidbase") intersection() { translate([0, 0, e]) lid(); base(); }   // the lid rests ON the walls
if (part == "check_drop") intersection() { base(); drop_sweep(); }      // the stack drops in from above
if (part == "check_plugs") intersection() { union() { base(); lid(); } plugs(); }
if (part == "check_wire") intersection() { union() { base(); lid(); }      // the wire's run round the USB-C edge is free
    box(wire_x0 + 0.1, n_w, cy0 - wire_d + 0.1, 0, 0.1, z_lid - 0.1); }
if (part == "near_ledges") intersection() { base(); translate([0, 0, -0.1]) piece(5); }   // the DAC sits on the ledges
if (part == "near_tabs") intersection() { translate([0, 0, -0.1]) lid(); piece(5); }      // the tabs press the DAC
if (part == "near_jtabs") intersection() { lid();                                          // the jack-end bumps reach past
    union() { box(cx0 - 1, cx0, jy0, jt1, 0, z_fw); box(cx1, cx1 + 1, jy0, jt1, 0, z_fw); } }   // the walls' faces (into the grooves)
