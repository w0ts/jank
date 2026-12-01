# What to measure when the parts arrive

Part of the **[jank usb / jank usbusb cases](README.md)**.

Every size below is an **estimate** in the .scad files today. Take each with a caliper, write the value in the named
parameter (`usb_lib.scad` for the XIAO and the antenna, `jank_usbusb_case.scad` for the hub and the adapter), run
`sh hardware/usb-cases/make_stl.sh`, and check that every line still says `ok`. The two **chain checks** at the end
test the whole stack at once: do them first, they tell whether the rest matters.

Frames: the XIAO frame (`usb_lib.scad`): X from the board's USB edge, Y from its RESET side, Z up from its back face.
The hub frame (`jank_usbusb_case.scad`): X from the hub body's front face (the stub's side), Y across from its centre
line, Z up from its bottom face.

## The XIAO ESP32-S3 (`usb_lib.scad`)

| # | Measure | Parameter | Today |
|---|---|---|---|
| 1 | The board's thickness (on bare board, not on a castellation) | `xiao_t` | 1.2 |
| 2 | The USB-C receptacle's height over the component face | `usbc_h` | 3.26 |
| 3 | How far its mouth stands past the board's USB edge | `usbc_over` | 1.5 |
| 4 | The shield can's height over the component face | `shield_h` | 3.0 |
| 5 | The shield's four edges from the USB edge (X) and the RESET side (Y) | `shield` | 6.4, 17.0, 2.6, 15.0 |
| 6 | RESET's and BOOT's plunger centres (X, Y), the switch's top over the component face | `btn_r`, `btn_b`, `btn_h` | (1.6, 3.0), (1.6, 14.65), 1.0 |
| 7 | The two LEDs' centres (X, Y) | `led_chg`, `led_usr` | (3.75, 2.8), (3.75, 14.65) |
| 8 | The U.FL's centre (X, Y), and its height with the antenna's plug on it | `ufl`, `ufl_mated` | (19.0, 4.2), 2.5 |

## The antenna that came in the box

| # | Measure | Parameter | Today |
|---|---|---|---|
| 9 | **Which one came:** the flat FPC, or the rod on an SMA pigtail? | `antenna` | `"fpc"` |
| 10 | FPC: length, width, thickness (with its adhesive) | `fpc` | 37.4, 17.5, 0.2 |
| 11 | FPC: where the lead leaves it: from its end, from its long edge | `fpc_feed` | 2.0, 3.5 |
| 12 | The lead: length from the FPC to the plug's tip, diameter | `lead_len`, `lead_d` | 65, 1.13 |
| 13 | Rod: the SMA bulkhead's thread diameter and across its flat; the nut across flats | `sma_d`, `sma_flat`, `sma_nut` | 6.4, 5.8, 8.0 |
| 14 | Rod: the bulkhead's length under the panel (body + crimp), the thread's free length | `sma_rear`, `sma_panel` | 7.0, 4.0 |
| 15 | Rod: the pigtail's length (I-PEX to SMA) | (the fold room `rod_zone`) | unknown |

## The hub (`jank_usbusb_case.scad`)

| # | Measure | Parameter | Today |
|---|---|---|---|
| 16 | The aluminium body: length (without the stub), width, thickness | `hub_l`, `hub_w`, `hub_t` | 57.0, 25.0, 10.0 |
| 17 | The radius of its long edges (a radius gauge, or compare to a drill shank) | `hub_r` | 2.0 |
| 18 | The stub that carries the plug: its length past the body, width, height | `stub` | 5.0, 12.0, 6.5 |
| 19 | The plug's axis over the bottom face (centred?) | `stub_z` | 5.0 |
| 20 | **Which side** each side port is on (the hub lying flat, plug end away from you: left or right) and its centre's X | `pd`, `usb2` | PD left at 9.0; both USB 2.0 right at 16.0 and 36.0 |
| 21 | The side ports' axis over the bottom face | `port_z` | 5.0 |
| 22 | Is the top face free of anything (no LED, no label in relief)? | (the cap sits over it) | assumed free |

## The U adapter (`jank_usbusb_case.scad`)

| # | Measure | Parameter | Today |
|---|---|---|---|
| 23 | The distance between the two legs' axes (the male plug's centre to the female socket's centre) | `ad_pitch` | 10.0 |
| 24 | The body: across (the plugs' wide direction), tall (along the pitch), deep (behind the face the legs come out of) | `ad_w`, `ad_h`, `ad_d` | 13.5, 18.5, 9.0 |
| 25 | Is the body centred between the two legs? If not, how far it stands past each leg's axis | (`ad_z0`, `ad_z1` are derived) | centred |

## The cables

| # | Measure | Parameter | Today |
|---|---|---|---|
| 26 | The charger's USB-C overmold: width, height | `moldc` | 12.5, 7.0 |
| 27 | The Launchpad X's and the Digitone II's USB-A overmolds: width, height (the bigger one) | `molda` | 16.0, 8.5 |

## The two chain checks (everything plugged together, no cap)

| # | Measure | What it checks | Today (derived) |
|---|---|---|---|
| A | From the hub's bottom face to the XIAO's back face | `ad_pitch`, `stub_z`, `usbc_h`, `xiao_t` together: the cap's height | 17.83 |
| B | From the hub body's front face to the XIAO's far edge | `stub`, `usbc_over`: where the XIAO ends over the hub | 17.5 |

If A comes out more than about 1 mm lower, the XIAO's shield gets close to the hub (the build prints a WARNING when it
is under 0.3 mm). Measure the gap between the shield and the hub's top too.
