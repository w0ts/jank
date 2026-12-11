# jank dac case: the N16R8 + headphone DAC stack

Part of the **[Jank device](../../README.md)** · the stack itself: [docs/dn2-dac.md](../../docs/dn2-dac.md), "The back-to-back stack"

A two-part snap case for the **ESP32-S3-N16R8 MINI** and the **Adafruit TLV320DAC3100 breakout (6309)**, soldered back to
back (the N16R8 face down, the DAC face up, the DAC's VIN pin in the N16R8's VIN hole at the USB-C end). Headphones
only: the USB-C goes to the Digitone II (and the stack's 5 V comes back through it, from a powered hub). The 3.5 mm
jack is at the other end. There are no other openings: the floor is 0.6 mm thin under the LEDs, so they show through
grey plastic. OpenSCAD, parametric; every STL is one closed, manifold solid.

> **Stage: designed only (2026-12-11). Nothing printed.** The two board outlines are measured (the User). Positions on
> the DAC come from Adafruit's board file, and positions on the N16R8 are scaled from the maker's drawing. All heights
> are **estimates**: measure the stack (below) before the first print.

![assembly](renders/assembly.png)

| | |
|---|---|
| ![USB-C end](renders/closed_usb.png) | ![jack end](renders/closed_jack.png) |
| ![exploded](renders/exploded.png) | ![on the bed](renders/print.png) |

**Outer size: 29.3 x 38.9 x 19.9 mm.** Lid and base are the same length (the User, after the first print): the lid's
jack-end wall comes out over the base's end wall, which sits 1.8 past the DAC because the N16R8 reaches further.

## Print

- `stl/dac_case_base.stl` floor down, `stl/dac_case_lid.stl` top down, as exported. No supports: the USB-C opening's
  top is a 13 mm bridge, and the snap bumps are 45 degrees both ways.
- Grey PLA or PETG, 0.2 mm layers. The LED window is the floor's first 3 layers (0.6 mm): keep the bottom solid
  layers at 3 or fewer there, or the slicer may fill it in.

## Build

1. Trim the header pins: at most 3 mm under the N16R8 and 2.5 mm over the DAC.
2. Drop the stack into the base, USB-C first into its end. The DAC's two long edges sit on the ledges. The SCL
   wire leaves the N16R8's component face beside the USB-C and goes round the board's USB-C edge up to the DAC, in
   the channel cut into the USB-C end wall's inside (1.8 deep, from the USB-C receptacle's right side to the side
   wall: it meets the cable's opening). Where it crosses beside the receptacle, a wide plug body (over ~9 mm) can
   reach over the wire: lay it close to the board's edge.
3. Press the lid on. Its jack-end wall drops over the jack's barrel, and its four tabs snap into the wall grooves and
   hold the DAC down by its edges. Two more tabs (2.2 wide) hang from the jack-end wall's corners into the pockets
   beside the N16R8's end and into notches of the base's end wall, and snap into the base low down: they lock the
   lid's jack end (it moved on the first print). To open it, put a nail in the notch under the lid's edge at the USB-C end.

## How it holds

- **USB-C push and pull** go into the DAC's short edges: they stop against the USB-C end wall and the lid's jack-end
  wall, 0.2 mm away. The DAC's edges carry the load, not the jack or the USB-C solder joints.
- **The jack's mouth** lies 1.7 mm inside the jack face, in a 10.4 mm recess that is round at the foot and open
  through the lid's top edge (a U), so a plug body up to 10 mm across goes fully in without making the case taller.
- **The USB-C opening** takes a 15 x 9 overmold with 0.3 mm play all round (`check_plugs`); 12.5 x 7 was too tight on the first print: the plug did not seat and the board dropped off USB (the User, 2026-12-11).

## Checks (`sh hardware/dac-case/make_stl.sh`, about 5 s)

| check | must be | what |
|---|---|---|
| `check_base`, `check_lid` | empty | no part of the case enters the boards, the jack, the PH2.0 socket, the USB-C or the header spacers |
| `check_lidbase` | empty | the lid and the base do not overlap |
| `check_drop` | empty | the stack can be lowered straight into the base |
| `check_plugs` | empty | a USB-C overmold and a 10 mm headphone plug body fit |
| `check_wire` | empty | the SCL wire's run round the USB-C edge (1.8 x the channel's width, floor to lid) is free |
| `near_ledges`, `near_tabs` | contact | the DAC rests on the ledges, and the tabs reach its face (0.05 mm over it) |
| `near_jtabs` | contact | the jack-end tabs' bumps reach past the long walls' inner faces (into their grooves) |

## Measure before printing

Frame: X across, Y along from the N16R8's USB-C edge, Z up from the floor's inside face. Write each value in
`dac_case.scad` and run `make_stl.sh`: every line must still say `ok`.

| # | Measure | Parameter | Today |
|---|---|---|---|
| 1 | The gap between the two boards: the header's plastic spacer is kept (the User, 2026-12-11); check it is 2.5 | `gap` | 2.5 |
| 2 | The N16R8's thickness | `n_t` | 1.6 |
| 3 | The USB-C receptacle's height over the N16R8's component face | `usbc` (2nd) | 3.26 |
| 4 | Is the 32.55 length with the USB-C's lip, or the board alone? (the case allows both) | `n_len`, `usb_lip` | 32.55, 0.59 |
| 5 | The DAC's thickness | `d_t` | 1.6 |
| 6 | The jack's body height and its barrel axis over the DAC's face | `jack_h`, `jack_ax` | 5.0, 2.5 |
| 7 | How far the jack's mouth stands past the DAC's edge (Adafruit's footprint says 1.78) | `jack_x` (3rd) | 33.53 |
| 8 | The PH2.0 socket's height over the DAC's face | `ph_h` | 5.0 |
| 9 | Where the N16R8's LEDs are (the floor window covers x 5..19 from the VIN edge, y 4..18 from the USB-C edge) | `led_zone` | 5, 19, 4, 18 |
| 10 | Your USB-C cable's overmold, width x height | `mold` | 15.0, 9.0 |
| 11 | The SCL wire's thickness with its insulation (the User: 1.2 .. 1.6 mm) | `wire_d` | 1.6 + 0.2 |

Item 1 matters most: a different gap moves the N16R8 and its USB-C against the opening.

## Files

| File | What |
|---|---|
| `dac_case.scad` | The model, the views (`part`), the checks |
| `make_stl.sh` | Exports the STLs, runs the checks, renders the PNGs, runs `../check_stl.py` |
| `stl/dac_case_base.stl`, `stl/dac_case_lid.stl` | Print orientation |
| `renders/*.png` | Assembly (see-through lid), closed from both ends, bottom, exploded, on the bed, two sections |
