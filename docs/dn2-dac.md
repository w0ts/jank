# Headphone output for the cue box: a TLV320DAC3100 I2S DAC on the Digitone's audio (design, 2026-11-29)

**State 2026-12-10:** S1-S3 (the op lists, the volume curve, the ring) are on main, host-tested. **S0-lite and S4 are done for the
ESP32-S3-N16R8 MINI** (section 1.4; the board fields, `JK_DN2_DAC`, `firmware/main/dn2dac.c`, the tap in `usb_uac_host.c`): compiled in the
auto image, **not run on a unit yet** (the bench steps H1-H6 of section 6). The XIAO and the Super Mini plans below are not built.

Design stage (2026-11-29) below. Branch `claude/dn2-dac`, from `claude/dn2-fs-audio`
(the Digitone II's full-speed audio into jank). Marks: **[D]** read in a file or datasheet of this session (the source is named),
**[I]** inferred, **[O]** open (needs a measurement or the User). Sources:

- **TI** = TLV320DAC3100 data sheet SLAS671C (Jan 2017), the PDF text read locally; table numbers are TI's.
- **ADA** = Adafruit's library `adafruit/Adafruit_TLV320_I2S` (`Adafruit_TLV320DAC3100.cpp/.h`, `_typedefs.h`, `examples/basicI2Sconfig`),
  fetched from GitHub raw on 2026-11-29. **The fetch tool summarised the files, it did not hand over verbatim text** [D]: the register numbers
  from the `.h` were cross-checked against TI and agree; the example's argument values (P=2 R=2 J=32 ...) are the summary's, not verified byte by byte.
- **JK** = this repository on `claude/dn2-fs-audio` (9da0cf3). **DW** = `~/GitHub/dn2-wishes` (`worktrees/usbfs/docs/design/system/usb-fs-audio.md`,
  `worktrees/cue-usb-study/cue-usb-jank.md`, `docs/design/live-control/live-control.md`, `docs/research/coldfire/lp-research.md`).
- **PIN** = Adafruit's pinout page (https://learn.adafruit.com/adafruit-tlv320dac3100-i2s-dac/pinouts.md).

The goal: the cue box gets headphones. The DN2's USB audio IN stream (32-bit stereo, 48 kHz) reaches jank [D: DW usb-fs-audio.md,
"interface 2 alt 1, endpoint 0x83, mps 392, 2 channels, 4-byte subframe, 32 bits"], jank plays it on an I2S DAC, and the volume is the
DAC's **analog headphone gain**, set from the DN2, with the data path at full scale (0 dB digital).

## 0. Findings that change the plan (read these first)

1. **The XIAO build does not start the USB audio client at all.** `BOARD_HOST_AUDIO` is 0 in the XIAO table and `usb.c:349` starts
   `usb_uac_host_start()` only when it is 1 [D: board.c, usb.c]. The reason is RAM: with the Launchpad and the Digitone, claims failed with
   257 and 9.7 KB of DMA heap free [D: docs/launchpad.md "The restart after an update"]. So the DAC needs a *separate* switch that starts
   the client on the XIAO, and the RAM it costs must be measured on the unit before anything else [O].
2. **The existing audio path throws the quality away**: `on_audio` mixes to mono int16 and resamples to 44.1 kHz for the beat tracker
   (`jp_to_mono16`, `jp_rs`) [D: usb_uac_host.c]. The DAC needs the raw 32-bit stereo frames, taken from the same transfers
   *before* that conversion. The beat tracker does not run on the XIAO in host mode anyway [D: board.c, beat.c:1205].
3. **TI's own PLL table has the exact row for this job**: PLL_CLKIN 3.072 MHz (BCLK of 32-bit stereo at 48 kHz) gives fS = 48 kHz with
   P=1, R=4, J=7, D=0, NDAC=2, MDAC=7, DOSR=128 [D: TI Table 6-28]. No MCLK, no fractional PLL.
4. **Route DAC -> mixer amplifier (page 1 reg 35 = 0x44), not "direct to HP" (0x88)**. The analog headphone volume sits after the mixer
   amplifier; the "direct" route bypasses it [D: TI 6.3.10.11.2, Table 6-103]. Adafruit's enum has `DAC_ROUTE_HP = 0b10` (the direct route)
   [D: ADA typedefs]: do **not** use it, the volume would do nothing.
5. **Super Mini: the DAC header's MCLK and SPK- pins land on the GPIO9 and GPIO8 pads** if the header is soldered whole (10 pins from
   VIN, MCU edge pads 5V GND 3V3 13 12 11 10 9 8) [I: both pin orders are photo-reads]. Do not solder those two pins (or cut them): SPK- is the
   class-D output. On the XIAO the edge has only 7 pads, so nothing lands beyond BCK [I].
6. **The D0 / D1 pads of the XIAO are not free**: GPIO1 / GPIO2 are the bench RST / CLK outputs, driven in every XIAO build [D: board.c
   `.bench_clk_gpio = 2, .bench_rst_gpio = 1`, midi.c `bench_pins`]. SCL and RST go to D5 / D4 (GPIO6 / GPIO5) instead.
7. **Volume from the DN2 without ColdFire code: poll jank's existing MIXER read for the LEVEL of one chosen track** (section 4). jank already
   reads it (`jdl_mixer_read`, `usb_lp.c:583`); the DN2 has no main-volume field in live control, and its audio feature unit has no volume control.

## 1. Pin maps

### 1.1 The DAC board [D: PIN unless marked]

Edge header (photo-read by the User, **[I]**): `VIN GND SCL SDA DIN WSEL BCK MCLK SPK- SPK+`; other edge `BIAS AIN1 AIN2 IO RST HPR HPL MIC`.
VIN 3.3 .. 5 V (speaker output needs 5 V; headphones need not); SCL / SDA have 10 k pull-ups on the board, **R8 / R9 to the output of the
board's own AP2127K-3.3 regulator** (3.3 V logic, safe for the S3; the I2S data lines are 3.3 V logic too), and RST has a 10 k pull-up **R1** to the
same rail; SPKVDD is VIN [D: Adafruit's schematic rev B, as read for the 2026-12-10 wiring; this closes the earlier open item on the pull-up rail]; MCK optional ("the driver can use BCK as the PLL input"); RST "must be toggled low to high before use"; IO is a spare
codec GPIO (interrupt); the jack is for 16 ohm headphones, "disable the speaker for best quality"; the mic contact has a back jumper. I2C
address **0x18** [D: ADA `TLV320DAC3100_I2CADDR_DEFAULT`; TI "I2C address 001 1000", always a slave].

### 1.2 XIAO ESP32-S3 (board name `xiao`)

Right edge `5V GND 3V3 D10 D9 D8 D7` = `GPIO9 GPIO8 GPIO7 GPIO44` [D: board.c comments, XIAO pinout in the User's brief].

| DAC pin | XIAO pad | GPIO | role |
|---|---|---|---|
| VIN | 5V | - | power (the pad is the USB-C socket's VBUS net on a bare XIAO) [D: docs/usb.md] |
| GND | GND | - | |
| SCL | **not inserted** (it would sit on 3V3) -> wire to **D5** | **6** | I2C clock |
| SDA | D10 | **9** | I2C data |
| DIN | D9 | **8** | I2S data out of the S3 |
| WSEL | D8 | **7** | I2S word select (LRCK) |
| BCK | D7 | **44** | I2S bit clock |
| RST | wire to **D4** | **5** | DAC reset, active low |
| MCLK, SPK-, SPK+ | beyond the pads, not wired | - | |

Conflict check against `board.c` / `board.h` and the S3 [D unless marked]:

| GPIO | what the existing table says | verdict |
|---|---|---|
| 9, 8, 7 | `JANK_UI_BENCH`: NO2 = 9, YES = 8, DOWN = 7 (`.btn_no2/.btn_yes/.btn_down`) | **conflict, bench only**: DAC and UI bench cannot be built together (Kconfig `depends on !JANK_UI_BENCH`; with the bench the table's DAC fields are -1) |
| 5, 6 | UI bench OLED I2C: SDA = 5, SCL = 6 | same bench conflict; fine otherwise (`i2c_*_gpio` are -1 without the bench) |
| 44 | nothing in the table; `CONFIG_ESP_CONSOLE_NONE=y` [D: sdkconfig.defaults], MIDI uses UART1 with TX on 43 [D: midi.c] | **free**. GPIO44 is U0RXD in the ROM; it has no boot-strap function [I: ESP32-S3 data sheet, from memory; not re-read] |
| 43 | MIDI TX (also the ROM's boot log) | not used by the DAC |
| 1, 2 | bench RST / CLK outputs, driven in every build | **not free** (the brief's suggestion D0 / D1 is wrong for SCL / RST) |
| 4 | LINE IN bench (`CONFIG_JANK_LINEIN_BENCH`), UI bench UP | avoided |
| 3 (D2) | strapping pin (JTAG source) | avoided |
| 0, 45, 46 | strapping (boot mode, VDD_SPI, ROM print) [I] | not used; 0 is the BOOT button |
| 21 | LED | not used |
| 19, 20 | USB D- / D+ (host port to the DN2) | not used |
| 26-32 (+33-37) | flash / PSRAM: on the XIAO's octal PSRAM 33-37 too [D: sdkconfig.xiao `SPIRAM_MODE_OCT`] | not on any pad |

Result: with `JK_DN2_DAC` and no UI bench, the XIAO uses GPIO 5, 6, 7, 8, 9, 44; nothing else in the table moves.
The DAC's I2C is the board's shared bus (`board_i2c_bus`, `i2c_sda_gpio = 9`, `i2c_scl_gpio = 6`) [I]: the only other user of that bus is the OLED,
which is excluded by the bench Kconfig, so no second device competes.

### 1.3 ESP32-S3 "Super Mini" (new board `supermini`, ESP32-S3FH4R2)

Right edge `5V GND 3V3 13 12 11 10 9 8` [I: the User's photo-read, not checked against a datasheet; **[O]** get the maker's pinout]. The chip:
4 MB flash and 2 MB **quad** PSRAM in the package [D: sdkconfig.fh4r2 header]. For a quad-PSRAM chip GPIO 26-32 are flash/PSRAM and **33-37 are free
but the board will not expose them** (33-37 are reserved only with octal flash/PSRAM) [I: ESP32-S3 data sheet, not re-read here]. Strapping 0, 3, 45, 46
and USB 19 / 20 are avoided as on the XIAO.

| DAC pin | Super Mini pad | GPIO |
|---|---|---|
| VIN / GND | 5V / GND | - |
| SCL | not inserted (3V3 pad) -> wire to a free pad | **1** |
| SDA | 13 | **13** |
| DIN | 12 | **12** |
| WSEL | 11 | **11** |
| BCK | 10 | **10** |
| RST | wire | **2** |
| MCLK | would land on the **GPIO9** pad | **do not solder / cut the pin** |
| SPK- | would land on the **GPIO8** pad | **do not solder / cut the pin** |

Conflicts: `mini22` uses 11 / 12 for I2C and 21 / 35 / 9 / 10 / 36 / 37 / 38 / 39 / 42 for other things, but it is another board with its own
table and the Super Mini is *not* a mini 2.2 [D: board.c]; nothing is shared at build time. Against the Super Mini itself the unknowns
are its own on-board parts: an RGB LED (reported on GPIO48) and BOOT on GPIO0 [I: common to these boards, **[O]** check the maker's sheet];
GPIO1 and 2 are plain pads [I]. No existing jank code touches 1, 2, 10-13 on a board that has no LCD, no CC chip and no LINE IN [D: board.c tables].
I2S through the GPIO matrix at BCLK 3.072 MHz is well inside the matrix's range [I].

### 1.4 ESP32-S3-N16R8 MINI (board name `n16r8`, in the auto image) — built 2026-12-10

The wiring the owner approved on 2026-12-10, pins from the maker's drawing [D: the brief of 2026-12-10; the pads are not re-measured here].
The table `N16R8` in `firmware/main/board.c` is chosen at run time by the flash's JEDEC id b3 4018; every other table has `dac = 0` and -1.

| DAC pin | N16R8 GPIO | firmware |
|---|---|---|
| VIN / GND | VIN pad / GND | - |
| SDA | **21** | `dac_sda`; the DAC's own I2C bus (the board has no shared one), 100 kHz, address 0x18 |
| SCL | **18** | `dac_scl` |
| BCK | **13** | `dac_bck`: I2S master, 3.072 MHz |
| WSEL | **15** | `dac_ws`: 48 kHz |
| DIN | **17** | `dac_din`: 32-bit stereo, Philips |
| RST | **42** | `dac_rst` (was 16 by wire until the back-to-back stack below): driven **low by `board_init` at every start**, before any I2C or I2S (after a restart or an update the DAC stays in reset), then the toggle (>= 100 ms low, high, 10 ms) in `dn2dac_start` |
| MCLK | **11** | `dac_mclk_low`: an output held **low** for good, never clocked (the PLL runs from BCLK) |
| SPK- / SPK+ | not connected | the class-D amplifier stays off (headphones only, the owner's ruling) |

**The back-to-back stack (the owner, 2026-12-10).** The N16R8 face down, the DAC face up, backs together (kapton between), the DAC's pins
through the N16R8's holes. From Adafruit's board file (`Adafruit TLV320DAC3100 I2S DAC.brd`, github.com/adafruit/Adafruit-TLV320DAC3100-I2S-DAC-PCB)
[D]: board 31.75 x 25.4 mm; JP3 (10 pins, VIN first) at y 2.54 and JP1 (8 pins: MICBIAS AIN1 AIN2 GPIO1 RESET OUTR OUTL MIC) at y 22.86, **20.32 mm
(0.8") apart**; JP1 pin k sits across from JP3 pin k + 2. The N16R8's outer columns are ~20.4 mm apart [I: scaled from the maker's drawing; **[O]**
check by laying the boards together]. So JP3 goes into the left outer column (VIN on VIN) and JP1 into the **right outer column**, rows 8 to 1:

| JP1 pin | lands on | done |
|---|---|---|
| MICBIAS | **GPIO37** (octal PSRAM data) | **cut** |
| AIN1 | GPIO38 | in (DAC analog input; GPIO untouched) |
| AIN2 | GPIO40 | in (the same) |
| GPIO1 | GPIO41 | in (the DAC's GPIO1 is left at its reset state by the sequence [D: jank_tlvdac.c]; disabled per TI [I]) |
| RESET | **GPIO42** | in: `dac_rst`, no wire |
| OUTR | **GPIO45** (strapping: VDD_SPI) | **cut** (the jack is wired on the DAC board, not through the header) |
| OUTL | GPIO5 | **cut** (audio onto a GPIO) |
| MIC | GPIO2 | in |

JP3: VIN GND SDA DIN WSEL BCK MCLK in; SCL (on the 3v3 pad), SPK-, SPK+ cut; **SCL by wire to GPIO18**, the only wire. The firmware drives none of
2, 38, 40, 41 [D: board.c tables, grep].

The printed case for this stack: [hardware/dac-case](../hardware/dac-case/README.md) (designed 2026-12-11, not printed; measure the board gap first).

What runs [D: the code; nothing of it measured on a unit]: only in USB host mode, `usb.c` calls `dn2dac_start` before the audio client. No ACK at 0x18:
the bus is deleted, RST is held low, no I2S, no task, and the audio client does not start for the DAC (the board's `host_audio` stays 0). An ACK: I2S
starts clocking zeros, a task (`dac`, core 0, priority 20, 3 KB stack) runs the sequence of section 2 and the start-up level (`DN2DAC_START_CC` 127 with
`ceil` 12: code 12, -6 dB [I]; it was 64, about -32 dB, until 2026-12-11: very weak on the first unit. The DN2 applies its cue VOL to the stream itself, so VOL is the volume). **From Wishes protocol 17 (1.1.0 rc4, LC_DACVOL) the DAC follows VOL**: while the DAC plays and jank is the DAC without a Launchpad, LIVE ON says bit 3 (0x08, "my DAC follows VOL"); once the DN2 took it, the DN2 sends the cue without VOL and jank sets the DAC's level from VOL (LIVE STATUS byte 129) through the curve of section 4 (`usb_lp.c` `dac_follow_vol`, `jdl_dacvol_on`, `jdl_cue_vol`). An older Wishes refuses the bit (status 2): LIVE ON again at once without it, and the DAC stays at `DN2DAC_START_CC`, so VOL is never applied twice; live control lapsing or a Launchpad coming back does the same. [I] until tried on the DN2), then plays 64-frame blocks from the ring (768 frames, PSRAM; target 192). It waits for the
ring to reach the target before playing (at the start and after every underrun; meanwhile the underrun's fade ends and zeros follow: `jdr_fade`, added
to `core/jank_dacring` with a host test), and after 100 ms with no packet it applies the runtime mute, undone before the next real block.
The audio client taps a stream only when it is 48 kHz, 2 channels, 4-byte subframes (the Digitone's): the packet bytes go into the ring as they are.
On a board with `host_audio` 0 the tracker's `struct work` (8.8 KB) is then not made; the diag's `uac_peak` comes from the raw frames' top 16 bits.
`dn2dac_set_level(cc)` is the entry point for S5. S6's fields (2026-12-11): `status` `dac=` and the `dac` reply (`docs/firmware.md`); a
device start (a computer on the cable) probes the DAC too (`dn2dac_probe`: the reset toggle, the I2C probe, RST low again), so on a
computer `status` says `dac=found` or `absent`. The docs of S6 (`docs/boards.md`, `docs/usb.md`) are not done.
`JK_DN2_DAC` is 1 by default (`usb_host_mode.h`); `JANK_DN2_DAC=0 scripts/build.sh auto` (a variant of its own: CMake reads it when the build is
configured) leaves the DAC files out and defines it 0, the image as before (built 2026-12-10: the same code and RAM sizes as main 92348a1; .rodata
+16 B, the longer build path in assert strings).
Cost [D: `esp_idf_size` of the auto image, main 92348a1 vs this]: image 0x18f5e0 -> 0x1946d0 (+20.7 KB, flash .text +15.0 KB, .rodata +5.3 KB);
static internal RAM +1060 B (.bss +624, .data +56, IRAM code +380: the I2S driver's interrupt code), 41.9 KB of static D/IRAM left. At run time,
only on a board whose DAC answers in host mode: ring 6 KB (PSRAM), DMA 2 KB + task stack 3 KB (internal) [I: from the code]; the tracker's 8.8 KB
`struct work` is not made there. **[O] H5**: the internal heap with the Digitone + a Launchpad + a hub on the N16R8.

## 2. TLV320DAC3100: the init sequence

Order follows TI's own (6.3.10.14 "Step 2" and 6.3.10.15 example): reset, clocks, analog blocks and drivers, wait, DAC power-up, unmute [D: TI].
Every write is `(page, register, value)`; the code writes the page register (reg 0) only when the page changes. **Before step 3 the S3's I2S
transmitter must already be running (BCLK + WCLK present, data zero)**: the PLL takes BCLK as its input [D: TI Table 6-35; I: ordering rule].

| # | write (page.reg = value) | meaning | source |
|---|---|---|---|
| 0 | RST pin low >= 100 ms, high, wait 10 ms | hardware reset (the board wants a low-to-high toggle) | PIN "must be toggled low to high"; ADA example drives its RST low 100 ms then high (summary) |
| 1 | 0.0 = 0x00, 0.1 = 0x01, wait 10 ms | page 0, software reset (self-clearing; PLL off) | TI example "w 30 00 00 / 30 01 01"; ADA `begin()` writes 1, waits 10 ms |
| 2 | 0.4 = 0x07 | PLL_CLKIN = BCLK (D3-D2 = 01), CODEC_CLKIN = PLL_CLK (D1-D0 = 11) | TI Table 6-35; ADA enums `PLL_CLKIN_BCLK = 1`, `CODEC_CLKIN_PLL = 3` |
| 3 | 0.6 = 0x07 | J = 7 | TI Table 6-37 |
| 4 | 0.7 = 0x00, 0.8 = 0x00 | D = 0 (MSB first, then LSB: the value takes effect at the LSB write) | TI 6.3.11.1 |
| 5 | 0.5 = 0x94 | PLL on (D7), P = 1 (001), R = 4 (0100) | TI Table 6-36; the (P,R,J,D) row is TI Table 6-28 "3.072 MHz: 1, 4, 7, 0, MDAC 7, NDAC 2, DOSR 128" |
| 6 | wait >= 10 ms | "PLL_CLK is available typically after 10 ms" | TI 6.3.11.1 |
| 7 | 0.11 = 0x82 | NDAC on, = 2 | TI Table 6-41, Table 6-28 |
| 8 | 0.12 = 0x87 | MDAC on, = 7 | TI Table 6-42 |
| 9 | 0.13 = 0x00, 0.14 = 0x80 | DOSR = 128 (the reset value; written for clarity) | TI Tables 6-43, 6-44 |
| 10 | 0.27 = 0x30 | I2S (00), **32-bit** word (11), BCLK and WCLK inputs (slave) | TI Table 6-48; ADA `setCodecInterface` writes format, length, BCLK dir, WCLK dir |
| 11 | 0.116 = 0x00 | the volume pin control off | TI example "w 30 74 00" |
| 12 | 1.0 = 0x01 | page 1 | TI |
| 13 | 1.31 = 0x04 | output common mode 1.35 V, both drivers still off, D2 = 1 | TI Table 6-99, example "w 30 1F 04" |
| 14 | 1.33 = 0x4E | headphone power-on time (D6-D3 = 1001) and step time (D2-D1 = 11 = 3.9 ms) for de-pop. **Check**: TI's example comment says "800 ms" but Table 6-101 gives 1001 = 1.22 s | TI example "w 30 21 4E", Table 6-101 [O: choose the time by ear] |
| 15 | 1.35 = 0x44 | DAC_L -> left mixer amplifier (D7-D6 = 01), DAC_R -> right mixer amplifier (D3-D2 = 01), no AIN | TI Table 6-103 and example "w 30 23 44"; ADA `configureAnalogInputs` writes this register |
| 16 | 1.36 = 0x7F, 1.37 = 0x7F | analog volume to HPL / HPR **muted** (D7 = 0, code 127) | TI Table 6-104 / 6-24 note (1) |
| 17 | 1.40 = 0x02, 1.41 = 0x02 | headphone driver PGA 0 dB, **driver muted** (D2 = 0), D1 = 1 | TI Tables 6-108 / 6-109 (the example writes 0x06 = unmuted at this point; we unmute last) |
| 18 | 1.31 = 0xC4 | HPL and HPR driver power on (D7, D6), common mode 1.35 V, D2 = 1, short-circuit: current limit (D1 = 0) | TI Table 6-99. **TI's example writes 0xC2** (D2 = 0, D1 = 1) although the table says "write only 1 to D2"; ADA's code comment says "bit 2 must be 1" (summary). 0xC4 is the table's reading **[I, check on the bench]** |
| 19 | wait ~ the power-on time of step 14 + 50 ms, or poll 1.40 / 1.41 bit D0 = 1 ("all programmed gains applied") | TI says "wait, or poll page 1 / register 63", a register that is not in TI's map; D0 of regs 40 / 41 is the one that exists | TI 6.3.10.14 step 4, Tables 6-108 / 6-109 **[I]** |
| 20 | 0.0 = 0x00, 0.63 = 0xD4 | both DACs on (D7, D6), left -> left, right -> right (01, 01), volume soft-step one step per sample | TI Table 6-75, example "w 30 3F D4"; ADA `setDACDataPath` |
| 21 | 0.65 = 0x00, 0.66 = 0x00 | **digital volume 0 dB: the data path stays at full scale** (the TI example uses -22 dB here; we do not) | TI Tables 6-77 / 6-78 |
| 22 | 0.64 = 0x00 | unmute both DACs (reset value is muted: 0x0C) | TI Table 6-76, example "w 30 40 00"; ADA `setDACVolumeControl` |
| 23 | 1.0 = 0x01, 1.40 = 0x06, 1.41 = 0x06 | unmute the HP drivers (D2 = 1) | TI Tables 6-108 / 6-109 |
| 24 | 1.36 = 0x80 \| code, 1.37 = 0x80 \| code | route the analog volume to the HP driver (D7 = 1) and set the **headphone analog gain** | TI 6.3.10.11.2, Tables 6-104 / 6-105 |

**Headphone analog gain (the volume)** [D: TI 6.3.10.11.2, Table 6-24, Tables 6-104 / 6-105]: page 1 registers 36 (HPL) and 37 (HPR), bits D6-D0
= code, D7 = route enable. Range 0 dB (code 0) to -78.3 dB (codes 117-127); steps of 0.5 dB for codes 0-~59 (code 30 = -15, 40 = -20.1, 50 = -25.1,
60 = -30.1, 80 = -40.2, 100 = -50.3, 110 = -58.3, 116 = -72.2); steps then grow to 0.3-1 dB with irregular jumps near the bottom; **mute = D7 = 0 and
code 127**. The change is soft-stepped; the step time is page 0 register 63 bits D1-D0 (00 = one step per sample) [D: TI]. A second, coarser analog gain
exists, the driver PGA (page 1 regs 40 / 41, 0 to +9 dB in 1 dB steps, Tables 6-108 / 6-109 = what Adafruit's `configureHPL_PGA` writes); it stays 0 dB
unless the User wants more headroom for quiet headphones [O]. The class-D speaker amplifier (1.32, 1.42, 1.38) stays off: reset value 0 [D: TI Tables
6-100, 6-110].

**Volume curve (pure function, host-tested)**: `cc` 0..127 from the DN2; 0 = mute (D7 = 0, 0x7F); 1..127 -> `code = ceil + round((127 - cc) * (116 - ceil) / 126)`,
with `ceil` the loudest allowed code (0 = 0 dB; default proposal 12 = -6 dB, **[O] the User's headphones decide**). It is monotone and linear in code,
which is about linear in dB where the codec's steps are 0.5 dB. Written only when it changes, sliding one cc every 10 ms toward the wanted level (`jdv_step`: VOL is read 4 times a second and would otherwise jump; the User, 2026-12-11).

**Glitches (2026-12-11):** `diag` (over USB as a device: the last saved record; over Wi-Fi while hosting: live) prints `hostdiag_dac=under:N,at:<ms since boot of the last 8>,drop,insert,overrun,i2c_err,i2s_err` and `hostdiag_saves=done,held`. The host record is not written to flash while the DAC plays (`dn2dac_playing`), nor while the clock plays (as before); it is written at the session's end, just before the role-switch restart (`hostdiag_flush`). Retracted: the record's saves were first suspected as the glitch source, but the records of three DN2 sessions show the saver wrote nothing during them (only at the host start), and glitches remained after the hold (the User, 2026-12-11).

**Mute / unmute and pop-free sequencing**
- Runtime mute: write 1.36 / 1.37 = 0x7F (soft-stepped), wait the soft-step time, then 0.64 = 0x0C (DAC mute). Unmute is the reverse: 0.64 = 0x00, then the volume.
- Stream stops (DN2 unplugged, alt setting closed): I2S keeps clocking silence (the PLL needs BCLK), the ring fades to zero over ~5 ms, then the runtime mute above.
- Shutdown (never needed on a battery-less box, but for completeness): mute, 1.40 / 1.41 = 0x02, 1.31 = 0x04, 0.63 = 0x14; the pop option 1.33 D7 = 1
  ("power down the DAC only after the HP amplifiers are down", TI Table 6-101) [D].
- Boot order (steps 13-24) keeps the drivers muted and the analog volume at mute until the DAC is up and I2S data is flowing; that is TI's de-pop order [D].
- Not verified on a unit: how loud the power-up thump is with step 14's value, and whether 0x7F "mute" at D7 = 0 unroutes the volume cleanly: **[O] bench**.

**What the pure function looks like**: `jtl_init_ops(const struct jtl_cfg *, struct jtl_op *out, size_t cap)` returns the list `{page, reg, value, delay_ms}` of steps 1-23
(delays as ops, not sleeps); `jtl_volume_ops(cc, ceil, out)` and `jtl_mute_ops(on, out)` the runtime ones. An executor in the firmware walks the list through
`i2c_master_transmit` (2 bytes: reg, value) [I]. The host test feeds the list to a fake bus.

## 3. The I2S side on ESP-IDF 5.5 and the clocks

**I2S TX** [I: from the ESP-IDF 5.x `i2s_std` API as known; **[O]** compile-check against the pinned IDF in jank-scratch]:
`i2s_new_channel(&cfg, &tx, NULL)` with `I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER)`, `dma_desc_num = 4`, `dma_frame_num = 64`, `auto_clear = true`;
`i2s_std_config_t`: `clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(48000)` (MCLK multiple 256), `slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO)`,
`gpio_cfg = {.mclk = I2S_GPIO_UNUSED, .bclk = BCK, .ws = WSEL, .dout = DIN, .din = I2S_GPIO_UNUSED}`. BCLK = 48000 x 2 x 32 = **3.072 MHz**, exactly what step 2-5
of the init expects. No other part of jank uses I2S [D: grep of firmware/ and core/ finds none], so I2S0 is free. The S3 divider for 12.288 MHz MCLK from the 160 MHz
source is 13 + 1/48, a fraction the divider can hold, so jank's 48 kHz is exact to the crystal [I: arithmetic; the divider's field widths not re-read].
DMA: 4 x 64 frames x 8 B = 2 KB of internal RAM + descriptors, 5.3 ms of buffering.

**Where the frames come from.** `on_audio` (client task, prio 22, core 0) receives 2 packets per transfer, 4 transfers in flight [D: usb_uac_host.c `PACKETS 2`, `XFERS 4`];
each packet holds 48 or 49 stereo frames of 32 bits (384 / 392 B) because the DN2's clock is asynchronous with no feedback to jank [D: DW usb-fs-audio.md point 4]. For the DAC the
packet bytes (little-endian int32 L, R) are appended to a ring of stereo int32 frames *before* `jp_to_mono16`. An I2S task (core 0, prio below the client's) reads 64-frame blocks from the ring
and `i2s_channel_write`s them; the blocking write is paced by the DMA, so the I2S clock is the master of this side [I].

**The clock difference.** The DN2's USB clock (crystal on the DN2, frames of 1 ms) and jank's I2S clock are independent; two ordinary crystals differ by tens of ppm, i.e. 1-2 frames
a second at 48 kHz [I: arithmetic; not measured, **[O] measure over 30 min**]. The ring's fill level is the error signal.

Approaches, assessed:

| approach | cost | verdict |
|---|---|---|
| **A. Fill-based drop / insert of one frame** (the I2S task takes 64 source frames per block, or 63 / 65 by a slow PI controller on the fill error; the inserted / dropped frame is a linear interpolation of its neighbours; trim at most +-0.1 %) | a few cycles a frame, no new state | **recommended first**: simplest, host-testable with a simulated drift, an artefact of ~1 sample a second at -90 dBc or lower [I] |
| B. Reuse `jp_cr` (Catmull-Rom, exact rational ratio) | `jp_cr` is **int16**, `den <= 65535`, a **fixed** ratio set at init, state `x[4]` of int16 [D: jank_pcm.h/.c]. For this use it would need int32 samples (int64 maths in `cr_one`), and a ratio that changes slowly (`num` re-set each second, `den = 65536`) | possible later: a 32-bit variable-ratio twin (`jp_cr32`), ~100+ cycles an output without a 64-bit multiplier [I, not measured] = about 5 % of a 160 MHz core for two channels at 48 kHz; cubic interpolation also rolls off the top octave a little [I]. Only if A is audible |
| C. Retune the I2S divider to follow USB | the S3's fractional divider has too coarse a step for ppm control [I] | rejected |
| D. `jp_rs` (the polyphase 48 -> 44.1 kHz) | wrong ratio, int16, 7 KB table | not usable here |

Ring size and latency: USB side delivers 2 ms bursts (a transfer's two packets) [D]; target fill **12 ms (576 frames)**, ring capacity 32 ms = 1536 frames x 8 B = 12 KB (it was 4 ms / 16 ms until 2026-12-11: the User heard 4-5 glitches a minute, and each came with an underrun shown on the DN2's screen as `DAC GAP n`; the boxes also show `W`, the longest wait between two USB audio packets)
(PSRAM is fine for the ring, the DMA buffers must be internal). Latency DN2 sound -> jack: DN2 buffering 1-3 ms [O] + USB 2 ms + ring 12 ms + I2S DMA 10.7 ms + codec ~1 ms [I] = **about 27-30 ms**.
Clicks without an underrun (2026-12-11, read in the code, not measured): the DAC task (priority 20) and the USB audio client (22) ran on core 0 under Wi-Fi (23); with 5.3 ms of DMA a late DAC task makes the DMA send zeros (auto clear), and with 8 ms of transfers queued a late client loses isochronous packets. Since then: the DAC task at 23, 8 DMA buffers (10.7 ms), 8 transfers (16 ms) with the DAC; the boxes on the Digitone show `GAP` (ring underruns), `DRY` (the DMA sent zeros, `on_send_q_ovf`) and `W` (the longest wait between two packets), only when GAP or DRY changes.
**Debug log in the Digitone (2026-12-11, Wishes rc8 on, live control 100 DEBUG LOG; OFF in the firmware until rc8 is tried, `JK_DAC_DEBUG_LOG`):** it was 77 in rc6/rc7, but 77 is MOVE on the Digitone's link (a sample move) and rc7 took the lines as MOVE; never 77. while the DAC plays, jank sends a 40-byte line a second and one at once on an underrun or a dry DMA (`core/jank_dacdbg.h`: underruns, dry DMA, trims, overflow frames, USB packets good/bad, longest packet wait, ring fill, ppm; totals since the DAC started). The Digitone keeps the newest 340 entries in RAM (its own line a second too, so about 3 minutes); moving the USB cable from jank to the Mac keeps them (the DN2 stays on). Read: `python <dn2-wishes>/scripts/dn2_debuglog.py --out log.txt`, then `python scripts/dacdbg.py log.txt`. A Digitone without the command refuses it once and jank sends no more
(DW cue-usb-jank.md's budget is 10-20 ms [I]). Underrun: the I2S task fades the last frames to zero over 64 frames and counts it; an overrun (ring full) drops the oldest 1 ms.

**CPU and RAM on the S3 in host mode.** The repository has **no measurement** of the USB audio client's CPU or RAM on a unit: docs/usb.md says "Not measured on a unit" for the DN2 path [D].
What is known: the existing client costs two tasks with 7 KB of stack, `struct work` 8.8 KB (the resampler's table 7 KB; allocated only while a stream runs), 4 transfers of 784 B each, and an
8 KB ring in bss [D: board.h, usb_uac_host.c, usb_audio.c]. The DAC path adds: ring 6 KB (PSRAM), DMA 2 KB (internal), one task stack 3 KB (internal), the register sequence a few hundred bytes
of flash; it **removes** `struct work` (8.8 KB) when the beat tracker is off, so the net internal RAM is about +0 .. +3 KB [I, arithmetic]. The XIAO's problem is the host library's pipes (9.7 KB DMA heap left at a failed claim
[D]), so **the first hardware measurement is `hostdiag_mem` with the DAC code in and the Launchpad + DN2 + a hub attached** [O]. CPU: the copy is 392 B a millisecond; A's per-frame work is a few cycles;
estimate under 2 % of a core for the whole path [I, not measured]; jank's other cost on core 0 is Wi-Fi.

## 4. Volume from the DN2

Constraint: the DN2 image has about 1.6 KB free (the User), so nothing here may need new ColdFire code.

| # | way | what the repository says | cost on the DN2 | verdict |
|---|---|---|---|---|
| **a1** | **Poll live control's MIXER (cmd 45) for the LEVEL of one chosen track** (default track 16, kept empty) | MIXER returns 106 bytes: mute and solo masks, active track, then 16 x {VOL, PAN, DEL, REV, CHR, **LEVEL**}, each 0..127 [D: core/jank_dn2live.h]; "LEVEL is real from the Digitone's stage 4" [D: same]; the LEVEL encoder writes `kit + 0x14 + 2t` which MIXER reads [D: DW live-control.md ~l.600]. jank already sends MIXER reads every 300 ms while the Launchpad mixer screen is up [D: usb_lp.c:583, `JLMX_READ_MS`] | none (the command exists in the DN2 builds that have stage 4; needs REMOTE CONTROL ON, as the Launchpad does) | **recommended** |
| a2 | The DN2 echoes **CC 95** (track LEVEL) out when its MIDI settings ask: "the last 1 echoes CC 95 out when the MIDI settings ask" [D: DW live-control.md:602]. Other CCs known from the repo: CC 94 mute, 93 solo, 90 amp VOL, 89 pan, 29 / 30 / 31 chorus / delay / reverb sends, 110 pattern mute [D: DW lp-research.md] | needs the right DN2 MIDI setting (param output to USB, **[O] the exact menu path is not in the repo: look in the Digitone II manual's MIDI chapter, "CC / NRPN" table and SETTINGS > MIDI CONFIG > PORT CONFIG > OUTPUT**) and the track's MIDI channel; fires only when the encoder moves, so no initial value | none | optional later, for latency; combine with a1's start-up read |
| b | A main / headphone volume field in LIVE STATUS or MIXER | none exists: LIVE STATUS is counters, lease, record bits, transport, patterns, loop mask [D: jank_dn2live.h]; MIXER is per track only. The manual says the main volume sets MAIN OUT and HEADPHONES [D: DW cue-study.md, ideas-backlog "Cueing"]; where it is stored is unknown | would need ColdFire code (a status byte reading one RAM byte is small, **[I]** tens of bytes, but still new code and the address is **[O]**) | not now |
| c1 | The DN2's own audio class volume | DW's full-speed configuration has feature unit 2 with all control bytes zero [D: usb-fs-audio.md l.116: `12 24 06 02 03 00 ...`]: no volume or mute control for jank to read | none | not available |
| c2 | A knob / fader on jank's side (a pot on an ADC pin, or a Launchpad pad column) | cue-usb-jank.md already proposes a pot [D]; the Launchpad is already attached | none | possible fallback; not "from the DN2" |
| c3 | Does the DN2's **main volume already scale the USB main stream**? | the master mix goes to the DAC page and, separately, to the USB slots 0 / 1 [D: DW cue-study.md table]; whether the knob acts before or after that split is not recorded | none | **[O] measure**: record the USB stream while turning MAIN VOL. If it scales the stream, the cue volume must not be applied twice |

**Recommendation: a1.** It needs no DN2 change and no DN2 menu setting beyond REMOTE CONTROL, works from the first second (the value is read, not waited for), and uses only code jank already has.
The price: the User turns LEVEL of an otherwise empty track (track 16 by default; the setting `dacvol` = 0 off, 1..16), and live control must be up. Exact jank change:

1. `core/jank_dacvol.[ch]`: `jdv_from_level(level, ceil)` -> register code (section 2); `jdv_pick(const struct jdl_mixer *, track)` -> level.
2. `core/jank_lpapp.c`: `jlapp_mixer_wanted()` returns 1 also when `dacvol != 0` (line 1048 today: only on the mixer screen); the read cadence stays `JLMX_READ_MS` (300 ms).
3. `firmware/main/usb_lp.c` where `jdl_take_mixer` fills `mixer` (line ~371): after `jlapp_on_mixer`, call `dn2dac_set_level(mixer.t[dacvol - 1].level)`.
4. a stored setting `dacvol` and `dacceil` (jank_prefs / jank_conf, shown in `status`).
5. When live control is down (JDL_REMOTE_OFF / NO_LIVE) the last level is kept, and a start-up level is `dacceil`-limited default (never full volume on boot) [I].

## 5. Boards, power and the build flag

**The board struct** (core table `firmware/main/board.h`): new fields, all `int8_t`, -1 = none, kept inside `#if JK_DN2_DAC` so that `JK_DN2_DAC=0` leaves the table as it was:
`dac` (0/1), `dac_sda`, `dac_scl`, `dac_rst`, `dac_bck`, `dac_ws`, `dac_din`, `dac_i2c_addr` (0x18), `dac_i2s_port`. Today the table has: name, model, `button_gpio`, LED (`led_rgb_gpio`, `led_mono_gpio`,
`led_count`), `midi_tx_gpio` and friends, `i2c_sda/scl`, OLED and button pins, LCD pins, CC chip pins, `host_en_gpio`, `vbus_sense_gpio`, `usbport_*`, `bridge_slots_psram`, `host_audio`, LINE IN, cell [D: board.h].

| field | `xiao` (with DAC) | `supermini` (new) |
|---|---|---|
| name / model | "xiao" / "XIAO" | "supermini" / "S3 MINI" |
| button | GPIO0, active low [D] | GPIO0, active low [I] |
| LED | mono GPIO21, 1 [D] | none: its LED is an RGB part, and the RMT driver is built only for the mini 2.2 (`BOARD_ANY_RGB_LED`, 2.7 KB IRAM) [D]; `led_count = 0` until the User wants it [O] |
| MIDI TX | GPIO43 [D] | GPIO43 (the TX pad) [I, **[O]** pad check] |
| bench CLK / RST | 2 / 1 [D] | -1 |
| I2C (shared bus) | SDA 9, SCL 6 (without UI bench) | SDA 13, SCL 1 |
| DAC | RST 5, BCK 44, WS 7, DIN 8 | RST 2, BCK 10, WS 11, DIN 12 |
| USB host power | none: `host_en`, `vbus_sense`, `usbport_*` all -1 [D] | the same, -1 |
| `bridge_slots_psram` | 1 [D] | 1 (2 MB quad PSRAM; internal RAM is short as on the XIAO) [I] |
| `host_audio` | 0 stays (the beat tracker does not run in host mode) [D] | 0 |
| flash / PSRAM | 8 MB, octal PSRAM (`sdkconfig.xiao`) [D] | 4 MB, quad PSRAM: `sdkconfig.fh4r2` + `partitions_fh4r2.csv` [D] |

How the Super Mini is selected: a Kconfig choice `JANK_BOARD_SUPERMINI` and `sdkconfig.supermini` (= `sdkconfig.fh4r2`'s lines + the choice), as `mini22` has; not part of the auto build (the auto probe tells XIAO and LCD-2
apart by flash size, 8 vs 16 MB; a 4 MB part could be added to it later) [D: board.c; I]. `scripts/build.sh` accepts `auto | xiao | lcd2` only today [D], so its `case` and the CMake variant mapping must learn `supermini`
(the mini 2.2's build uses `JANK_EXTRA_DEFAULTS` instead [D: sdkconfig.n8r2 header]; either way works) .

**USB host power, XIAO vs Super Mini.** jank never switches power to the device [D: docs/usb.md]. On a bare XIAO "the 5V pin is the USB-C socket's VBUS with nothing between" and the XIAO shows 5.1 k on both CC pins
(a sink); USB-A gear behind an OTG adapter does not care, and the DN2 is self-powered (config attribute 0xC0, 6 mA) [D: docs/usb.md; usb-fs-audio.md l.0x000]. So **5 V is fed to the XIAO's 5V pad from outside (or a powered hub is
used), and the DAC's VIN taps the same pad**. The warning stands: never feed that pad with a computer on the USB port [D].
For the Super Mini: the DN2 is attached the same way [I]; whether its 5V pad is joined to VBUS (directly, or through a Schottky diode that would stop external 5 V reaching the DN2's VBUS), whether it has 5.1 k on CC, and what the
pad can supply for the DAC (VIN current is the headphone driver + the DAC's own regulator, not measured) are **[O] one multimeter session**. A powered hub in between solves VBUS for either board; it costs 2 host pipes
(6 of 8 with the DN2 alone, `dn2_audio_fits` [D]). Host-pipe budget with the Launchpad: the Launchpad wins and the audio is closed while one is attached [D: docs/usb.md], so **the cue box with a Launchpad needs the hub-less 7-pipe case or the Launchpad released**: the DAC and
the Launchpad cannot both run today [D]. That is a decision for the User (section 7).

**`JK_DN2_DAC`** next to `JK_DN2_AUDIO` in `usb_host_mode.h` [D: where JK_DN2_AUDIO lives]: `#ifndef JK_DN2_DAC / #define JK_DN2_DAC 1`, with `#if JK_DN2_DAC && !JK_DN2_AUDIO / #error`.
0 = the old behaviour byte for byte: no new board fields, no new files in the build (`#if` around the CMake source list), `usb_uac_host.c` unchanged, no `dacvol` setting. 1 on a board with `dac = 0` (LCD-2, mini 2.2) does nothing at run time.
On a XIAO without the DAC attached, the I2C probe of 0x18 gets no ACK and the DAC code stays off (no I2S, no task) [I: to be built so].

## 6. Staged build plan

Rules followed (this project's CLAUDE.local.md and the global rules): single-line commands, `nice -n 19`, scratch in `worktrees/dn2dac-scratch`, no push, **no full test suite on a branch**: each stage runs only its own new test and
the compile of the boards it touches; the one full run happens after the merge on `main`. Nothing flashes the User's hardware; the User flashes (`jank.bin` to the drive) and does the bench steps.

| stage | content | proof | hours [I] |
|---|---|---|---|
| S0 | board fields, `supermini` entry, Kconfig choice, `sdkconfig.supermini`, `build.sh` case, `JK_DN2_DAC` flag. **S0-lite done 2026-12-10 for the N16R8** (fields + flag, plus `dac_mclk_low`; no Super Mini, no XIAO DAC) | compile both boards (below) | 2 |
| S1 | `core/jank_tlvdac.[ch]`: init / mute / volume op lists as pure functions; `tests/test_tlvdac.c` with a fake I2C bus: page register written only on change; order (HP power 1.31 before DAC power 0.63; unmute last); route is 0x44 never 0x88; digital volume regs 0x41 / 0x42 only ever 0; PLL registers equal TI Table 6-28; every register address is in TI's map | host test | 3 |
| S2 | `core/jank_dacvol.[ch]`: the curve; test: 0 -> mute, 127 -> `ceil`, monotone over 0..127, never beyond code 116, `ceil` clamps | host test | 1.5 |
| S3 | `core/jank_dacring.[ch]`: the stereo int32 ring, the trim controller (A), underrun fade, overrun drop; test with a simulated +-100 ppm drift over 10 min of 1 ms bursts (48 / 49 frames): fill stays in range, trims per second, no overflow, bit-exact passthrough when the fill is on target | host test | 4 |
| S4 | `firmware/main/dn2dac.c`: I2S std TX, I2C probe + sequence executor, the task; `usb_uac_host.c`: the raw-frame tap before `jp_to_mono16`, the XIAO start of the client when `dac` is set, the work struct only when the tracker runs. **Done 2026-12-10 for the N16R8** (section 1.4): the client starts when the DAC answers, not on the XIAO | ESP-IDF compile of the auto image (done; `JANK_DN2_DAC=0` builds the old image) | 5 |
| S5 | volume path: `dacvol` setting, `jlapp_mixer_wanted`, the hook in `usb_lp.c`; test: `jdv_pick` and the want-mixer rule (extend `tests/test_lpmix.c` / `test_dn2live.c` only where touched) | host test | 2 |
| S6 | docs (`docs/boards.md`, `docs/usb.md`, this file made true), `status` fields (`dac=`, `dac_fill`, `dac_trim`, `dac_under`), review | compile | 2 |

Compile check (the real ESP-IDF build, as briefed): `JANK_SCRATCH=/Users/mots/GitHub/jank/worktrees/jank-scratch JANK_VARIANT=dn2dac JANK_JOBS=3 nice -n 19 scripts/build.sh xiao`, and for the Super Mini
`JANK_SCRATCH=... JANK_VARIANT=dn2dac-sm JANK_JOBS=3 JANK_EXTRA_DEFAULTS="sdkconfig.fh4r2;sdkconfig.supermini" nice -n 19 scripts/build.sh xiao` until `build.sh` knows the name (the variant gets its own build folder and sdkconfig, so it does not
disturb other sessions' builds [D: build.sh]). Check load and memory first ([D: the global rule]); a build is one `ninja -j3`.

**Can only be proven on hardware** (the User's bench; each a short session): H1 DAC alone: I2C ACK at 0x18, a generated tone, both channels, analog volume sweep audible and monotone, mute silent (1 h). H2 the DN2's stream audible,
which also tests the unmeasured full-speed path [D: "Not measured on a unit"] (1 h). H3 drift: ring fill and trims per minute over 30 min (30 min). H4 pops: power-up, mute / unmute, stream stop, DN2 unplug, with the chosen step-14 value (1 h).
H5 RAM: `hostdiag_mem` and a claim with Launchpad + DN2 + hub, XIAO and Super Mini (1 h). H6 CPU and load while Wi-Fi is on (30 min). H7 the Super Mini's USB-C: VBUS, CC, 5V pad (multimeter, 30 min). H8 the main-volume question c3 (30 min).
Roughly 6 h of the User's bench time [I].

Total Claude work: about 20 h across S0-S6 [I]; S1-S3 are independent and can run in any order; S4 needs S0-S3; S5 needs S2 and S4's `dn2dac_set_level`.

## 7. Open questions for the User

1. **Launchpad and DAC at once?** Today the Launchpad wins and closes the DN2's audio [D]; a cue box that also has the Launchpad needs the DN2's audio to win, or the DN2's MIDI moved to DIN [DW cue-usb-jank.md]. Which device wins?
2. **Volume source**: a1 (LEVEL of one track, default track 16) as recommended, or also a2 (CC 95), or a jank-side fader? Which track number?
3. **Loudest allowed gain** (`ceil`): 0 dB, -6 dB or the codec's +9 dB driver PGA for quiet headphones? Start-up volume?
4. **XIAO RAM**: if H5 shows the claim fails with the DAC code in (257), is it acceptable to drop the Launchpad's lights / the live-control extras on the DAC build, or to make the DAC a build of its own?
5. **Pads for SCL / RST on the XIAO**: D5 / D4 (GPIO6 / GPIO5) as proposed, which excludes the UI bench; or keep the UI bench and move the DAC to D3 / D2 (GPIO4 / GPIO3, a strapping pin: not recommended)?
6. **Super Mini facts**: the maker's pinout (is the 5V pad VBUS? the LED pin? TX / RX pads?), and are MCLK and SPK- to be cut from the DAC header?
7. **Quality bar for rate matching**: accept A (one interpolated frame a second or so) first, or build the 32-bit cubic resampler straight away?
8. **Pop**: accept a ~1.2 s power-up ramp (step 14) for no thump, or a shorter one?
9. Does the Super Mini join the auto build (flash-size probe) or stay a separate `sdkconfig.supermini` build?

## Sources not read, and what to look up

- The Digitone II MIDI implementation (CC / NRPN list and the MIDI output settings) is **not in either repository** [D: grep of dn2-wishes docs]: Elektron's Digitone II User Manual, appendix "MIDI", and SETTINGS > MIDI CONFIG > PORT CONFIG.
- Where the DN2 stores its MAIN VOLUME (for option b): not in dn2-wishes docs [D: grep]; it would come from the ColdFire disassembly (`scratch/filter-pages/locks/main112.dis` in dn2-wishes).
- The Super Mini's maker datasheet / schematic, and the ESP32-S3 data sheet's strapping and GPIO tables (quoted here from memory, marked [I]).
