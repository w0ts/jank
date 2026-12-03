# WI-FI and JANK as two settings (design; jank stage 1 built on claude/netsplit, still exclusive in the radio)

The User (2026-12-02): "split basically wifi and jank as two pages/settings", both able to be ON together, on jank, the FM-1
(Optimist) and the Digitone's jank menu. Today there is ONE mode: jank `enum jk_net {JANK, WIFI}` (`core/jank_core.h`), the FM-1's
`wn_st.mode` (OFF, AUTO, MAN, AP, AP_MAN, JANK...). This file is the contract the jank, FM-1 and Wishes work builds against.
Read from the code by three read-only reports (jank radio, FM-1 radio, the Digitone side); nothing is measured on hardware yet.

## The one fact that shapes it

One radio, one channel at a time. MODE WIFI joins a router (locked to its channel); MODE JANK sends raw group frames on channel
1, 6 or 11 (GROUP 1,4,7 on 1; 2,5,8 on 6; 3,6,9 on 11). Both ON together is possible only on **one shared channel**.

## The two settings (same words on every device)

| | WI-FI | JANK |
|---|---|---|
| switch | ON / OFF | ON / OFF |
| what | MODE: router (client) / own network (AP) / setup; network name, password, scan; state, IP | GROUP 1..9, peers heard; state, with the reason when it waits |
| stored | its own switch and its settings | its own switch and the group |

- **Both ON** only with WI-FI in router mode. Own network (AP) and setup stay exclusive of JANK in this version.
- **The channel rule (the safe one).** JANK ON beside WI-FI ON runs only while the router's channel is 1, 6 or 11 **and** is the group's
  channel. Otherwise JANK shows its reason on its page ("ROUTER ON CH 4: GROUP NEEDS 1/6/11"), keeps its saved group, and the station is
  never touched (the router is the harder link to restore). While joined, the GROUP choice offers only groups on the router's channel.
- **No channel hopping while WI-FI is joined or joining**: no group scan, no auto sweep (the stick's 5 s sweep), no saved-network scan
  that would leave the group's channel; JANK pauses while WI-FI scans or reconnects and says WAITING.
- **Old settings keep working.** jank control line: `set net jank` = JANK on + WI-FI off, `set net wifi` = WI-FI on + JANK off (the
  old exclusive behaviour); `get` prints the new keys (`wifi`, `jank`) and still `net=` (wifi when WI-FI is on). FM-1: an old record's
  mode JANK = JANK on, WI-FI off. On-air names stay: `fm1-jam`, BSSID `02:66:6D:31:6A:GROUP`, open frames, 1 Mb/s, no beacon.

## Pages

- **Device menu (jank OLED / LCD):** NETWORK becomes two screens, WI-FI and JANK, LEFT / RIGHT between them (`core/jank_oled_menu.c`,
  `ui/oled.js`, `core/jank_oled_text.c`). FM-1: SYSTEM > WI-FI splits into SYSTEM > WI-FI and SYSTEM > JANK (`op_wifi.c`, the MODE knob
  of six steps becomes two ON/OFF knobs and the rest).
- **Digitone (SETTINGS > JANK):** no DN2 change: the DN2 draws only the one page jank pushes (cmd 62); per page 7 lines, 31 characters
  at most (fewer fit), line 0 may be a title; jank owns the navigation. Each screen must fit one page (Wishes: csrc/livectl/jank.c).
- **Manager page (`site/src/jank.html`):** the one network box becomes two boxes (WI-FI, JANK), each with its switch.
- **Control line:** keys `set wifi on|off`, `set jank on|off`, existing `set group`, `set ssid`, `set pass`, `forget`.

## Radio work (the hard part, per device)

- **jank (ESP32-S3).** One radio start (init and mode once; today `radio_start` and `radio_start_network` each do it, `bridge.c:588-606`).
  `esp_wifi_80211_tx` must pass `en_sys_seq = true` once associated (`radio.c:300`), the MAC stays the radio's own while associated, the
  promiscuous callback must tolerate the router's frames (`jk_air_is_group` already drops non-group ones), two Link peers (one per side,
  `core/jank_peer.c`). ~20 places read `s_on_network` (list in the jank report): split them by destination. **Open and closed-source:**
  whether the driver accepts a frame with ToDS=FromDS=0 while associated (`ieee80211_raw_frame_sanity_check`, no C source): needs a probe.
- **FM-1 (JieLi + Ralink-style MAC).** One STA MAC, per-frame WCID (JANK 8 unkeyed, station 1 keyed), so the TX paths do not clash. The
  RX filter must be the station's **without** DROP_NOT_MYBSS (only one BSSID register); `jn_heard` already filters groups in software.
  `jn_start` clears the station's keys (`wifi_own.c:668`): must not. Two `wifi_ip` instances (station DHCP vs 169.254 group): the largest
  change. RAM is tight (about 1.5 KB left on a BT build): measure with `make costs-all`. Link has ONE node today (`link_own.c`).

## Stages

0. **Probes (need the User's OK to flash a board):** jank joined to a router on 1/6/11: one group frame with `en_sys_seq=true` and its
   own MAC, heard by an FM-1 or a second jank. FM-1 station joined, JANK frames sent and heard, filter without bit 8. If a probe fails
   the both-at-once part changes (a second interface adds a beacon on the air); the split of the two pages and switches still stands.
1. **Settings, pages, control line, Manager, Digitone screens**, still exclusive in the radio (turning one ON turns the other OFF until
   stage 2). Safe to merge on its own; jank and FM-1 in parallel, Wishes tests that each screen fits the Digitone's page.
2. **Both ON** on each device behind the probes' results, then a hardware run: both ON, a group of two units, Link on the router.

## Stage 0 result (measured 2026-12-02: jank Jank_6DE0 and an FM-1, both joined to the same router on channel 1)

- **jank:** `esp_wifi_80211_tx` with `en_sys_seq = true`, the radio's own MAC as addr2 and ToDS = FromDS = 0 is **accepted (return 0) while
  joined** and the frame goes on the air; promiscuous receive works beside the association (67,000 frames seen, the router link stayed up).
- **FM-1:** with the station's RX filter (no DROP_NOT_MYBSS) and the keys kept, group frames (WCID 8) went out with no error while the
  station stayed joined, and its router link showed lost 0.
- **Both directions on the air:** after both were on the same channel, the FM-1 heard 25 of the jank's frames and the jank heard 29 of the
  FM-1's (about one a second each way); the jank's router link stayed at -53 dBm, the FM-1's at -52 dBm, lost 0.
- **The channel matters, as designed:** with the FM-1 on a different access point of the same network (channel 11, the jank on 1) both counters
  stayed at 0. A network of several access points does not keep two units on one channel: the FM-1 joins the strongest access point it
  sees (it landed on 11 until it was made to rejoin), so the lock rule and the LOCK frame have a real job.
- **Not measured:** a sustained load, unicast acknowledgements while associated, power save, roaming, other group units (the stick),
  the real jank group's Link traffic. So stage 2 can go ahead on the radio side, with those as its hardware checks.

## Stage 2 hardware result (measured 2026-12-02 at home: jank-FB58 on image a61f5b0a, an FM-1 on stage 2 firmware, both WI-FI ON + JANK ON, router `mots`, group 1)

- **Both on, one channel:** both joined the same access point of `mots` (channel 6; the network also has an access point on channel 1, so the
  channel was checked before the run). The jank reports `radio=both`, `radio_channel=6`, `radio_joined=1`; the FM-1 `jank ch 6 tx 20323 err 0`.
- **Heard each way:** jank `lock_tx` 690 and `lock_rx` 65 (it hears the FM-1's LOCK frames), `peers=1`; FM-1 `peer ... data 189` with `kept` 25386.
  Both router links stayed up: the jank at -66 dBm with `wifi=1` and its Link running (`link_peers=2`, `link_no_route=2`), the FM-1 at -57 dBm with `lost 0`.
- **Found by the run, fixed:** (1) a change of the JANK switch alone was never saved (it lies beyond the 130 stored bytes and `jk_cfg_stored_differs`
  did not compare it): fixed in `9023f30`, with a test; (2) a unit restarted before its new image is confirmed goes back to the old image (the
  probation rule): update over Wi-Fi (which confirms) or keep the computer talking to it for 25 s before any restart.
- **Not measured yet:** Link across the three legs with a Link app on each (Live on the computer over USB, one on the router, the FM-1 on the group),
  JANK waiting when the router goes away and coming back, a JANK-only unit following a lock to another channel, sustained load, unicast ACK, roaming.

## Four units, both on (measured 2026-12-03, BeCentral, channel 1 and 11, four units plugged into one Mac with USB ETH on)

- **Found:** a unit joined to the router does not acknowledge the group's unicast frames. Each was resent to the retry limit at 1 Mbps (95 % of what
  a unit heard were repeats with the Retry bit), the Wi-Fi driver's queue stayed full and refused both the air frames and the router's frames
  (`ESP_ERR_NO_MEM`). One unit never got its DHCP address (40 DISCOVERs, 0 offers, 27 refused by the driver; with JANK off it got one in one
  round), so its Link was not on the router; the page showed Link flipping between 2 peers and none.
- **Fixed:** with both on, a unicast to a jank address goes out group-addressed (docs/air.md). After it, all four: an address at the first
  DHCP round, 3 Link peers held for 60 s, the Link clock settled, 0 refused frames on the air and the router legs.
- `diag` now says `air_tx`, `air_tx_fail`, `air_tx_err`, `net_tx_err`, `net_rx`, `net_tx`, `net_tx_fail`, `dhcp_state` and
  `dhcp=discover,request,offer,ack,nak,other`.

## Decisions (the User, 2026-12-02)

1. **Link: the legs are JOINED** (the User, 2026-12-02, replaces "one peer on each network, no bridging"). When the three legs are up at
   once (the computer over the USB network = "eth", the router over WI-FI, the JANK group), they are ONE Link session across all three.
   Mechanism (built in stage 2, host-tested in `tests/test_legs.c`): no layer-2 bridge to the router (a station link carries only its own MAC and
   would loop with the computer), and no relay either. `core/jank_peer.c` stays ONE Link node, with an address on each leg: the group's air and the
   computer's USB network share the link-local address (they are bridged, as in MODE JANK), the router leg has its own (`jp_set_router`). The node's
   state message ends with its measurement endpoint, rewritten per leg; a unicast reply leaves from the address of the leg the asker is on. A peer on
   any leg joins the node's session, and a tempo or start changed on one leg is broadcast on all of them by the node's own rules, so nothing is
   forwarded, nothing can loop and no loop guard is needed. This replaces the relay of the first proposal (a peer per leg, forwarding with a hash
   cache): its forwarded datagrams would have needed a NAT for the unicast measurements, and cost about 7 KB; this costs 520 bytes. The diagnostics
   service and DHCP stay per leg.
2. **Own network (AP) and setup are excluded from JANK** in this version: choosing one turns JANK off and says why.
3. **A router on another channel: the group is forced onto the router's channel**, whatever it is (not only 1, 6, 11), and the unit
   sends a **LOCK frame**: a special frame with a bit saying "this unit is locked on this channel", so other units come to it (join
   its session) instead of expecting it to move. This replaces "refuse JANK" in the channel rule above: JANK ON + WI-FI ON always
   runs, on the router's channel; the group number then names the session, not the channel. **Open and risky:** today's units (the
   stick, the FM-1) scan 1, 6, 11 only, so a lock on any other channel is not found by them; the LOCK frame's format (an extra frame
   type that old units drop harmlessly, so no old unit breaks) and a wider scan for units that know it are to be specified by the
   two device workers together in stage 1, as a short addendum to this file, before any radio code.
4. **Probes: go.** One jank and one FM-1 with a debug probe image each (never merged). Claude builds them and says which boards
   and image ids; no board is flashed while another writer may be on it.

## Work split

- jank worker: this branch (`claude/netsplit`, worktree `worktrees/netsplit`): stage 0 probe image, then stage 1.
- FM-1 worker: Optimist branch `claude/netsplit` in its own worktree: the same two stages.
- Wishes: tests that each new screen fits the Digitone's page (7 lines, 31 characters); no DN2 change expected.
- The coordinator (this session) settles wording and keys between the two, flashes the probes, merges only on the User's word.

## Stage 1, jank (built on `claude/netsplit`, host-tested only; nothing flashed)

- **Config.** `jk_cfg.wifi_on` sits where `net` sat (the stored blob is byte for byte what an older firmware wrote and reads: 0 jank, 1 wifi);
  `jank_on` is not stored on its own yet: after a load it is `!wifi_on` (`jk_cfg_fix_net`). Exclusive for now: `jk_cfg_set_wifi(c, on)` /
  `jk_cfg_set_jank(c, on)` turn the other one the opposite way, so one always runs. Stage 2 stores `jank_on` apart (a new NVS key) and lifts it.
- **Control line.** `set wifi on|off`, `set jank on|off`; `get` prints `wifi=`, `jank=` and still `net=` (wifi when WI-FI is on); `set net jank|wifi`
  works as before. `status` keeps its own `wifi=0|1` (the link), which is NOT the switch: pages read the switch from `get`.
- **Device screens.** NETWORK in the menu opens two screens, WI-FI (1/2) and JANK (2/2); the 4-button device has no LEFT / RIGHT, so DOWN below
  the last row crosses to the other screen and UP above the first row crosses back (a host with real arrows can map them to the same press).
  WI-FI: the switch row (OFF, ROUTER, OWN NET, SETUP), then NETWORK, PASSKEY, STATUS (own network: NAME, PASSKEY, STATUS). JANK: the switch row
  (OFF / ON), GROUP, PEERS. At most 4 rows, title in line 0 with "1/2" / "2/2", the selected row's two help lines under them: 7 lines on the
  Digitone's page, no line over 24 characters (the page rule checks 31).
- **Manager page.** Two boxes, WI-FI and JANK, each with its switch; one Save and restart sends `set net jank|wifi` (what every firmware knows).

## LOCK frame (draft, from the ESP32 side)

For the FM-1 worker to match. Nothing is coded; the format is what the jank radio can send and recognise today.

**What it is for (decision 3).** A unit joined to a router sits on the router's channel C, whatever it is. Its group then names a session, not a
channel. Other units, which look for the group on 1, 6, 11, cannot find it when C is not one of them. The LOCK frame says "this unit is locked on
channel C, for group G" so that a unit that knows it can come to C.

**The frame.** A MODE JANK group frame (docs/air.md: frame control `08 00`, ToDS = FromDS = 0, addr1 `ff:ff:ff:ff:ff:ff`, addr2 the sender's own MAC,
addr3 the group's BSSID `02:66:6D:31:6A:GG`, LLC/SNAP `AA AA 03 00 00 00`) with its own EtherType, so that no unit mistakes it for IP or ARP:

| bytes | field |
|---|---|
| EtherType | `88 B5` (IEEE 802 local experimental EtherType 1) |
| payload 0..2 | `4A 4C 4B` ("JLK") |
| 3 | version, 1 |
| 4 | flags: bit 0 LOCKED (1: on this channel until further notice; 0: UNLOCK, the unit leaves it), bit 1 ROUTER (the channel is a router's), bits 2..7 0 |
| 5 | channel C, 1..13 |
| 6 | group G, 1..9 (the one in addr3) |
| 7 | 0 (reserved) |
| 8..9 | counter, big-endian, +1 for every LOCK frame the unit sends |

12 bytes of payload, 44 bytes on the air. Sent every 500 ms while LOCKED, and once, best effort, with LOCKED = 0 (an UNLOCK) when the router is lost. The frame
carries nothing but the channel: the sender is addr2.

**Old units.** A jank of today passes an air frame of any EtherType of 0x0600 or more to its USB side (`jk_air_to_eth`: `air_in`, and no
drop), where a computer ignores an unknown EtherType; the FM-1 side decides for itself (the FM-1 worker). Nobody changes a channel or a session
for it. That is the reason for a new EtherType rather than a flag in an IPv4 packet.

**What a jank can send (to be measured by the stage 0 probe).** `esp_wifi_80211_tx` with `en_sys_seq = true` once associated, the radio's own MAC
as addr2, on the router's channel (the radio cannot leave it while joined). Unmeasured: whether the driver accepts ToDS = FromDS = 0 while
associated (the probe: `probe raw`, `diag` reads `probe_tx_ret`, `probe_ok`, `probe_router_channel`, `probe_rx_group`).

**What a jank can recognise.** In promiscuous receive (filter DATA): addr3 equals a group BSSID, EtherType `88 B5`, magic and version 1. A
frame heard while the unit is itself joined to a router counts only when its channel byte equals the channel the unit is on.

**What a unit that knows the frame does (built, stage 2).**
1. A unit with WI-FI on in router mode and JANK on: runs its group on the router's channel and sends LOCK. It never leaves that channel.
2. A JANK-only unit (not joined to a router): in the sweep it already does when alone (`JS_ALONE_MS`, every `JS_AUTO_EVERY_MS`), it also visits
   channels 1..13 that are not 1, 6, 11, 350 ms each (a LOCK frame comes every 500 ms: dwell at least 550 ms, so 13 channels cost about 5 s
   away, at most once a minute), and joins the first group-G LOCK it hears with LOCKED set; it stays on C while LOCK frames keep coming (a
   missing one for 3 s ends it, back to its home channel). The group-scan button does the same, once.
3. A unit that hears an UNLOCK for its group on C returns to its home channel.
4. Units that do not know the frame keep scanning 1, 6, 11 and will not find a lock on another channel: stated in the pages ("needs firmware
   with LOCK").

**Open (for the two workers together).** The dwell and the interval above; whether a LOCK carries the router's BSSID hash (so two units on two
routers on the same channel do not merge: they would be one group session by number); whether the FM-1's receive filter can hear a frame whose
addr3 is a group BSSID while it is a station with DROP_NOT_MYBSS off (the FM-1 worker); the 1 Mb/s cost is 0.4 % airtime at 2 frames a second.

## Stage 2, jank (built on `claude/netsplit`, host-tested only; nothing flashed)

- **One radio start** (`firmware/main/radio.c radio_start(mac, channel, air, eth)`): the Wi-Fi driver, the event loop and the station mode once; WI-FI
  (`eth`), JANK (`air`) or both. Both: the station scans and joins the saved network, the promiscuous callback hears the group's frames on whatever channel
  the join set; the channel is not set by us. `radio_tx` passes `en_sys_seq = true` exactly while the station is associated (`s_up`: STA_CONNECTED to
  DISCONNECTED).
- **Settings.** Both switches are stored: `wifi_on` where `net` sat (130-byte blob unchanged), `jank_on` in the marked byte `stored_pad` (`0xA0 | on`; an
  older firmware keeps 0 there and ignores it, and a blob without the mark reads as JANK = not WI-FI, so an older write degrades to one at a time). The last
  switch cannot be turned off. `set net jank|wifi` is still one of them only. AP (own network) and SETUP exclude JANK on the screens (choosing one turns JANK
  off, JANK ON beside one shows "OWN NET / NO JANK"); the firmware has neither mode yet ("NOT YET").
- **Both on.** The eth leg and the group's air stay one L2 segment as in MODE JANK (the computer sees the group). The router leg is separate: no L2 bridge
  to it, the station's MAC stays the radio's (a computer's other MAC is not adopted: `jk_bridge.keep_mac`). The group's channel is the router's; the group
  number names the session. No group scan, no auto sweep, no scan that leaves the channel. While the router is not joined (scanning, connecting, lost) JANK
  WAITS: group frames are neither sent nor heard (`wait_drop`), the JANK row says WAIT with the reason, `status` says `jank_wait=1`.
- **LOCK.** While joined the unit sends the LOCK frame every 500 ms (`lock_tx`); a JANK-only unit alone for a while and finding nothing in the usual sweep
  also visits the other channels once a minute (650 ms each, the home channel skipped), stays on the channel of a LOCK of its group, and goes home when none
  has been heard for 3 s (`ui.c lock_sweep`). A unit that does not know the frame keeps scanning 1, 6, 11.
- **Status.** `get`: `wifi=`, `jank=`, `net=`. `status`: `jank_wait=`, `lock_ch=`, `lock_tx=`, `lock_rx=`. The HOME line says `w1j3` (the router's state then
  the group). `diag`: `radio=wifi|jank|both`, `radio_channel`, `radio_joined`, `jank_wait`, `lock_tx`, `lock_rx`, `wait_drop`, `link_leg_net_ip`, `link_tx`,
  `link_rx`, `link_no_route`. The LED shows blue-violet for 2 s at start when both are on; a long press cycles JANK, WI-FI, both.

## USB ETH, the third switch (claude/usbeth; host-tested and built, not flashed)

The User (2026-12-02): the computer's network card (the USB network, the "eth" leg) gets its own switch and page beside WI-FI and JANK. The words are the
FM-1 side's too: switch `usbnet`, page title `USB ETH`.

- **Setting.** `set usbnet on|off` (default ON: what every unit did before), `get` prints `usbnet=`. Stored in `stored_pad`'s bit 1 as OFF
  (`JK_USBNET_OFF_BIT`, next to the JANK mark `0xA0 | on`): a blob from before it reads as on, a netsplit build reads a byte with the bit set as unmarked
  (JANK = the opposite of WI-FI: one step back, never a loss of the 130 bytes). `jk_cfg_stored_differs` compares it (beyond the 130 stored bytes, as `jank_on`),
  `jk_cfg_fix_net` reads it, `jk_cfg_jank_byte` writes it. It is independent of the radio switches: the last-one-off rule does not touch it.
- **What it does.** Off: the computer sees no network card; MIDI, audio and the drive are unchanged. The card is in the USB description, which TinyUSB takes
  once at start-up, so a change is applied by a restart (the Manager's Save and restart, the device menu's own restart), as the USB role is; the page says so.
- **The Link legs.** `core/jank_peer.c` is unchanged: its node has the same addresses; with no card the bridge drops what the node hands to the eth leg
  (`usb_net_present`), and the group and router legs stay one session (`tests/test_legs.c` `test_eth_absent`: no eth segment, a tempo or start on either leg reaches the
  other, the router goes and returns).
- **Pages.** The device: the third NETWORK screen, `USB ETH 3/3`: the switch row (OFF / ON), STATUS (OFF; WAITING for the computer to open the network; UP;
  NO CARD when the unit is a USB host; RESTART when the switch was changed and the restart has not happened) with the reason in its two help lines, and ADDR, the
  unit's address (`link_ip`) when UP. The Digitone's page is the same screen as text (7 lines, 31 characters). The Manager: a box USB ETH beside WI-FI and JANK,
  its switch sent with Save and restart (`set usbnet`, only when `get` has `usbnet=`).
