# MIDI clock

## How it runs (`core/jank_clock.c`, `firmware/main/midi.c`)

Every 5 ms a task turns the Link session into a straight line of tick times (24 PPQN). A 1 MHz hardware timer's
interrupt, in IRAM at level 3 on core 1 (Wi-Fi is on core 0), writes each byte straight into UART1's FIFO at 31250
baud, with multiply and shift only. Small session moves slew by up to half a tick per tick; moves over 6 ticks jump
(`JC_RESYNC_TICKS`). A board may list more pads for the same TX signal (`BOARD_MIDI_TX_MORE_GPIOS`, routed through the
GPIO matrix); no board uses it yet.

`transport link` follows Link's Start Stop Sync; `transport auto` runs whenever a session is joined. In AUDIO mode the
outputs follow the session's start / stop with either setting (the tracker starts it on a bar line once it locks, alone
or with peers). In LINK mode `stop` stops the stick's own clocks until its `play`, whoever starts the session again or
whatever peer comes (with `transport auto` the session itself is left alone). `offset` moves the
clock against the session by -100..100 ms, for gear that lags. `quantum` (1..16, default 4) is the bar for start.

## Resync (a click)

The click is recognised 350 ms after the release (a second press could still come). Then:

1. Before the next clock, up to one tick later (20.8 ms at 120 BPM): `0xFC`.
2. `0xF8` carries on at every tick; it never stops.
3. At the first bar line after that tick: `0xFA`, then that bar line's `0xF8`.

The bar is `quantum` beats on Link's own beat count, so the receiver lands on the session's downbeat; the wait is at
most one bar. A click exactly on a bar line waits for the next one: stop and start never share a tick. A click starts
stopped gear too, which stays started until the session's next stop.

## Timing (measured 2026-11-09, XIAO ESP32-S3, 120 BPM, in a session with Live and FM-1s)

**At the pin** (the MIDI TX pad, against the stick's own grid; a test build, `JANK_CLOCK_PROBE=1 scripts/build.sh xiao`,
`probe` on the control line: the MCPWM capture unit timestamps the start bit at 80 MHz, `firmware/main/clkprobe.c`):

| 2 min, 5760 ticks | mean | sd | worst |
|---|---|---|---|
| start bit after the tick | 0.30 us | 0.07 us | 2.3 us |

What it took: the alarm goes 2 us early (`CLK_LEAD_US`: interrupt entry ~2.0 us, the UART 0.3 us, which starts the byte at
once, not on a bit boundary), and core 1 runs the clock interrupt alone: with TinyUSB's task on core 1 the worst tick was
37 us (a critical section there masks the level-3 interrupt).

**Bench outputs on the XIAO** (every XIAO build, `BOARD_BENCH_CLK_GPIO` in `main/board.h`): pad **D1 (GPIO2) = CLK**
changes level on every MIDI clock, so each tick is an edge (rising and falling in turn); pad **D0 (GPIO1) = RST** goes high
with each MIDI start and low at the next clock. Both are written in the clock's interrupt right after the UART starts the
tick's first byte, so an edge sits with that byte's start bit (a start tick's first byte is the FA). Into an audio
interface as above: each pad through 1 kohm into a line input's tip (Fireface: one input each, 96 kHz if it can), the
XIAO's GND to the sleeves. 3.3 V logic: no 5 V, no current to speak of.

**CLK / RST jacks on the moaudius** (`BOARD_CLK_GPIO` 15 / `BOARD_RST_GPIO` 2, lcd2 only; the XIAO bench above is a different thing, its pins 2 / 1 are not these): short pulses, like Grids. At a clock step the pin goes high in the clock interrupt (`pulse_pins`, after the UART has the byte, a register write), and 1 ms later (`JCO_PULSE_US`) a second one-shot hardware timer (a gptimer on core 1, priority 2, armed from `on_alarm` with a counter reset and an alarm set) brings both pins low: no task, no polling, and the clock's own timer is never touched. CLK pulses once per step of the CLOCK RATE setting (24 / 12 / 6 / 3 / 1 MIDI ticks for 1/4, 1/8, 1/16, 1/32, 24 PPQN), RST once with the first clock after a Start; nothing moves while stopped; velocity plays no part. The decision is `core/jank_clockout.c` (host test `tests/test_clockout.c`). Added to the tick interrupt: a table lookup per byte and, on a pulse tick only, two GPIO register writes, one counter reset and one alarm write (the same call the clock's own re-arm makes), estimated 1 to 2 us, not measured. Idle level LOW, kept from `power_early_init`: U21 is two inverters in series, so no inversion is needed.

**Over USB-MIDI** (the Mac's Link library against arrival times, `aalink`): sd 110 to 240 us, p99 about 1 ms, a mean of
0.4 to 0.6 ms late. USB full speed polls every 1 ms, so this path is bounded by USB; a computer is better served by Link
itself, over the stick's network adapter.

**Against Live** (2026-11-10: the pin through 1 kohm into a MOTU input, Live's clock out into another, both over ADAT
into the Fireface at 44.1 kHz, edges interpolated between samples; the stick's ticks against Live's 16th pulses, 60 s):

| path to Live | offset | stick - Live, mean | sd | p1 .. p99 |
|---|---|---|---|---|
| the stick's USB network adapter | 0 | -1268 us | 33 us | -1351 .. -1221 us |
| the stick's USB network adapter | +1.27 ms | +42 us | 44 us | -24 .. +181 us |
| Wi-Fi through a router, the stick on a charger | +1.27 ms | +305 us | 94 us | +205 .. +560 us |

Live's own pulses wobble 24 to 48 us (sd) against a straight line. The ~1 ms constant is mostly Live's (its output
latency as the driver reports it); the path adds ~0.26 ms (Link's round-trip estimate over uneven Wi-Fi delays). Over the
air the stick's grid wanders more (78 us sd against its own straight line, 23 us over USB): Link's time estimate between
measurements.

**The jam chain** (2026-11-10, MODE JANK, Live on the stick's USB, an FM-1 on the air playing a hit each beat into the
same recording; 2 min after 2 min of settling, 240 FM-1 hits, 960 Live pulses):

| | Link's method (both) | the filtered Link clock (both: Jank 26ddb7c, fm1-base d26193e) |
|---|---|---|
| FM-1's sound - the stick's MIDI | sd 227 to 349 us | sd 27 us (p1 .. p99: -396 .. -291 us) |
| FM-1's sound - Live | sd 140 to 480 us (30 s ramps and steps) | sd 66 us (-408 .. -159 us) |
| the stick's MIDI - Live | sd 158 to 320 us | sd 51 us (-40 .. +150 us) |

The constants are the FM-1's audio path and Live's output latency.

**Who is steadiest** (same bench, 3 min, a steady tempo: each stream against its own straight line in the audio
interface's sample time, one crystal for all; `jank-scratch/bench/absolute.py`; the Mac loaded):

| | sd | worst | steps over 50 us |
|---|---|---|---|
| the stick's MIDI start bits | 5.6 us | 13 us | none |
| the FM-1's kick (onset detection included) | 19.6 us | 62 us | none |
| Live's clock out | 38.1 us | 150 us | +55 us at 37, 97, 158 s: a ramp, then a step back (Link's method) |

The stick's own log over the same 3 min: every measurement within +-58 us of Live, each correction 7 us or less.

`status` reports the stick's own part as `lat_air_max_us` and `lat_usb_max_us`.

## Wiring a bare board

MIDI cannot power the stick (a port gives about 5 mA); power comes from USB. Values from
[CA-033](https://midi.org/wp-content/uploads/wpforo/default_attachments/1709416667-ca33-MIDI-10-Electrical-Specification-Update.pdf)
for 3.3 V: 33 ohm 0.5 W on the source line, 10 ohm 0.25 W on the data line. TRS type A: data on tip, source on ring,
ground on sleeve; DIN: data pin 5, source pin 4, ground pin 2. Type B gear swaps tip and ring. See
[boards.md](boards.md) for each board's pins.
