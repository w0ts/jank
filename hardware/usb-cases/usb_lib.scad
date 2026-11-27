// SPDX-License-Identifier: GPL-3.0-only
// Shared by jank_usb_case.scad (jank usb, the bare XIAO) and jank_usbusb_case.scad (jank usbusb, the XIAO on a hub):
// the Seeed XIAO ESP32-S3, its antenna (Seeed FPC or rod on SMA), USB plugs, small helpers.
//
// Every number is labelled:
//   REAL      a published number of the part (source named)
//   SCALED    scaled off Seeed's front pinout image (XIAO_ESP32-S3_front_pinout.png, 7680 px wide: about 52 px/mm on
//             the board in a 1025 px crop, +-0.3 mm); the board's 21 x 17.8 outline is the scale
//   ESTIMATE  unmeasured (MEASURE.md lists the caliper measurement that replaces it)
//
// XIAO frame (xiao_model): X along the board from its USB edge (0) to its far edge (21), Y across from its RESET side
// (0) to its BOOT side (17.8), Z up from the board's BACK face (0) to its component face (xiao_t). Seen from the
// component side with the USB-C at the top: RESET (R) top left, BOOT (B) top right, the U.FL bottom left.

/* [XIAO ESP32-S3] */
xiao_l = 21.0;            // REAL: Seeed wiki, 21 x 17.8 mm
xiao_w = 17.8;            // REAL
xiao_t = 1.2;             // ESTIMATE: a caliper on a XIAO ESP32-C3 (Printables comment, 1.17..1.27); the S3 unmeasured
xiao_r = 1.2;             // SCALED: the board's corner radius
usbc_w = 8.94;            // REAL (typical USB-C receptacle shell, e.g. the J1 of hardware/box: 8.94 x 3.2)
usbc_h = 3.26;            // ESTIMATE: typical top-mount receptacle height (the C3 caliper: 4.5 over the connector - 1.2)
usbc_l = 7.35;            // ESTIMATE: typical receptacle length
usbc_over = 1.5;          // ESTIMATE: the mouth past the board's USB edge (hardware/pcb make_mockup XIAO_USB, footprint silk)
usbc_y = 8.9;             // SCALED: centred (8.87 measured)
shield = [6.4, 17.0, 2.6, 15.0];   // SCALED: the can, x0 x1 y0 y1
shield_h = 3.0;           // ESTIMATE: under the USB-C's 3.26 (the C3 caliper's 4.5 is the tallest point)
btn_r = [1.6, 3.0];       // SCALED: RESET's plunger centre (x, y)
btn_b = [1.6, 14.65];     // SCALED: BOOT's plunger centre
btn_size = [2.3, 1.5];    // SCALED: the switch body (x, y)
btn_h = 1.0;              // ESTIMATE: the switch's top over the component face
led_chg = [3.75, 2.8];    // SCALED: the red charge LED (under R)
led_usr = [3.75, 14.65];  // SCALED: the orange user LED, GPIO21 (under B)
ufl = [19.0, 4.2];        // SCALED: the U.FL's centre ("bottom left of the front", Seeed wiki)
ufl_size = [3.0, 3.0];    // SCALED (Hirose U.FL-R-SMT: 3.0 x 2.6)
ufl_mated = 2.5;          // ESTIMATE: the U.FL with its plug, over the component face (Hirose: 2.4..2.5 max)
b2b = [17.5, 20.0, 7.0, 14.7];     // SCALED: the camera board's connector, x0 x1 y0 y1
b2b_h = 1.0;              // ESTIMATE

/* [USB plugs] */
plugc = [8.25, 2.4, 6.65];         // REAL: USB-C plug shell width, height, mating length (USB Type-C spec)
moldc = [12.5, 7.0];               // ESTIMATE: a USB-C cable's overmold, width x height (hardware/box plug_mold, ASSUMED there)
molda = [16.0, 8.5];               // ESTIMATE: a USB-A cable's overmold, width x height
usba_open = [12.5, 5.1];           // ESTIMATE: a USB-A receptacle's face (12.5 x 5.12 shell typical)

/* [Antenna] */
fpc = [37.4, 17.5, 0.2];           // Seeed FPC antenna A-02 (from the brief: 37.4 x 17.5; thickness ESTIMATE), unmeasured
fpc_feed = [2.0, 3.5];             // ESTIMATE: where the lead leaves the FPC, from its feed end and from one long edge
lead_d = 1.13;                     // Seeed: the lead's diameter (unmeasured)
lead_len = 65;                     // Seeed: the lead's length (unmeasured)
sma_d = 6.4;                       // ESTIMATE: an SMA bulkhead's 1/4"-36 thread (6.35) + play
sma_flat = 5.8;                    // ESTIMATE: across its D flat
sma_nut = 8.0;                     // ESTIMATE: the nut, across flats (9.24 across corners)
sma_keep = 12.0;                   // a circle this wide kept clear round the hole on the outside (nut, washer, spanner)
sma_rear = 7.0;                    // ESTIMATE: the bulkhead's body + crimp under the panel
sma_panel = 4.0;                   // ESTIMATE: the thickest panel its thread takes
rod = [13.0, 134.0];               // Seeed product page: the rod antenna's housing, diameter x length

$fn = 40;

// ---- helpers ----
module rbox(x0, y0, z0, x1, y1, z1, r) {   // a box with its vertical edges rounded
    r2 = max(0.01, min(r, (x1 - x0) / 2 - 0.01, (y1 - y0) / 2 - 0.01));
    hull() for (x = [x0 + r2, x1 - r2], y = [y0 + r2, y1 - r2]) translate([x, y, z0]) cylinder(r = r2, h = z1 - z0);
}
module slot_x(x0, x1, w, h, r) {           // a rounded-rect prism along X, centred on Y = 0, Z = 0 (w across Y, h across Z)
    rr = min(r, w / 2, h / 2) - 0.001;
    hull() for (y = [-w / 2 + rr, w / 2 - rr], z = [-h / 2 + rr, h / 2 - rr])
        translate([x0, y, z]) rotate([0, 90, 0]) cylinder(r = rr, h = x1 - x0);
}
module path(pts, d) {                      // a cable through points
    for (i = [0 : len(pts) - 2]) hull() { translate(pts[i]) sphere(d = d, $fn = 12); translate(pts[i + 1]) sphere(d = d, $fn = 12); }
}

// ---- the XIAO ESP32-S3 (XIAO frame) ----
module usbc_receptacle() {   // in the XIAO frame: on the component face, its mouth usbc_over past the USB edge
    translate([-usbc_over, usbc_y, xiao_t + usbc_h / 2]) slot_x(0, usbc_l, usbc_w, usbc_h, usbc_h / 2);
}
module xiao_model(mated = true) {
    color("#1d5e2b") rbox(0, 0, 0, xiao_l, xiao_w, xiao_t, xiao_r);
    color("silver") {
        usbc_receptacle();
        translate([shield[0], shield[2], xiao_t]) cube([shield[1] - shield[0], shield[3] - shield[2], shield_h]);
    }
    color("#dddddd") for (b = [btn_r, btn_b]) translate([b[0] - btn_size[0] / 2, b[1] - btn_size[1] / 2, xiao_t]) cube([btn_size[0], btn_size[1], btn_h]);
    color("orange") for (l = [led_chg, led_usr]) translate([l[0] - 0.5, l[1] - 0.3, xiao_t]) cube([1.0, 0.6, 0.4]);
    color("#c8b88a") translate([ufl[0] - ufl_size[0] / 2, ufl[1] - ufl_size[1] / 2, xiao_t]) cube([ufl_size[0], ufl_size[1], mated ? ufl_mated : 1.25]);
    color("#333333") translate([b2b[0], b2b[2], xiao_t]) cube([b2b[1] - b2b[0], b2b[3] - b2b[2], b2b_h]);
}
// The XIAO's solid envelope for the collision checks (the same blocks, one solid)
module xiao_solid() {
    rbox(0, 0, 0, xiao_l, xiao_w, xiao_t, xiao_r);
    usbc_receptacle();
    translate([shield[0], shield[2], xiao_t - 0.01]) cube([shield[1] - shield[0], shield[3] - shield[2], shield_h + 0.01]);
    for (b = [btn_r, btn_b]) translate([b[0] - btn_size[0] / 2, b[1] - btn_size[1] / 2, xiao_t - 0.01]) cube([btn_size[0], btn_size[1], btn_h + 0.01]);
    translate([ufl[0] - ufl_size[0] / 2, ufl[1] - ufl_size[1] / 2, xiao_t - 0.01]) cube([ufl_size[0], ufl_size[1], ufl_mated + 0.01]);
    translate([b2b[0], b2b[2], xiao_t - 0.01]) cube([b2b[1] - b2b[0], b2b[3] - b2b[2], b2b_h + 0.01]);
}

// ---- the antennas ----
module fpc_model() color("#c9a227") cube(fpc);   // its feed end at x = 0, lying on z = 0
module sma_hole(t) {                              // through a panel of thickness t (from z = 0 up), the D flat towards +Y
    intersection() {
        translate([0, 0, -1]) cylinder(d = sma_d, h = t + 2);
        translate([-sma_d, -sma_d, -1]) cube([2 * sma_d, sma_d + sma_flat / 2, t + 2]);
    }
}
module sma_model(t) {   // the bulkhead in a panel whose outer face is z = 0 (outside +z), panel t thick
    color("gold") translate([0, 0, -t - sma_rear]) cylinder(d = 6.35, h = sma_rear + t + 6);
    color("gold") translate([0, 0, 0]) cylinder(d = sma_nut / cos(30), h = 2.0, $fn = 6);
    color("#222222") translate([0, 0, 8]) cylinder(d = rod[0], h = 22);
    color("#222222") translate([0, 0, 30]) cylinder(d = 9, h = 40);
}
