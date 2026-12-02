# WI-FI and JANK as two settings (design, stage 1: nothing built)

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

## Decisions (the User, 2026-12-02)

1. **Link: one peer on each network** (the router's and the group's: two sessions that do not see each other, no bridging).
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
