# jank usb and jank usbusb: the printed cases

Part of the **[Jank device](../../README.md)** · the other boxes: [the Jank box](../box/README.md), [the chip cases](../chip/case/README.md)

Two small devices that run the same Jank firmware on a **Seeed XIAO ESP32-S3**:

- **jank usb** (the nano): a bare XIAO and its antenna, in a stick.
- **jank usbusb** (the mini, used by the Wishes project): the XIAO riding on a 4-in-1 aluminium USB-C hub stick
  (AliExpress 1005006955083287, "TYPE C PD 60W"), through a 180-degree U adapter (AliExpress 1005009174100984,
  "C-Type-c"). A charger in the hub's PD port powers it; a Launchpad X and a Digitone II go in its USB-A ports.

OpenSCAD, parametric. Every STL is one closed manifold solid.

> **Stage: designed in OpenSCAD only (2026-11-27). Nothing printed, nothing measured. The hub's, the adapter's and the
> antenna's sizes are ESTIMATED** (no part in hand); the XIAO's outline is Seeed's, its heights are estimates and its
> parts' positions are scaled off Seeed's pinout image. [MEASURE.md](MEASURE.md) lists the caliper measurements that
> replace the estimates, keyed to the parameter names.

**One folder for both**, because they share everything that is not the box: the XIAO, its antennas and the USB plugs
live once in `usb_lib.scad`, one `make_stl.sh` builds and checks both, one `MEASURE.md` covers both.

![jank usb](renders/usb_assembly.png)
![jank usbusb](renders/usbusb_assembly.png)

## Files

| File | What |
|---|---|
| `usb_lib.scad` | Shared: the XIAO ESP32-S3 (every size labelled REAL / SCALED / ESTIMATE), the FPC antenna, the SMA bulkhead, plugs, helpers |
| `jank_usb_case.scad` | jank usb: the base and the lid, the views, the checks (`part` picks; `antenna` = `"fpc"` or `"rod"`) |
| `jank_usbusb_case.scad` | jank usbusb: the cap, the views, the checks (same switches) |
| `make_stl.sh` | Exports the STLs, runs the checks, renders the PNGs, runs `../check_stl.py`, for both antennas |
| `MEASURE.md` | What to measure when the parts arrive |
| `stl/jank_usb_base.stl`, `stl/jank_usb_lid.stl` (+ `_rod`) | jank usb, in print orientation |
| `stl/jank_usbusb_cap.stl` (+ `_rod`) | jank usbusb, in print orientation |
| `renders/usb_*.png`, `renders/usbusb_*.png` | assembly (see-through), closed, exploded, print, the cuts, the rod variant |

```
sh hardware/usb-cases/make_stl.sh        # about 10 s; renders one at a time at nice 19
```

## Sizes (outer, from the build's echo)

| | FPC antenna (default) | rod antenna |
|---|---|---|
| **jank usb** | **65.5 x 20.9 x 9.4 mm** | 39.8 x 20.9 x 9.7 mm (+ the SMA and the rod standing up) |
| **jank usbusb** | **82.8 x 28.5 x 22.15 mm** (the cap; the hub's bottom face shows) | 74.75 x 28.5 x 22.15 mm (+ the SMA and the rod) |

## jank usb

![exploded](renders/usb_exploded.png)

**Layout.** A stick. The XIAO lies **component side up** at one end, its USB-C through the end face, **0.1 mm proud**
of it (a cable's overmold stays outside, the hole only clears the receptacle: 9.54 x 3.86, open down to the seam).
Past its far edge, 4 mm of room for the lead to come down, then the **FPC lies flat** in a 0.3 mm recess in the floor,
its feed end towards the XIAO.

**How it holds the XIAO.** The base has two rails under the board's long edges (the XIAO stands 0.05 over them) and two
stops at its far edge; the receptacle sits in the end wall's hole (0.3 round it). The lid has two pads on the board's
long edges, outside the shield (0.05 over the board). The board has 0.15 of play a side.

**The lead (65 mm).** It is folded in a flat space **2.4 mm high over the shield**, looped round an **island** that
hangs from the lid (6.5 x 7 mm, corners r 2.5: no kink). The drawn path is 57 mm; the rest goes as part of a second
turn. Over the shield the lead is a coax over a ground: no harm to the antenna, which lies past the board.

**RESET, BOOT, the LEDs.** Two pin holes (1.4 mm, a straightened paperclip) over RESET and BOOT, two holes (1.4 mm)
over the charge LED (red) and the user LED (orange, GPIO21). Each pair stands at one corner of the USB end, the pin
hole nearer the end (`renders/usb_closed.png`). Short tubes lead the pin from the roof to just over the USB-C's top;
the last 2.5 mm to the switch are free.

**Closing, opening.** The base and the lid meet at the board's top face with a **half lap** (the base's inner half of
the wall rises 2.0 mm, the lid's outer half comes down over it, 0.1 play) and **four snap ridges** (0.25 mm, two a
long side) in matching grooves. **Snap, no screw:** nothing to buy, the case is 20.9 mm wide and a screw boss would
cost width. To open: a fingernail in the notch at the far end, under the seam.

**Rod variant** (`antenna = "rod"`): no FPC room; 16 mm past the XIAO, an **SMA bulkhead hole through the lid**
(6.4 mm with a 5.8 flat, the nut on top, 12 mm kept clear round it), so the rod stands up. The pigtail folds in the
same room (its length is unknown).

![cut across](renders/usb_cut_x.png)
![cut along RESET's line](renders/usb_cut_y.png)

## jank usbusb

![exploded](renders/usbusb_exploded.png)

**The stack** (plugged together before the cap goes on): the hub's male USB-C, on its stub, goes into the U adapter's
female leg; the adapter turns 180 degrees; its male leg goes into the XIAO, so the XIAO lies back over the hub,
**component side down**. With the estimates, the XIAO's shield is **3.6 mm** over the hub's top and its U.FL (with the
plug) 4.1 mm (both depend on the adapter's pitch: the build warns if either drops under 0.3).

**ONE printed part, no screw: the cap.** It comes down over the stack and **snaps onto the hub's two long sides**:
- **lips** under the hub's bottom edges (1.0 mm in, 1.0 thick, a 45-degree lead-in) and **ledges** over its top edges
  (1.5 mm in); both follow the edge's radius, so they grip the rounded edge itself; the hub has 0.15 a side and 0.1
  up and down;
- the walls flex 1.0 mm to let the hub in; they hang 22 mm from the roof, so the strain stays under 1 % (PLA);
- **to take it off:** spread a wall at a port slot and lift.

**Every hub port stays open** (checked: a cable's overmold in each port meets nothing):
- each **side port** has a **slot** in the wall, open at the bottom, as wide as a cable's overmold + 0.5 a side
  (USB-C 13.5, USB-A 17.0), up to the overmold's top + 0.5;
- the **USB 3.0** face at the far end is open below the hub's top + 0.2;
- the hub's **bottom face** stays bare (the lips only wrap its edges).

**Inside:** a rim round the XIAO's three free edges (0.3 clear) and four pads 0.2 over its back: they locate it but do
not press it, so the cap puts **no load on the USB joints**. The **front bay** round the adapter (0.4 clear) is open
below. The XIAO's buttons and LEDs face the hub: they are **not reachable** in this device (reset it by unplugging the
charger; flashing needs the cap off anyway).

**The antenna along the hub** (the User: "the antenna could be along the length of the hub"): the FPC is stuck in a
0.3 mm recess **under the roof**, along the hub, past the XIAO and a 10 mm **lead bay** (a 6 mm post to wind the lead
round, 1.5 turns). With the estimates it sits **9.75 mm over the hub's aluminium** (5 mm is the minimum the design
keeps), **off the XIAO's ground plane** (it starts 10 mm past the XIAO's far edge) and its **far 7.9 mm stands past
the hub's far end**, over the USB 3.0 plug (a floor at the hub's top + 0.2 closes that end under it). Why: the FPC's
radiating end is then in free air past the metal; along the hub is where the User wanted it; a 5+ mm standoff keeps the
aluminium from detuning it badly (not measured: a range test on the real device decides).

**Rod variant:** the cap ends at the hub's far face; an **SMA bulkhead hole through the roof** 33.5 mm from the hub's
front face, the rod standing up; the bulkhead's body ends 2.65 mm over the hub.

![cut across, through the XIAO's USB-C](renders/usbusb_cut_x.png)
![cut along the centre line](renders/usbusb_cut_y.png)
![ports](renders/usbusb_closed.png)

## Printing (Bambu, PLA, no supports)

| Part | Orientation | Notes |
|---|---|---|
| jank usb base | floor on the bed | — |
| jank usb lid | roof on the bed | the tubes, the island, the pads, the FPC ribs grow upwards |
| jank usbusb cap | roof on the bed | the lips and ledges print as 45-degree / curved overhangs under 1.5 mm; the slots are open at the top; **one bridge**: the floor past the hub's far end (25.3 mm across, FPC version only) |

`renders/usb_print.png`, `renders/usbusb_print.png` show them as printed.

## Checks (`make_stl.sh`)

For each case and each antenna:
- `check_*` (must be **empty**): the case against everything inside (the XIAO and its parts, the U.FL with its plug,
  the FPC, the hub, the stub, the adapter), the lid against the base, a cable's overmold in every port;
- `near_*` (must **touch**): the XIAO is within 0.1 of its rails, its pads, its stops; the hub is within 0.2 of its
  lips and ledges;
- `../check_stl.py`: every STL is one closed, manifold solid.

## Open questions (for the User)

1. **Which antenna** is in the box: the FPC (default here) or the rod?
2. **The hub's port sides:** the PD port and the two USB 2.0 ports: which side each (both USB 2.0 on the side opposite
   the PD is assumed).
3. **The FPC past the hub's end** (7.9 mm, over the USB 3.0 plug): fine, or keep the cap within the hub's length (the
   FPC would then sit fully over the aluminium, 9.75 mm above it)?
4. **jank usb's pin and LED holes** look alike (a pair at each corner, pin hole nearer the USB end): add an "R" / "B"
   engraving, or leave them plain?
