# USB

An S3 build is one USB device with three functions: a network adapter (CDC-NCM), a MIDI port called Jank, and a drive
(label JANK) holding `jank.html`, the control page, and taking firmware updates. The drive is made up by the firmware: a
FAT16 volume of 4 MB that is stored nowhere (`core/jank_vdrive.h`, `main/drive.c`).

- **No serial port.** The S3 has 5 IN endpoints including EP0; NCM takes 2, MIDI 1 and the drive 1. The control line
  goes as SysEx on the MIDI port instead (`core/jank_sysex.h`: `F0 7D 'J' 'K'`, 7-bit text, `F7`, 30 characters a
  frame).
- **USB ETH, the network adapter's switch** (`set usbnet on|off`, default on; the USB ETH screen of the device, the Digitone's menu and the
  Manager page). The adapter is in the USB description the computer reads when it enumerates the unit, and TinyUSB (esp_tinyusb) takes that
  description once, at `tinyusb_driver_install`: so the switch is read at each start (`usb.c`: `CONFIG_DESC_NET` / `CONFIG_DESC_NONET`) and a
  change is applied by a restart, as the USB role is. With USB ETH off the computer sees MIDI, the audio device and the drive only (their
  interfaces number from 0, the endpoints stay), `tinyusb_net_init` is not called and the bridge sends nothing to the computer's network. The
  USB MIDI, audio and drive interfaces are the same before and after; no switch at run time without a re-enumeration, which is the restart.
  `status` says `usbnet_state=off|waiting|up|host|restart`: `waiting` until a frame comes from the computer (TinyUSB's NCM driver never calls `tud_network_init_cb`: measured),
  `host` when the unit is a USB host (no computer, no adapter), `restart` when the switch was changed and the restart has not happened.
- **Clock to the computer.** The timer interrupt that writes the UART also queues the bytes for USB; a task hands them
  to TinyUSB, which cannot be called from an interrupt.
- **USB ID.** Espressif's VID with a made-up PID, `0x4A4B`: fine on one's own desk, not for distribution.

## Updating: copy jank.bin onto the drive

No button, no download mode, no tool, and no eject needed. The first install of an OTA build still needs download mode
once (it changes the partition table and the bootloader; see [boards.md](boards.md), "Flashing"); after that:

1. Copy the app image (`jank.bin`, from `scripts/build.sh xiao`: `$JANK_SCRATCH/build-xiao/jank.bin`) onto the JANK drive.
2. The stick takes it **as it lands**: the file's first sector is an ESP32-S3 app image header, so from there each sector
   the computer writes goes straight into the spare app slot (each 4 KB flash page erased before its first write). Once
   every byte of the image is in (the length comes from the image's own segment headers), `esp_ota_set_boot_partition`
   checks it (`esp_image_verify`: segments, checksum, SHA-256) and picks it for the next start.
3. The stick restarts when the computer has been quiet for 1.5 s (it writes the file's directory entry and FAT just after
   the data), at the latest 10 s after the image was whole, or at once on an eject. The drive comes back with `jank.html`
   and `UPDATE.TXT`, which says what happened (and `PANIC.TXT` after a panic, see `docs/firmware.md`). macOS may complain that the drive was not ejected: it was pulled while
   mounted, as with any UF2 board.

Refused, with the reason in `UPDATE.TXT` after a restart and the old firmware still running: an image bigger than the slot
or with a header the loader refuses, a failed check, a copy cut short and then ejected. Refused **without** a restart (the
reason only in the control line's `drive` answer), because a restart then would cost something: the running image not
confirmed yet (the bootloader would roll it back; see Rollback: after an update, wait until it has talked to a computer for
20 s), or an update over MIDI going on (it would be cut off). The drive and an update over MIDI never write the spare slot
at once: each takes it under a lock (`slot_take`). A copy started again over a cancelled one starts afresh.
A file that is not an image (notes, the macOS `._` files, `.fseventsd`) is kept in RAM while the drive is mounted, so the
computer reads back what it wrote; nothing of it survives a restart.

**Why made up, not a FAT on flash.** The board's ESP32-S3FH4R2 has 4 MB of flash: two 1.6 MB app slots leave no room for a
drive that could hold a 1.2 MB file before it is installed (`firmware/partitions_fh4r2.csv`). Streaming into the slot needs
no room at all, and a drive that is not stored cannot be corrupted. The XIAO runs the same code; its table's 2 MB
`storage` partition is no longer used.

**How the file is found.** The volume's free space is one run of clusters, and hosts give a new file free clusters in order,
so the image's byte k is in sector (start + k / 512), start being the sector its header came in. Sectors may come in any
order after the header; up to 64 that come before it are kept and moved into the slot when it comes. A host that splits
the file into pieces far apart would fail the SHA-256 check (refused, nothing broken). TinyUSB's mass storage callbacks
are the drive's own (`main/drive.c`); esp_tinyusb's are made weak by `third_party/esp_tinyusb-msc-weak.patch`. Flash
writes run in TinyUSB's task: USB waits out each page erase (tens of ms; how long a whole copy takes is not measured).
Host tests: `tests/test_vdrive.c` reads the volume as a FAT16 reader and copies images onto it in the orders hosts write.

### Rollback

A new image starts "pending verify". The old one comes back at the next reset, of any kind, unless the new one confirms
itself with `esp_ota_mark_app_valid_cancel_rollback()`. It does that (`main/ota.c`, `valid_task`) once the computer has
configured the USB device, has spoken on the MIDI control line (`scripts/ota.py`'s `get` after an update, or the page's
Connect), the control task has gone round once after that, and the image has run 20 s. Not confirmed within 120 s: it
restarts into the old image. So after a drive update, open the page and press Connect within two minutes (any line from
the computer on the control line does it). A crash or a power cut before that
puts the old image back. A start as USB host does not confirm it either: `ota.c` restarts into the old image after 120 s,
so confirm a new image from a computer before setting `usb host`. The confirm itself writes flash: while the session plays it waits until it
stops, and once its conditions are met the 120 s deadline no longer applies.

## Updating over USB MIDI (optional)

`scripts/ota.py` sends the image over the control line instead; no drive needed.

```
python scripts/ota.py [path/to/jank.bin]        # python-rtmidi; --check only looks at the image
```

It finds the MIDI port named exactly `jank`, reads `get`, sends the image, waits for the stick to restart and prints `get`
again. Protocol (core/jank_ota.h), one line each, answered with `ok ..` or `err <name> <offset>`:

```
ota begin <size> <crc32 hex>       -> ok 0 120           the image's size and zlib CRC-32; 120 = bytes per chunk
ota d <offset> <crc32 hex> <b64>   -> ok <next offset>   a chunk, its own CRC-32, base64 (7-bit safe, no control characters)
ota end                            -> ok                 size and CRC checked, esp_ota_end, new boot slot, restart
ota abort                          -> ok
```

One chunk at a time, each acknowledged; a lost or damaged chunk is sent again from the offset the stick names (`err gap`,
`err crc`); a chunk below the expected offset is an old one sent again and is not written twice. A transfer is dropped after
20 s of silence. Expected speed (a guess, not measured): 5 to 10 ms a chunk, 12 to 24 KB/s, 40 to 70 s for 0.9 MB. Base64
costs 25 % (8-to-7 packing would cost 12.5 %, but its bytes would include the line end).
Flash writes run in the control task; a sector erase stalls the CPU for tens of milliseconds, during which the clock's timer
interrupt (IRAM) goes on but the clock bytes reach USB late: do not update during a performance.
Beat-follow bench build only: the device is also a UAC2 speaker, an OUT endpoint, see [beat.md](beat.md).

## The EP0 SETUP crash (found with the panic recorder)

About one in three first boots of a new image, the Jank panicked 450 ms after boot and the update rolled back. `diag` after
the rollback showed `panic_task=IDLE0`, `panic_msg=LoadProhibited`, `panic_cause=28`, `panic_vaddr=0x00000000`, `panic_pc` in the ROM and
`panic_a0=0x82032ec5` (windowed ABI: the top two bits of a0 are the window increment, the address is `0x42032ec5`). addr2line of that
address on the elf of the flashed image gave `dcd_event_setup_received` inlined by `handle_epout_dma` (`dcd_dwc2.c`, the `setup_phase_done`
branch): the USB interrupt reading the SETUP packet through a null pointer. The branch takes the pointer from `DOEPDMA0 - 8` ("the
last valid SETUP data", programming guide 9.1.2.1) and copies 8 bytes from it. With `DOEPDMA0` = 8 (the pointer never armed with the setup
buffer when the host's first SETUP after a bus reset arrived, which is when a host re-enumerates a restarted Jank) that is address 0.
Only the timing of the host decides, so it is intermittent.

`third_party/esp_tinyusb-dwc2-setup-guard.patch` (applied by `scripts/patch_tinyusb.sh`) checks that the pointer lies inside the
setup buffer; if not it drops the event, calls `dma_setup_prepare` and returns. The host then repeats its request (a lost SETUP is
retried by the host). Not proven on the Jank: the cause of the stale pointer is read from the code, the crash is intermittent, and only
several first flashes in a row show that it is gone. The slave (FIFO) path has no such pointer (it reads the setup buffer itself), so it
is not patched. The decode recipe is in docs/firmware.md ("Decoding an address").

## Host mode

The setting `usb` (`set usb device|host`, the menu's USB: DEVICE / HOST later; stored, default `device`) chooses.
**DEVICE**: always a device, as above. **HOST**: Jank hosts self-powered USB gear:

- **MIDI**: the clock (the same ticks, starts on the bar line and stops as MIDI OUT) to every USB-MIDI device's first
  MIDI OUT port, up to 4, through a hub too (`main/usb_midi_host.c`).
- **Audio**: the first device with a 44.1 or 48 kHz PCM stream (UAC 1.0 or 2.0, 16 or 24 bits, mono to 8 channels) goes
  to the beat tracker, mixed to mono ((L + R) / 2) and resampled to 44.1 kHz (`main/usb_uac_host.c`, `core/jank_uacdesc.c`,
  `core/jank_pcm.c`). The tracker sees it as it sees the computer's stream: same ring, same `beat_latency`.
- **The Digitone II's audio** (`JK_DN2_AUDIO`, `main/usb_host_mode.h`, default 1; 0 = the old behaviour, a Digitone is a MIDI device only). With
  dn2-wishes' full-speed USB AUDIO/MIDI configuration (iso IN 392 bytes; the stock high-speed one, 56, fits nothing at full speed) the same audio
  path streams the Digitone's capture stream (interface 2, alternate setting 1). The trigger is the configuration itself: `ju_choose` finds a
  stream in range. **The Launchpad wins** (the User, 2026-11-29): the audio is opened only while no Launchpad is attached
  (`usb_midi_host_launchpads`); a Launchpad that comes while it streams closes the stream first (logged `Launchpad attached, the Digitone's audio
  is closed`), then its claim goes ahead (up to 0.4 s later; a claim that still finds no pipe is tried again as before). The audio is opened again
  only when the Digitone is enumerated again (replug it, or restart the host): a Launchpad leaving does not start it. Channels (of the
  controller's 8): control + MIDI OUT + MIDI IN + the iso IN = 4 with the Digitone alone, 6 behind a hub (`dn2_audio_fits`, `usb_uac_host.c`).
  Not measured on a unit. That count predates the shared control channels (below) and still counts each control pipe.
- `status` says `usb_role`, `usb_cc` (what the cable has: `device`, `host` for a computer or a charger, `none`;
  `nochip` on the XIAO), `usb_dev=<name>,midi+audio` for each device, `usb_audio=<rate>/<channels>/<bits>`.

Where the role comes from (`core/jank_usbrole.c`, host-tested):
- **XIAO, N16R8** (no CC chip): with HOST it starts as host at once (a hub gets its first attempt from the first moment). A host run with no
  device on the port after 10 s restarts into a short device window (3 s): a computer on the cable configures the device stack and keeps it,
  otherwise it goes back to the host and tries again. After 3 such rounds the host stays, so a unit with nothing on USB does not restart for
  ever. A device seen on the host port keeps the host stack. The first computer connection after a power-on can therefore take up to about
  10 s. The rounds wait while a new image is not confirmed yet (a restart rolls it back). `set usb device` from a computer brings it back.
  **Until the role has been chosen** (`set usb device|host`, `scripts/ctl.py`, or the menu on a board that has one) **a XIAO acts as
  HOST**: it has no menu and the control page cannot change the role (it restarts the device), so otherwise no one could host with it.
  A computer on the cable still wins (it configures the device in a device window), and a power cycle always starts as a host first. The
  choice is stored apart (key `usbset`, `usb_set` in `core/jank_core.h`); `get` still says `usb=device` until then and `status` says
  what runs (`usb_role`). `set usb device` is a choice: never host. Boards with a port chip (the mini 2.2, the Jank) keep it
  explicit, since HOST there also drives their host port (`jur_effective_setting`, `core/jank_usbrole.c`).
- **Jank mini 2.2, battery order** (TUSB320LI, `main/usbport_tusb320.c`): a device on the cable -> the host stack and
  the 5 V signal (pump, then HOST_EN); a computer or a charger -> HOST_EN low at once and the device stack; nothing -> the
  host stack, waiting. Against another dual-role port (a USB-C laptop, tablet or power bank) Jank takes the sink side
  (Try.SNK), so a computer always gets the control line. A different stack is a restart (about a second; the clock stops
  for it); a stack runs at least 3 s before the next one. The setting DEVICE keeps the port a sink: never 5 V, the charger
  always charges. The usb order (no TUSB320) behaves as the XIAO.
- **Jank** (lcd2 board, `main/usbport_jank.c`, `core/jank_usbhost.c`, host-tested in `tests/test_usbhost.c`): no
  CC chip. **Set to HOST (2026-12-11), the LCD-2's own USB-C follows the XIAO's rules** (`port_rules`, `main/usbrole.c`): the
  host stack first, a device seen keeps it, device windows let a computer in. A USB hub sends 5 V up its upstream cable (a bare
  XIAO lives on it); on that socket the port's rule took it for a computer and made the unit a device: jank and the Digitone
  II on the hub both devices, nothing seen, while an N16R8 on the same hub hosted. HOST_EN (the DEVICE socket's signal) is then never raised. The rules below are
  the port's, and apply with the setting DEVICE. **A computer or a charger on the LCD-2's own USB-C (VBUS sense, GPIO10,
  high) always wins**: the device stack, HOST_EN low. Only with the setting HOST and VBUS sense low does the board act as a host on the OUT port (J4, TO DEVICE):
  HOST_EN (GPIO17) high puts a 680 ohm "5 V present" signal and Rp 56 k on J4's VBUS / CC, no power (bus-powered gear needs
  its own supply or a powered hub). Gear on J4 cannot be seen without a CC chip, so the host stack simply waits with the
  signal on. The rules, in this order of importance:
  - HOST_EN is low from the first line of boot (`power_early_init`), in `open()` again, on every `vbus_on(0)`, on a change of
    the setting to DEVICE, and in a shutdown handler before any restart.
  - HOST_EN **falls in the same step** in which VBUS sense reads high (steps are 20 ms), with no debounce.
  - HOST_EN **rises only** with all of: the setting HOST; VBUS sense low without a break for 500 ms (`JUH_DEBOUNCE_MS`); the
    5 V rail (V5_EN) on for 100 ms (`JUH_V5_SETTLE_MS`, counted from the HAL's `open()`); the role core asking for it.
    A flapping VBUS cannot chatter it: at most one rise per quiet 500 ms, and a rise needs 500 ms of calm first.
  - A start with VBUS high is a device; one with VBUS low starts the host stack (setting HOST), HOST_EN rising 500 ms after
    the start. A computer plugged in while hosting: HOST_EN down at once, then the role core restarts into the device stack
    (at least 3 s after the last start). Unplugged: after 500 ms the role core restarts into the host stack.
  - `status` shows `usb_cc` `host` for "a computer or a charger" and `device` for "nothing there" (the name is the port
    chip's vocabulary; this board has no chip).
  - A pin that reads wrong: VBUS sense stuck high or floating high: the board stays a device, HOST_EN low. Stuck low (a wrong
    pin map) with a computer plugged in: HOST_EN could rise; it is the 680 ohm signal onto J4 only (nothing of ours drives
    the LCD-2's VBUS: J1's VBUS and CC are open), but the host stack would then share D+ / D- with the computer. HOST_EN
    itself on a wrong pin is a different pin: R91 and the LCD-2's R6 hold the real one low.
- The port chip sits behind a small HAL (`main/usbport.h`: attach state and orientation, set role, prepare and switch
  VBUS out): another chip (a power-bank IC with its own role logic) is another file, the role logic stays as it is.

`set source auto|line|usb` (AUDIO > SOURCE, stored, default `auto`): AUTO hears the line in when a plug is in, else USB
audio when a stream is open (the computer's in device mode, the hosted device's in host mode). The line in goes to the
tracker on boards with one (docs/linein.md; the XIAO only with its bench option). Host mode has no network adapter, drive or USB control
line.

Jank does not switch power to the device. On a bare XIAO the 5V pin is the USB-C socket's VBUS with nothing between
them (v1.2 schematic), so 5 V on that pin powers the device, or a powered hub does. The XIAO presents 5.1 k on both CC
pins (a sink): USB-A gear behind an adapter does not care; USB-C gear plugged straight in may not power up.

**Never feed a bare XIAO's 5V pin with a computer on its USB port**: nothing separates the two supplies. The PCB adds an
ideal diode and a firmware cut for this (`hardware/pcb/README.md`, "The power path"); that cut is not in the firmware
yet.

## Host channels (ESP-IDF patch)

The S3's USB controller has 8 host channels. ESP-IDF's host driver (`components/usb/hcd_dwc.c`) gives every pipe one from
`hcd_pipe_alloc` to `hcd_pipe_free`, so a device's control pipe (EP0) holds one for as long as the device is attached, used
or not. A hub, a Launchpad X and a Digitone II with its audio are 9 pipes: hub control + interrupt IN, Launchpad control +
MIDI OUT + MIDI IN, Digitone control + MIDI OUT + MIDI IN + iso audio IN. One too many.

`third_party/idf-usb-shared-ctrl-chan.patch` changes that for control pipes only: a control pipe takes a channel right
before one of its transfers starts and gives it back when none of its transfers runs any more. A control transfer that finds
every channel taken stays queued (no error) and starts as soon as a channel is given back or a pipe is freed, oldest first.
Endpoint characteristics changed while a control pipe has no channel (the address and the packet size set during enumeration)
are kept and applied when it takes one. The other pipes keep a channel for their whole life as before, at most 7 of the 8 (one
always stays for control transfers); a non-control pipe opened while control transfers hold the rest waits up to 100 ms for one
of them to end, then fails as before (`ESP_ERR_NOT_SUPPORTED`). The 9 pipes above: 6 held, 2 for the 3 control pipes.

`scripts/patch_idf_usb.sh` (run by `scripts/build.sh`) copies ESP-IDF's `components/usb` to `third_party/usb` in the build's
tree and applies the patch there; `firmware/CMakeLists.txt` adds that folder as `EXTRA_COMPONENT_DIRS`, and a component of the
same name there takes the place of ESP-IDF's own. ESP-IDF itself is never edited. The patch is made against ESP-IDF v5.5.6
and the script stops the build on any other version: a new ESP-IDF means making the patch again (diff a patched copy of
`hcd_dwc.c` against the new one). Host test: `tests/test_hcd_ctrlchan.c` compiles the patched `hcd_dwc.c` over a simulated
controller (`tests/hcd_ctrlchan/`) and walks every path (take, give back, wait, halt, flush, clear, STALL, address and packet
size updates, pipe free, port reset, disconnect). Not measured on a unit yet; the Launchpad rule above is unchanged.
