# On the air

Jank speaks the FM-1's group mode (shown as MODE JANK on FM-1 firmware from before the rename) and carries Ableton
Link unchanged.

## The frame format

Open data frames at 1 Mb/s, as the FM-1 sends them:

- Frame control `08 00`: ToDS = FromDS = 0.
- addr1 the destination, addr2 the sender, addr3 the group's BSSID `02:66:6D:31:6A:GROUP`.
- **A unit beside a router (WI-FI and JANK both on) marks a unicast to a jank address as group-addressed**: `02:6A:6B:..` (a unit, its computer)
  and `06:6A:6B:..` (its Link node) go out as `03:6A:6B:..` / `07:6A:6B:..`; every receiver, in any mode, clears the bit back
  (`jk_air_mark` / `jk_air_unmark`). A unit joined to a router does not acknowledge the group's unicast, so each frame was resent to the retry
  limit at 1 Mbps; a group-addressed frame is never acknowledged nor resent. No multicast group starts with `03:6A:6B` or `07:6A:6B`.
- Sequence number in the top 12 bits of the sequence field, then LLC/SNAP `AA AA 03 00 00 00` + EtherType, then the
  payload.
- GROUP 1..9 on channels 1, 6, 11 in turn (1, 4, 7 on 1; 2, 5, 8 on 6; 3, 6, 9 on 11); addresses 169.254.x.y; no
  beacon, no key.
- Group frames are not acknowledged; unicast is (whether the ESP acknowledges in this mode is unmeasured).

An FM-1 and a Jank look the same on the air. The only tell is the MAC: a jank's starts `02:6A:6B`, so a Jank whose
computer overrode the MAC counts as a unit, not a Jank.

## The bridge (`core/jank_core.c`)

No routing, NAT or DHCP: the computer gives itself a 169.254.x.y address.

- **The MAC.** `esp_wifi_80211_tx` can send a chosen addr2 (from a disassembly of IDF 5.5.6's
  `ieee80211_raw_frame_sanity_check`: it refuses Protected and QoS frames and checks addr2 only when associated, and
  Jank never associates). The limit is the receive filter, which acknowledges only the radio's own address. So the
  stick offers its radio's MAC in the NCM descriptor, the computer's adapter takes it, and no address is rewritten. If
  a computer overrides that MAC, the stick adopts the new one and restarts the radio (host-tested only).
- **The filter.** At 1 Mb/s a byte costs 8 us, so by default only ARP, IPv4 unicast and Link's multicast go out.
  `set filter all` makes it a plain bridge (untested on hardware).
- **Size.** `esp_wifi_80211_tx` takes at most 1500 bytes: 1468 bytes of payload. Larger frames are dropped and
  counted. Link's are at most 512.

## The Link peer (`core/jank_peer.c`)

Runs `third_party/link/link.c`, Optimist's Link peer (see its README). On the air it shares the MAC with its own IP
address; towards the computer it uses a second MAC, since a computer cannot send to its own. It stays silent until it
hears Link and leaves after 8 s alone (`JP_ALONE_MS`), so its session is always the younger one: it joins and never
pushes 120 BPM on a group. AUDIO mode is the exception (2026-11-15, `jp_solo`): the tracker leads, so a stick alone runs
a session of its own (the tracker's tempo, beat and start on a bar line) and sends it as Link's; a peer coming later
joins it (the older session wins: the stick's clock goes on, no Stop, no second Start), one older than it is joined as
before, the last peer leaving changes nothing. Since M2l (2026-11-16) LINK mode too, as a lone Ableton Live: alone the stick
runs a session of its own always, at the last tempo known (120 BPM before any), stopped until the user's Start (on its next
bar line, the MIDI clock with it); the sound coming or going keeps it, its tempo and its transport. With a computer attached, the FM-1 and Live each see the stick as one more peer. The peer measures its clock against the member heard last that has not failed a measurement (Optimist's rule for the air, 2026-11-08, not the session's first peer as in Ableton's library): a founder at the edge of range no longer stalls the join or lets the clock drift; the stick's scan, which loses 0.7 s of frames, at worst moves the FM-1s to measure with each other.

## Group scan

- **Automatic (2026-11-11):** in Jank mode, once nobody has been heard on the home channel for 5 s (`JS_ALONE_MS`),
  the stick sweeps the other channels every 5 s (`JS_AUTO_EVERY_MS`) until it hears a group, then joins it and keeps it
  (the same pick as the button). The LED flashes magenta for each sweep, nothing else; a sweep costs nothing while alone.
  The logic is `js_auto_step` (core/jank_ui.c), host-tested. Untested on hardware.
- The home channel needs no dwell: anything heard there in the last 3 s counts (`JS_HEARD_MS`).
- The scan visits the two other channels for 350 ms each (`JS_DWELL_MS`, longer than Link's 250 ms announce), about
  0.7 s plus channel switching (unmeasured). The button's scan joins the next group heard after the current one,
  wrapping, or stays. The control page's `scan` adds a 350 ms dwell at home and joins nothing (about 1.05 s).
- While away nothing is heard or sent on the home channel: frames for the air are dropped and counted (`scan_lost`).
  Link peers live 5 s, so nobody should forget the stick. One lost announce can make a group look absent: scan again.
- The MIDI clock runs free from the last tempo and phase during the scan; after joining another group it jumps to the
  new session's phase, so a resync click is worth doing.

## Normal Wi-Fi

`set net wifi` (with `set ssid`, `set pass`) makes the stick a station on an ordinary network instead, after a restart:
the Link peer then talks on that network. `set net jank` goes back to group mode. Since the NETWORK split (docs/netsplit.md) these are
two switches, `set wifi on|off` and `set jank on|off`, which can both be on (the group then sits on the router's channel, docs/netsplit.md); `set net`
still works (exactly one) and `get` prints `wifi=`, `jank=` and `net=`.

**Saved networks** (owner 2026-11-25: "allow to save up to 5 or 10 networks"; 10 picked). Every network given with
`set ssid` / `set pass` (the page's Wi-Fi name and password, the screen's NETWORK and PASSKEY) is kept, up to 10
(`core/jank_nets.h`, NVS key `nets`, apart from the settings blob, which keeps the last one set as `ssid` / `pass` for an
older firmware). `set ssid` of a saved network brings its password back; a new one has none until `set pass` (an open
network). An 11th is refused, `err networks full: forget one` (the owner's choice over dropping the oldest):
`forget <ssid>` removes one (the page's Forget buttons under Network). `get` lists them by name, `nets=<n>` and
`net_1=` .. `net_<n>=`, never their passwords; `status` says the one joined, `wifi_ssid=`. At start-up the unit scans and
joins the saved network it hears best; one that fails is skipped for that round, the next best is tried, and with none
left a new round starts 5 s later. A connection that is lost tries the same network once, then scans the same way. A
firmware that had one network makes it the first saved one at its first start.
