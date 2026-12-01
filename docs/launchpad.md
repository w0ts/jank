# Launchpad X plays a Digitone II (Note mode)

In USB host mode (docs/usb.md), a Novation Launchpad X and an Elektron Digitone on a powered hub: the Launchpad's pads play
the Digitone, and its pads light for the notes the Digitone sounds. USB only; Jank is the clock, so the Launchpad's
flashing and pulsing follow it. First slice: **Note mode**, played through the Digitone's live control (SysEx, below), not MIDI channels.

## What it does today

- Pads play the Digitone's current track by live control (below), on no MIDI channel.
  Layout: diatonic, C major, octave 3 (Launchpad 95's `MelodicPattern`, `core/jank_lpnote.c`; chromatic and diatonic chords
  are in the core, no button picks them yet).
- Buttons in Note mode (owner, 2026-11-23): up / down = octave, left / right = the previous / next track, one at a time, no
  wrap. On an 8-track page (Mixer, later) up / down will be the bank 1-8 / 9-16 and left / right do nothing.
- Pad lights, **the colours of Launchpad 95** (its `SkinMK2.py`, palette indexes from its `ColorsMK2.py`): the scale's root **49 (PURPLE_HALF; owner 2026-11-25, picked on the Session colour chart: "root note must be bright")**, its **3rd and 5th
  step LIGHT_BLUE (37, Note.Pads.Highlight: `scale[2]` and `scale[4]`, so for a pentatonic the 3rd and 5th step of that scale, not a fixed interval)**, the other
  scale notes LIGHT_BLUE_HALF (38), a note outside the scale **43 (owner's pick on the colour chart, 2026-11-25; before DARK_GREY 1; never white, the track pads' colour)**, a note the Digitone sounds (or a pad that is
  down) GREEN (21). **The colours are relative to the current scale, except for the Digitone's Chromatic (all 12 notes, where nothing would stand out):
  its reference is the MAJOR scale of the key** (root, 3rd and 5th as in major). Against major, a note that is in natural minor but not in major (the flat
  3rd, 6th and 7th) is **46** (BLUE_HALF, owner's pick on the colour chart, 2026-11-25; before: amber too loud, PURPLE_HALF 49 and PURPLE_THIRD 50 too bright, then 51), a note in neither 43; against any other scale there is no 46. One note lights every pad with that pitch (the layouts overlap). The arrows are GREEN (Note.Octave) and dim to GREEN_THIRD (23)
  where they can go no further (the lowest or highest octave, the first or last track); the Note button is LIGHT_BLUE (37, Mode.Note).
- A pad that is down when the track changes ends its note on the track it started on; a Launchpad that goes away ends
  every note it had down.
- **Scale page: hold Note.** While the Note button is held the pads are Launchpad 95's scale editor, rows from the top: (1) absolute
  root (pad 1), horizontal (pad 2, diatonic only), **fixed velocity (pad 3**, owner 2026-11-25: Note mode's pads and the step modes' keyboard play at the track's own VEL, not the press; the 16 track pads always do; AMBER on, its third off; remembered), the layouts: chords (5), diatonic (6), chromatic (7); (2) the black keys, the
  relative scale (pad 3), the circle of fifths back (pad 7); (3) the white keys C to B, the circle of fifths forward (pad 8); (4) the
  scales' page pads; (5, 6) the scales; (7, 8) **the 16 tracks, a press selects one** (owner 2026-11-24; the octave row Launchpad 95 has here is gone, up / down do the octave):
  tracks 1-8 in row 7, 9-16 in row 8, as the Digitone's trig keys, the selected one AMBER, the others WHITE (RED while it sounds); it says TRACK n and the Digitone's active track follows.
  Colours as Launchpad 95's `Scale.*`, each bright when on and its "third" when off: the keys and Horizontal
  GREEN, AbsoluteRoot and the layouts RED, the scales BLUE, the relative scale and the circle of fifths plain BLUE. Let go of
  Note and the pads play again; a note that was down when the page opened still
  ends. **The scales are the Digitone's own 36** (owner 2026-11-24; `core/jank_lpscales.h`: its names, its order, its index; the intervals are stock OS 1.12's table as the
  Digitone session read it, not measured on the unit), **two rows of eight a page, three pages** (1-16, 17-32, 33-36); the row above them holds the **three page pads**, in AMBER
  (bright for the page shown), a different colour from the scales. The page of the scale in use is shown when the page opens and whenever the scale changes; a page pad
  only browses (it says SCALES 1-16 / 17-32 / 33-36). LP95's two guitar / not-staggered layouts, the drum rack and quick scale are not there. Host-tested; **not
  verified on the Launchpad itself** (how the page looks and feels).

## SysEx only: no MIDI channels (live control)

Owner, 2026-11-24: playing must not depend on how the Digitone's MIDI channels are set, and must not mix with the MIDI it receives otherwise; "SysEx only"
(2026-11-24: "go for 2"). So the pads **never use a MIDI channel**: the Digitone is played, told its track and read through its **live control** (the SysEx channel
of dn2-wishes, `docs/live-control.md` there; `core/jank_dn2live.[ch]` here; needs SETTINGS > SYSTEM > USB CONFIG > REMOTE CONTROL ON). The MIDI the Digitone
sends is not read at all. (The clock stays MIDI: Jank is the clock.)

- Jank asks for live control (LIVE ON, with the note push while a Launchpad is there) as soon as the Digitone is up, **with a Launchpad or alone** (owner 2026-11-26:
  Jank's menu and LINK MODE need no Launchpad; alone, no note push, and none of the Launchpad's own requests: the track select when live control comes up, the PLAY
  probe, the step pages, FOLLOW, the mixer, the Session page, the scale; a Launchpad that comes later starts live control afresh), keeps it (a request at least every 4 s; the lease is 10 s) and
  asks again every second until it answers; if the Digitone says REMOTE CONTROL is off, or has no live control, it asks again every 5 s. `diag` shows it:
  `hostdiag_live=state:live,play:1,asked:..,replies:..,plays:..,selects:..,pushes:..,notes:..,dropped:..,reads:..,msgs:..`.
- **A pad plays by PLAY** (command 53, in the Digitone's stage 5, 19:00-20:00 on 2026-11-24 at the earliest; 50 is its SCALE; `track, op, note, velocity`). Without live control, or on a Digitone that has no PLAY,
  **the pads play nothing and say why** (a message, at most every 2 s): REMOTE CONTROL OFF, NO LIVE CONTROL, DN2 HAS NO PLAY, DN2 NOT READY. A note ends by the
  same route, on the track it started on, whatever changed meanwhile. Right after live control comes up Jank asks once whether PLAY exists (an "all notes off", which a Digitone with PLAY takes silently and one without refuses), so the answer is known before the first press: measured 2026-11-24 the first press used to go out and light, was refused, and only the later ones were blocked. Lost requests are counted (`dropped:`) and never half sent.
- **Left / right choose the Digitone's active track** (TRACK, 49) and, for a second, the 16 bottom pads show which, as the Digitone's trig keys are laid out: tracks 1-8 in the upper of the two rows, 9-16 in the lower, the
  selected one **AMBER (9)**, the others **WHITE (3)**, a track that plays RED (5). Not blue (it reads as the scale root), not green or purple (the Digitone's own mute
  modes): owner 2026-11-24. When live control comes up the pads' current track is sent to the Digitone.
- **FOLLOW: left and right together** (a press of both makes no track step; the first press's step is put back). The Launchpad's track then follows the
  Digitone's as well (TRACK with no argument reads its active track, every 250 ms, accepted by dn2-wishes for stage 5; a Digitone without it: "DN2 CANNOT
  FOLLOW"), and left / right show **AMBER** (9, dim 11 at the first / last track). The Launchpad's own choice is not overridden for 500 ms (the Digitone takes a
  select at its next UI pass). The pair again: off.
- **The scale is synced with the Digitone, both ways** (owner 2026-11-24). *Reading:* Jank asks SCALE (50) every second with `first = 35, kind = 1` (the header plus one short
  name, about 20 bytes) and takes the Digitone's scale, and its root from protocol 5 on (stage 6), **when its reading changes** (and at the first reading after live control
  came up); a reading that has not changed leaves what the Launchpad chose alone, so a Digitone that cannot be written to (stage 5) does not undo the Launchpad's choice. The
  Launchpad then shows the page of that scale. No message: the Digitone's own screen says it. *Writing:* a scale, key, relative-scale or circle-of-fifths press on the scale
  page sends SCALE SET (55: `track 255 (the active one), scale 0..35, root 0..11`), applied at the Digitone's next UI pass; the Digitone writes it per track or per pattern
  as its own setting says. A build without SCALE SET answers status 2 once and no more are sent. **Formats are the Digitone session's planned ones for stage 6** (the SCALE
  reply has the root and key mode from `data[6]` when LIVE STATUS says protocol >= 5; confirmed by them); stage 6 is not installed yet, so only the reading of the scale index
  can work today. `diag`: `hostdiag_scale=dn2:<index>,root:<0..11 or -1>,reads:,sets:,read_ok:,set_ok:`. Not tried on hardware.
- **No Digitone, no lights** (owner 2026-11-25: "when DN2 is disconnected, LP should be black"): while no Digitone is attached every light of the Launchpad is
  off (`jlapp_set_dn2`, from the attach / detach).
- **Track pads (hold Note, pad 8 of the top row) cycle OFF -> TRIGGER -> SELECT** (owner 2026-11-25: "should cycle between: on/trigger/select. the pads are
  yellow (like drum sequencer yellow) when in trigger mode. and white in select mode"); the switch is Note mode's light blue (37) off, yellow in TRIGGER, white in SELECT, and says
  TRACK PADS OFF / TRIGGER / SELECT. With them on, the two bottom rows are the 16 tracks and the note layout moves up to the six rows left. **TRIGGER**: a pad
  plays its track on its own default note (PLAY op 2, ended with op 0 and note 255, confirmed by dn2-wishes), lit as the drum quadrant: YELLOW (13), the current
  track GREEN (21), a track that sounds or is held RED. **SELECT**: a pad selects its track (as the scale page's track rows; nothing sounds), lit WHITE, the
  current track AMBER, one that sounds RED. The setting is remembered (an older stored "on" is TRIGGER). (The drum step quadrant keeps Launchpad 95's drum rack colours, yellow / green / red, as asked: green there is the selected track.)
- **Lights come from the Digitone's own note push**: a note pad lights for the pitch the current track played, a track pad for its track, each for 150 ms (the
  pushed note's length is not mapped yet, so it is a fixed time, not measured).
- **Messages** (what Launchpad 95 writes in Live's status bar; at most 20 characters, upper case): every change on the scale page (ABSOLUTE ROOT ON, HORIZONTAL
  OFF, DIATONIC ONLY, LAYOUT CHORDS, TRACK PADS ON, KEY C#, A MINOR, SCALE DORIAN, OCTAVE 2, NO RELATIVE SCALE), up / down (OCTAVE 4), left / right (TRACK 3),
  FOLLOW ON / OFF, and why a press cannot play. **Jank's own screen shows them** as its one-second overlay box (`uis_message`, the ui task). **Without a screen
  they go to the Digitone**: live control MESSAGE (54, stage 5 of dn2-wishes: `u8 duration` in 100 ms units, 0 = 1 s, then 1..20 characters 0x20..0x7e; a box over the
  Digitone's page that changes nothing and never covers one of stock's dialogs; a newer one replaces it). Jank sends them with duration 0. A Digitone build without it
  (stage 4) answers status 2 once and nothing more is sent. A message made while live control is not up (the "why the pads do not play" ones) cannot be shown and is dropped.
  **The FM-1** (Optimist) shows each one full screen under its header in the large face its four-line pages use, centred (a long one broken at a space), for about a second (the Digitone's default), the newest replacing the one showing; the screen behind is drawn again in place when it ends, never a black fill. It does not come over a question, the hold ring, a Bluetooth code, the Link count, a name entry or the load / project lists. Which messages exist is the core's decision (every `jlapp_say`); a note press or a step toggle says nothing. `diag`: `msgs:` made, `msgs_sent:` sent to the Digitone, `msg_ok:` not refused. Needs stage 5 installed on the Digitone; **not tried on hardware**.

### Modes: Note, melodic step, drum step (`core/jank_lpstep.[ch]`)

Owner, 2026-11-24. **Custom** (top button 7) enters the step modes and cycles **melodic <-> drum** (green / amber) (with the parts and lanes layout, the FM-1's, it only enters: the mode follows the current track, see "The parts and lanes layout"); **a tap on Note** goes back to Note mode (held it is the
scale page in every mode, as before; a quick press that touched a page pad is not a tap). One layout for both, after Launchpad 95's drum step sequencer (its drum rack
lower left, the sequence on top, the loop selector lower right):

- **Top 4x8 = 32 steps of the ACTIVE SECTION** (the User 2026-11-29: "the first pad of the top 4 rows should always be the first top left pad"). The section is the loop, or the whole clip when there is none; **the top left pad is the section's first step** (aligned down to a block of 8) and the four rows show the 32 steps from it, 8 to a row, **cut to the section**: with a loop on steps 9-24 the top left pad is step 9, the rows show 9-24 and the pads of steps 25-40 are dark and do nothing; with no loop it is step 1. A section longer than 32 steps shows its first 32 (set the loop to the part to edit, the loop is the edit window); a clip longer than 32 with no loop shows steps 1-32. The window starts on a block of 8, so it can span **three** of the unit's pages of 16: `jlst_wanted` / `jlapp_step_wanted` name up to `JLST_WANT_MAX` (3) pages, only the ones the lit pads need. A press toggles
  the trig (GREEN on, DARK_GREY off, dark past the pattern's length). **The playhead** (owner 2026-11-24, like Launchpad 95's) runs over the step rows while the
  transport runs: **BLUE** on a step without a trig, **RED** on one that plays (its metronome and playing colours). Its position is Jank's own clock, not the Digitone's
  playing-step byte (wrong on firmware 1.12): the session's beat x 4 (sixteenth notes, sampled by the ui task, extrapolated between samples), modulo the pattern's
  length, and a pushed note (its step is exact) corrects the phase. **Measured 2026-11-24: that was not enough**: with the sequencer started by the Digitone's own play key,
  Jank's transport is stopped and no playhead showed. So the playhead **follows the Digitone's own MIDI transport** while its clock ticks (Start / Continue / Stop and 6
  clock ticks a sixteenth, read-only, no channel involved: `jlst_on_rt`), whoever started it; Jank's session beat is the fallback when the Digitone's
  clock is silent (500 ms). Not measured on hardware: whether the steps line up (the pushed notes correct the phase). Without any clock only the step that just played
  shows, WHITE for 150 ms. The pages come from the Digitone
  (STEPS, 46, every 400 ms for the two shown); a press is shown at once and the next read does not undo it for 300 ms; a page the Digitone has not answered is dark and
  does nothing.
- **Lower right 4x4: the loop selector, v2 (blocks of 8 steps)** (the User, 2026-11-29; Launchpad 95's LoopSelectorComponent). Pad i = (3 - y) * 4 + (x - 4) in reading order is the BLOCK of
  steps 8i .. 8i+7: 16 pads = up to 128 steps; a default 16-step pattern is two pads. **A single short press changes nothing** (no view, no loop): the view is the loop's (above). A unit that carries out no loop (`loop_ok` 0: a Digitone without LOOP) keeps the old **paged view**: the pads are page pads, a press moves the 2 pages shown to the page that holds the block (inside a reported loop only), the pages in the view GREEN, the others of the clip GREEN_THIRD, the page with the playhead PURPLE, as before. A pad held and a second pressed loop from the lower block to the higher one (steps 8 min .. 8 max + 7, the last
  block cut to the clip); the same pad pressed twice within `JLST_TAP_MS` (400 ms, press to press: a hand taps slower than Launchpad 95's 250 ms, and the FM-1 sees an event once a main-loop pass) loops that one block (8 steps); a range that covers the whole clip clears the loop.
  **Past the clip:** a unit that can lengthen its clip (`jlapp_set_loop_unit(a, loop_ok, per_track, max_len, extend)`) shows the blocks past the clip, up to `max_len` steps, dark but pressable
  (dark, not lit: the User 2026-11-29) and lets them be pressed. A range whose end block lies past the clip EXTENDS the clip to
  that block's end (`(end block + 1) * 8` steps; the new steps are empty) and loops the range; a double tap on one block past the clip extends to its end and loops that block. Pads past
  `max_len` stay dark and ignore presses (FM-1: 64 steps = 8 blocks, its `LEN` maximum and its `NSTEP` arrays; Digitone: 128).
  Colours (the User 2026-11-29: "it should only display in white the active section"): **the active section WHITE** (`JLST_COLOR_SECTION` = 3, Launchpad palette WHITE, the same index as the step rows' just-played): the blocks of the
  loop, or every block of the clip when there is no loop; **every other pad dark**, a block past the clip too (pressable, it extends the clip when a range ends there). No green, grey, third or purple playhead on the quadrant
  (the playhead is on the step rows); a refused range still flashes RED. The gestures: pad 1 = steps 1-8 (the top row of
  the section's first row), pad 2 = 9-16 ...; a double tap on pad 1 loops steps 1-8; pads 1 + 2 held (either order, either release) loop 1-16; 1 + 3 loop 1-24; all of the clip clears the loop (so on a
  16-step clip pads 1 + 2 are the whole pattern: no loop). The loop is in STEPS everywhere (`jlst.loop_start`, `loop_len`; 0 = none).
  **The act:** `JLAPP_ACT_LOOP`: `note` = first step (0..127), `vel` = length in steps (1..128, 0 = no loop), `len` = the clip's new length in steps when the range reaches past it (0 = no
  extension: the unit lengthens FIRST, then sets the loop; a single act, so the two cannot be told apart in the queue), `op` = 1 when the loop (and the length) is the track's own, 0 for the
  whole pattern (the Digitone: always).
  **The Digitone (PROVISIONAL: dn2-wishes builds it to these bytes):** LOOP (cmd 68): request `u8 start_step, u8 len_steps` (0..127, 1..128; len 0 clears), reply an echo; LENGTH (cmd 69):
  request `u8 track, u8 steps` (track 255 = the pattern's length, every track; 0..15 one track in per-track mode; steps 1..128), reply an echo; status 2 bad argument or no such command (once,
  then none is sent: `jdl.loop_ok` / `length_ok`; the pads then only move the view, and without LENGTH there are no pads past the clip), 4 live control off, 5 busy. The adapter
  (`usb_lp.c`) sends LENGTH (255) first when `len` is set, then LOOP. STEPS grows to 107 bytes (byte 104 the page mask as in v1, 105 the loop's start step, 106 its length in steps, 0 =
  none) and LIVE STATUS is protocol 10, 119 bytes (116 the mask, 117 start, 118 length). A build with the older 104 / 105 byte STEPS or 116 / 117 byte status has no loop in steps and reads
  as none. PAGES (cmd 67) stays in the core (`jdl_pages`) but the selector no longer uses it. The Digitone's STEPS now answers pages 0..7 (128 steps): `JLST_PAGES` is 8.
  **Whole repeats (the Digitone's quirk, measured in the emulator, the User 2026-11-29):** the stock's page-set routine plays a set wrongly when the steps of the loop do not divide the
  pattern's length (64 steps, 48 of them: raw steps 48..63 replay list[0..15]). The DN2 adapter therefore declares `jlapp_set_loop_whole(a, 1)` (default 0: the FM-1's loop is its own and
  contiguous, every range goes). With it a loop is allowed only when `jlst_loop_valid(len, start, n)` says so: `n` steps (cut to the clip) divide `len`, the length AFTER an extension (the whole
  clip always goes: it clears the loop). A refused range asks nothing of the unit (no extension either), changes no loop and no view, and the **two pads pressed flash RED** (colour 5)
  for `JLST_REFUSE_MS` (400 ms). Examples: 64 steps: loops of 8, 16, 32 go, 24 or 48 refused; 48 steps: 16, 24 go, 32 refused. A length not yet read refuses. Host tests:
  `tests/test_lpstep.c` (`test_loop_*`), `tests/test_dn2live.c` (LOOP, LENGTH, STEPS 107, status 119).
- **Lower left 4x4, drum:** the 16 tracks in reading order (track 1 top left of the quadrant), coloured as Launchpad 95's drum rack (owner 2026-11-24): **YELLOW** (13) tracks,
  the track the steps show GREEN (21, its step sequencer's selected note), a pad that is down RED (5, its playing note). A press selects the track the steps show and edit. **Melodic:** a 4x4 keyboard
  of **16 different notes** (owner 2026-11-24: Note mode's layout repeats pitches between rows, this one never does): the scale's steps one after the other from the root at
  the octave, bottom left first, a row up = 4 steps (C major, octave 3: 48 50 52 53 / 55 57 59 60 / 62 64 65 67 / 69 71 72 74; the chromatic layout: semitones). Scale, key,
  absolute / relative and octave are Note mode's; up / down are the octave in melodic, nothing in drum. A press picks the note a step press places. With a key picked a step
  press sets that note (STEP op 2; the same note again clears it); with none, the trig with the track's own note.
- **The chord gesture** (`JLAPP_CHORD_STEP`, the User 2026-11-29: "hold a step on the top 4 rows, and press some keys on the bottom left quadrant to record a chord for the pressed step", then "if I hold a step it should show me the notes on the bottom left quadrant and I can add/remove them"; melodic mode only, not with Delete or Mute held, not on a lane). A step pad **held** writes nothing at first and shows white; the keys that carry a note the step holds are lit **PINK** (`JLST_COLOR_CHORD` 53; a note off the 16 keys is not shown; the FM-1 lists all the step's notes, `jdl_step.chord`; the Digitone's STEPS gives only the main note, so there the held step's notes are read once with STEP NOTES, 74, below, and every one lights; until that answer comes, or on a Digitone without it, only the main note lights). A key **toggles** its note: a lit key removes it (`JDL_STEP_REMOVE`, op 4; the last note takes the trig away), an unlit key adds it (`JDL_STEP_ADD`, op 3; the trig is placed when there was none), up to `JLAPP_CHORD_MAX` notes (the Digitone's 8, the FM-1's 4), beyond it the message says CHORD FULL and the key still sounds. The first key of a hold is no different (the earlier line "it replaces whatever is on that step" is met by the held view editing the step's own chord: clear a note by pressing it, the step then holds what the keys show). The step let go ends the gesture; with **no key pressed** in the hold it was a plain press and acts as it always did (the toggle, or the picked key's note), now at the release instead of the press. The keys sound as they do outside a hold (stopped transport) and never become the picked key (`jlst.note` is as it was). The first act of a hold has `len` 1 and the rest 0: the unit opens ONE undo level for the whole hold. A unit that cannot add or remove (`jlapp_set_chord_add(0)`: a Digitone without the dn2-wishes `claude/lpcmd` STEP ops 3 and 4, "STEP ops 3 / 4 and the lpcmd commands" below; the adapter latches it on the first status 2 for one while it does not know the Digitone has them, `jdl.chord_ok`) sets or clears the one note on a key, and says NO CHORD EDIT on a step that has a chord. A status 2 from a Digitone that has them is a full chord of 8 (the write was refused, `jdl.chord_full`, `jlapp_set_chord_refused`): the message says CHORD FULL and nothing is latched; the next read puts the pads right. `tests/test_lpstep.c` (`test_chord_*`), `tests/test_lpunit.c`, `tests/test_dn2live.c`.
- **The quadrant flashes what plays** (owner 2026-11-24; both modes, from the Digitone's note push, 150 ms, RED as Launchpad 95's playing note): a drum track pad when
  that track plays, a melodic keyboard key when the current track plays that pitch (every key of that pitch).
- **The quadrant also plays while the transport is stopped** (the track's own note / the key), and only selects while it runs (owner's rule). **Scene button 5 starts / stops
  the transport** (Launchpad 95's Note mode: its start / stop; green running, green third when stopped, owner 2026-11-25): Jank is the transport master, the ui task calls `bridge_play`. **Measured 2026-11-24 (owner: "start stop on note mode is not working"): the unit had `peers=0`, and the rule "the clock goes to the Digitone only
  with peers on the Jank / Link network" (`usb_midi_clock_peers`) dropped every clock and Start byte, so the button did nothing.** The button now overrides that rule while the Launchpad has
  the transport started (`usb_midi_clock_force`, ui.c): the clock goes out until it stops it (or the transport stops some other way). Not tried on the unit after the fix (the update was rolled back, see the state notes).
  **Since the Digitone's stage 8 the transport rule below decides who scene 5 starts** (owner 2026-11-25); the paragraph above is what happens with Link leading, or with a
  Digitone that has no TRANSPORT.

### Who starts and stops: the transport rule (`core/jank_lptrans.[ch]`)

Owner, 2026-11-25: "if there are no link peers, then DN2 is master. but if there are then link is", and "play and rec button state should be synced bi-directionally".
"Peers" is the count that already lets the clock out to the Digitone (`bridge_peers_heard`: Link peers on a Wi-Fi network, the Jank radio's peers otherwise; the ui task
hands it to `usb_lp.c` every second).

- **No peers: the Digitone leads.** Scene 5 sends **TRANSPORT** (61, the Digitone's stage 8, **provisional** until its lp8 build passes: `u8 op` 0 STOP, 1 PLAY (start, or
  continue when paused; nothing when playing), 2 PAUSE, 255 read -> `u8 state` 0 stopped, 1 playing, 2 paused; it runs the Digitone's own key code): PLAY when the Digitone
  is stopped or paused, STOP when it plays. Jank's own session is not touched and **no clock and no Start byte go to the Digitone** (nothing asks the ui task for a start, so
  nothing forces the clock on; the peers rule keeps it off, which matches what was measured on the unit: with no peers, no clock reached the Digitone). The light follows
  **the Digitone's transport**: from the LIVE STATUS of protocol 7, or, before protocol 7, a TRANSPORT read every 500 ms; a press shows at once and an older status does not
  put it back for 500 ms. A clock Jank had forced on earlier (a start from before) ends at the next peers check.
- **Peers there: Link leads.** Scene 5 starts / stops Jank's session as before, and the clock (Start and 0xF8 at Link's tempo) goes to the Digitone (`CLOCK_OUT` in usb.c:
  the setting on and peers there; read from the code, not measured with peers). **The Digitone's own PLAY / STOP keys** (seen as a change of its transport in the
  status) **start / stop Jank's session too** (the ui task calls `bridge_play`), so all stay together. **The guard against a loop:** a change of the Digitone's transport
  counts only when it differs from what Jank's session does, and not within 1 s of a change Jank made itself (its Start reaches the Digitone, whose transport then changes:
  that must not come back as a request). **Jank's Stop ends the Digitone stopped, not paused** (owner 2026-11-25): a MIDI Stop leaves it PAUSED (stock's state after an
  external Stop, so a Continue would resume), so 30 ms after Jank's clock sent its Stop, a TRANSPORT STOP (61, op 0, its STOP key) follows, on a Digitone with stage 8
  (`jltr_stop_follows`, usb_lp.c `stop_follow`; counted as `tstop` in `hostdiag_tr`). Not measured: what a Digitone with CLOCK RECEIVE on does with its own PLAY key while it follows a clock.
- **Who leads is only decided after TRANSPORT has answered**: Jank reads it once when live control comes up. Until then, and on a Digitone that refuses it (status 2:
  nothing said (the probe runs at each live-control start; owner's screen); no more TRANSPORT requests until live control is asked for afresh), scene 5 is Jank's session with the forced clock, as before stage 8.
- **LIVE STATUS protocol 7** (provisional): the 73 bytes of protocol 6 unchanged, then `u8 transport, u8 playing pattern, u8 next (255 = the same), u8 mode, u16 chain count,
  u16 chain position (0xFFFF cued), u32 writes applied, u32 writes refused`. Read when the protocol says 7 and the answer is long enough (the two counters only when they are
  there); protocols 5 and 6 read as before, and Record still follows byte 72. Once the Digitone says protocol 7, Jank asks LIVE STATUS every 250 ms instead of every 4 s (it
  carries the transport and the patterns; what that costs the Digitone is not measured).
- `diag`: `hostdiag_tr=sent:<TRANSPORT sent>,ok:<not refused>,dn2:<0 stopped, 1 playing, 2 paused, -1 none read>,peers:<1: Link leads>,follows:<starts / stops the Digitone's keys
  asked of Jank's session>,chains:<CHAIN sent>,chain_ok:<not refused>,tstop:<TRANSPORT STOPs after Jank's MIDI Stop>`. Host-tested (`tests/test_lptrans.c`); not tried on hardware.
- **The scene buttons of Note and the step modes** (the User 2026-11-29, one map for both units): 1 UNDO, 2 REDO (`JLAPP_UNDO` units: the FM-1), 3 **grid speed** (`JLAPP_GRID` units: the FM-1, and the Digitone through GRID SPEED, 73), **4 Delete**, 5 play / pause (start / stop), 6 **Mute**, 7 **Solo**, 8 Record. In `core/jank_lpapp.h` they are named constants: `JLAPP_SIDE_UNDO` 0, `JLAPP_SIDE_REDO` 1, `JLAPP_SIDE_GRID` 2, `JLAPP_SIDE_DELETE` 3, `JLAPP_SIDE_START_STOP` 4, `JLAPP_SIDE_MUTE` 5, `JLAPP_SIDE_SOLO` 6, `JLAPP_SIDE_RECORD` 7 (index = scene - 1); handled in `side_event` and lit in `jlapp_frame` (both in `core/jank_lpapp.c`, the non-mixer part at the end of `jlapp_frame`). Grid speed, Mute and Solo are described in "Grid speed, Mute and Solo" below. In the mixer the scenes pick the view as before.
- **Delete = scene button 4, held, in Note and step modes** (message `DEL NOTE UNDER HEAD`, the FM-1's `DELETE NOTE UNDER PLAYHEAD`: `JLAPP_TXT_DELETE`, the User 2026-11-29; was `DELETE TRACK n`; owner 2026-11-24, on scene 6 until 2026-11-29: "hold Delete wipes the current track under the playhead"; PINK_THIRD dim, PINK while held; in the mixer scene 4 is a view): the Digitone
  **erases the track's steps as its own playhead passes them** (LIVE ERASE, 44 sub 3 with a u16 track mask, there since its lp2, dn2-wishes: it deletes each step just before it plays, never sounds it, so it is the Digitone's playhead and not Jank's
  extrapolation; it ends on LIVE OFF, the 10 s lease, REMOTE CONTROL OFF or USB down). The track is the current one when the button went down; letting go (or the Launchpad going away) sends mask 0. **In the step modes (melodic and drum) a step pad pressed while Delete is held clears that step** (owner: "delete should clear pressed steps in step seq";
  STEP clear, whatever the trig held; an empty step stays empty and no trig is ever set while Delete is held). Known limit (dn2-wishes): the first step after PLAY
  is played from the record made at STOP, so it is erased on the next pass. **Record = scene button 8** (red, owner; Note and step modes): the Digitone's **own live record**, `58 RECORD {u8 on: 0 / 1 / 255 read} -> {on}` (dn2-wishes stage 7, format from their measurements 2026-11-24, **their firmware is not built or installed yet**: lp7). On = what [RECORD]+[PLAY] does on the Digitone but it
  does not start the sequencer: it arms, and the Digitone records while its sequencer plays; PLAY's notes are recorded as its keys' are (its quantise setting, PLAY's velocity, on the track PLAYED, so the drum track pads and the melodic keyboard record in the step modes too). Off = what [PLAY] does during live record. The light: RED when armed or recording,
  RED_THIRD when not, **dark on a Digitone without RECORD** (it answers 2: the button says `RECORD: DN2 TOO OLD`). The light follows the Digitone's own state (LIVE STATUS protocol 6, 73 bytes, byte 72: bit 0 armed, 1 recording, 2 quantised, 3 GRID, 4 STEP; read with the 4 s keep-alive; a press holds the light for 1 s so an older status does not put it back);
  status 6 (GRID or STEP RECORDING is on) says `GRID/STEP REC IS ON` and puts the light off. Host-tested only; not tried on a Digitone.
- **Record HELD** (the User 2026-11-29: "on FM1 holding REC for 5 sec with a circle filling up is super nice. we should have the same on fm1 and dn2 via launchpad"; `JLAPP_RECHOLD`, jank_lpapp.h): the FM-1 panel's REC held. A tap arms as above, at the
  press. Held `JLAPP_RECHOLD_ARM_MS` (700 ms) the tap's arm is undone (the state before the press is put back) and a ring starts; `JLAPP_RECHOLD_CLEAR_MS` (1300 ms) later the **current track is cleared**, one undo level; let go before and nothing is done
  (a track change while the ring fills cancels it too). The panel's own numbers, read in `op_state.c` (RH_ARM_MS, RH_CLEAR_MS): 0.7 s + 1.3 s = 2.0 s in all, not 5 s; no other hold constant applies to REC. The timing is `jlapp_pump_acts`'s (call it often).
  **The FM-1** (`JLAPP_RECHOLD_UNIT` 1): the core asks `JLAPP_ACT_REC_RING` (vel 1 start, vel 0 cancelled) and, at the end, `JLAPP_ACT_REC_CLEAR` (track); the unit runs the panel's own ring and clear (Optimist's `docs/PATTERNS-DESIGN.md`).
  **The Digitone** (`JLAPP_RECHOLD_UNIT` 0, nothing new on its side: no ColdFire change): the ring is a stepped text bar through MESSAGE (54), `CLEAR T3 ###.....`, eight steps over the 1.3 s, said again only when its step changes; the arm is undone with RECORD (58);
  during the ring the core reads every page of the track (STEPS, up to 8 pages of 16) to learn which steps hold a trig; at the end it says `T3 CLEARED` and sends **STEP clear (op 0) for each of them**, `JLAPP_RECHOLD_CHUNK` (6) a pass, `JLAPP_RECHOLD_GAP_MS` (40 ms) apart,
  so the Digitone's 16-entry write queue is not outrun; when it answers 5 (queue full) the last writes go again (`jlapp_set_step_busy`, fed from `jdl.step_busy`). It waits up to `JLAPP_RECHOLD_SCAN_MS` (2 s) for the pages. A STEP clear removes the trig through stock's own
  trig toggle; locks, trig conditions and motion are **not** touched by it (the panel's clear also drops those: the Digitone's clear is the notes' only; unmeasured on the unit what stock leaves of a removed trig's entries). A full 64-step track costs 64 writes (about 0.45 s),
  a track with no trig none. Host-tested only (tests/test_lpapp.c, test_lpunit.c); not tried on a Digitone.
- **Session button (top, 5th): a short press is the Session page (below); held for a second it is the colour chart** (owner 2026-11-24, to pick colours; held since
  2026-11-25): the Launchpad X's 128 palette indexes on the 64 pads, reading order, index 0 top left. Holding Session opens it on 0-63 (it opens at the second, while the
  button is still down); in the chart Session shows 64-127, then goes back to the mode it came from (the Session page too); a pad says its index (`COLOUR 51`) on Jank's
  screen or the Digitone's. Session is lit: white on the Session page or in the chart, dim grey otherwise. Note, Custom and Capture leave both as always.
- Reads and edits need live control; without it a step press says why (as a pad does). STEP's refusals (2) and full queue (5) are counted in `diag` (`hostdiag_steps`).
- Velocity, length, quantise, random etc. (Launchpad 95's other scene buttons: drum 3 quant, 5/6 up/down, 7 velocity, 8 mute; melodic 4 random, 5 length, 6 octave, 7
  velocity, 8 notes; Note mode 2 undo, 8 record; mixer 1-4 volume / pan / send A / send B) are **not built yet**.

**The clock to the Digitone (owner 2026-11-24):** in host mode Jank sends MIDI clock to the Digitone **only while it has peers on the Jank / Link network**
(`bridge_peers_heard`, checked each second by the ui task; `usb_midi_clock_peers` in usb.c). With none the clock stops, with one MIDI Stop after what was queued (as when the
USB MIDI CLOCK setting is turned off); with one it starts again. Device mode (a computer on the port) is not affected.

### Jank's menu on the Digitone, and LINK MODE (the Digitone's stage 9)

Owner, 2026-11-25 / 26: Jank's own menu on the Digitone's screen, as text lines in the Digitone's own font (not a bitmap), driven by its keys, opened from its SETTINGS
menu (JANK, below SYSTEM: the Digitone's side); **all of Jank's menu items**; and LINK MODE built with it. The Digitone's side is dn2-wishes' stage 9 (lp9 / lp9b),
**built and passing its emulator, not installed**: nothing here is tried on hardware.

- **The page** (`core/jank_oled_text.[ch]`, `jot_render`): the state the screens draw (the same `jo_ui`, the same `jo_press`) as up to 7 lines of up to 31 characters 0x20..0x7e,
  in the same order as the OLED shows them; line 0 is a title where the OLED has a title bar; the OLED's inverted row is `sel`; the character editor gives its cursor column
  (only that cell is inverted, the Digitone's rule). Pictures become characters: the transport icon a word (PLAY, ARMED, STOP, PAUSE; ARMED is steady, the Digitone blinks its
  own PLAY while a start is pending), the signal and the meters `=` / `-` with a `|` notch, the beat boxes `1 [2] 3 4`, AUTO BAR `BAR LOCKED 90%`; SETUP's QR code has no text
  form (its name and address are there). The fits are the OLED's (a value is cut where the OLED cuts it), so a line keeps to 21 characters where the OLED's text fits. The
  Digitone's font is proportional and a space is 2 px (dn2-wishes `msg.c`, measured there), so placing cannot be done with spaces: **each line's length byte says it**
  (owner's pick "right edge, as jank", confirmed by dn2-wishes 2026-11-26): bits 0-4 the length, bit 5 always 0, **bit 6 centred**, **bit 7 split at the first double space**
  (the left part at the left, the rest right-aligned at the right edge, the two spaces not drawn); never 6 and 7 together. The renderer makes the first double space of a split
  line its split (a run of spaces in a name becomes one there). **A build that refuses the bits** (lp9) answers status 2: the page goes again without them, and pages stay plain
  for the rest of that live-control connection (`jdl_take_page_resend`, `align_ok`); a plain page refused means no stage 9 (`jank_ok`), and no page is sent until live control is
  asked for afresh. The longest page is 271 bytes of SysEx, 91 packets: the Digitone's packet FIFO is 128 packets (`JLO_PACKETS`, was 64) and a page goes in whole or waits.
  `tests/dump_oled_text.c` writes every screen's page (`dn2_pages.txt` in the host tests' output).
- **The menus**: the ones `jo_press` walks. A unit with a screen keeps its own (the OLED's ten items; the colour screen's eleven); **a unit with no screen uses the colour
  layout's, all eleven items** (owner 2026-11-26: USB MIDI CLOCK OUT, AUDIO > PAUSE LEVEL, AUTO BAR's three, SOURCE's four). While the page is open, ABOUT pages by 6 rows
  (`jo_ctx.text_view`, `jo_about_vis`; owner: OK), so the colour screen shows three rows twice then.
- **Keys** (63, pushed): the Digitone's UP, DOWN, NO and YES are Jank's four buttons, down and up, so the holds, the NO + UP / DOWN and YES + UP / DOWN combos, the hints and the
  repeats are `jank_oled_input.c`'s own (the Digitone sends no repeats). **LEFT is NO, RIGHT is YES; an encoder turn (any of A-H) is one press of UP per step clockwise,
  of DOWN per step the other way, at most 4 per event** (owner 2026-11-26; `jdm_key_presses`); FUNC and the encoder pushes are not used. A Digitone key also brings the UI out of SCREEN OFF
  first, so its press is never spent on waking Jank's own screen. While the page is closed a key going down is dropped; one still down when it closes is let go.
- **Open and close** (64): the Digitone pushes OPEN when its page opens or closes (closed by its panel keys TEMPO, TRK, PAGE, PTN, SONG, LEVEL, VOICE, ARP, PLUS, STACK,
  MINUS and the page keys: reason 1), and again every second while open until a page arrives; Jank reads it once when live control comes up (`jdl_probe_jank`), and the
  status of protocol 8 corrects an OPEN that was lost. A page goes after each OPEN (made after it: never one from before) and whenever the page changes (at most every
  30 ms, the screens' own frame rule). When live control is lost the Digitone keeps the page open showing NOT CONNECTED and pushes OPEN (reason 3) when it is back.
  Live control, and with it the page and LINK MODE, runs with the Digitone alone too (above).
- **Two tasks** (thread safety): the keys come in through a FreeRTOS queue from the USB client task to the ui task (`uis_dn2.c`); the ui task runs the screens (also on a
  unit with no screen while the page is open: `ui.c` `uis_dn2_active`), makes the page and publishes it in one buffer with a sequence number (odd while written; the client
  task reads it again then) and wakes the client task (`usb_midi_host_wake`), which sends it (`usb_lpmenu.c`). The page's buffers are taken from PSRAM when the board has it
  (internal RAM is tight), at the first page.
- **LINK MODE** (65, `core/jank_dn2menu.[ch]`): **on while Link leads** (peers there, the transport rule above, **and LINK TRANSPORT is FOLLOW+LEAD**), off otherwise;
  said again when live control comes back, and again (at most every second) when the Digitone's status says the other. In LINK MODE the Digitone's PLAY / STOP keys **ask**
  (LINK REQUEST, 66, pushed: op 0 stop, 1 start, flags RECORD held / a second STOP / was paused, the request id) and Jank answers every request:
  - **a start**: RECORD (58) op 1 first when RECORD was held; then **PENDING** `u16 ms, id` with the time to the session's next bar line (the beat the ui task samples, the
    quantum; the Digitone blinks), and Jank's session starts (the ui task's `bridge_play(1)`; its MIDI Start goes out on the bar line). **If Jank's clock already runs, a
    Start goes to the USB-hosted devices alone** on that bar line (owner 2026-11-26 "only the Digitone"; a Launchpad ignores it): `jank_clock.h` `jc_usb_start`, by a real
    Start's rules (not in a stop's tick, not on a tick scheduled before a jump of the session), 0xFA before that tick's 0xF8, counted in `hostdiag_rt` `start:`; the MIDI
    outs, the clock pins and USB device mode go on untouched (midi.c `midi_usb_start`, the clock interrupt). A start that has not happened 500 ms after its bar line (no session), or that Link stopped
    leading meanwhile, is **CANCEL**led. With Link not leading, a start is answered CANCEL and nothing starts.
  - **a stop** (owner: under Link, PLAY while playing is a STOP, not a pause; a pause request, not asked for, is taken as a stop): **ACK** `id`, and Jank's session stops (its
    MIDI Stop, then TRANSPORT STOP 30 ms later, as above: the Digitone ends stopped); with nothing running on Jank's side, the Digitone's own TRANSPORT STOP.
  - A request pushed again (the Digitone does once after 500 ms without an answer) is answered again, never acted on twice. RECORD + PLAY: the Digitone's GRID RECORDING stays
    on until Jank's RECORD 58 op 1 (and after a CANCEL, as stock).
- **LIVE STATUS protocol 8** (116 bytes; protocol 7's 89 unchanged, byte 0 says 8): `u8 jank open, u8 reason, u8 sel shown, u16 pages drawn, u32 pages received, u32 key events
  pushed, u32 key events lost, u8 link on, u8 start pending, u8 last request op, u8 its flags, u8 its id, u8 acked, u32 requests made`. All pushes share one sequence counter
  (bytes 29..30).
- `diag`: `hostdiag_menu=open:<0/1>/<reason>,ok:<page not refused>/<bits not refused>,keys:<key events taken>,pages:<sent>,link:<LINK MODE sent: 0, 1, -1 not yet>,reqs:<LINK
  REQUESTs acted on>,cancels:,dn2:<pages the Digitone received>/<key events it lost>`. Host-tested: `tests/test_oled_text.c`, `test_dn2live9.c`, `test_dn2menu.c`.

### Remembered settings (`core/jank_lpprefs.[ch]`)

Owner, 2026-11-24: "jank should remember the settings, like enabling the 16 bottom pads". Kept across a restart (an update restarts the unit): the note **layout** and its
**horizontal / absolute** switches, the **octave**, the **track pads** (the 16 bottom pads), the **step mode Custom opens** (melodic / drum), the **mixer's view** (stored, but Capture always opens the mixer on its overview, so it is not restored) and
**FOLLOW**. **Not** kept: the scale and the key (while the Digitone is live they come from it, so a stored pair would only be stale), the mode (it starts in Note mode), the
mixer's bank, the step page and the track. One 10-byte blob (`jlp` / `p` in NVS: version, 8 settings, a checksum); a blob that is short, of another version, damaged or with a
value out of range is ignored and the defaults stay. It is written **400 ms after the last change and never while the transport plays** (the rule of `core/jank_prefs.h`: no
flash writes then, so it waits until it stops); a change that returns to what is stored writes nothing. `wipe settings` clears it. Not tried on hardware.

### Mixer (`core/jank_lpmix.[ch]`)

Owner, 2026-11-24, after Launchpad 95's mixer (read from its source on the owner's Mac, `SubSelectorComponent.py`, `PreciseButtonSliderElement.py`). **Capture** (top button 8,
MINT: dim when it is not on, full when it is) opens the mixer **on its overview**, and Capture again (from a sub mode) comes back to it; a tap on Note or Custom leaves it. Each of
the 8 pad columns is **one track**; **up / down are the banks**: up the upper row, tracks 1-8, down tracks 9-16, as the Digitone's trig keys lie (it says TRACKS 1-8 / 9-16).

**The overview** (owner: "the mixer page is a mixer overview, and then the scene buttons on the right switch to the sub modes"): a pad row per thing, from the top, in the scene
buttons' order (Launchpad 95: volume, pan, send A, send B, stop, mute, solo, arm):

| row (from the top) | shows | a press |
|---|---|---|
| 1 - 5 | volume, pan, delay, reverb, chorus, each in its fader's colour (below) | **opens that sub mode** (the same as its scene button; the owner chose this over Launchpad 95's reset-to-default, which needs the Digitone's defaults) |
| 6 | mute: bright GREEN, dim when the track is muted (owner 2026-11-25: Elektron's mute colour; was Launchpad 95's yellow) | toggles that track's mute (the whole new mask is written) |
| 7 | solo: BLUE when soloed, BLUE_THIRD when not | toggles that track's solo |
| 8 | **cue** (the User 2026-11-30): PINK (53, the paraphonic mode's pink) when the track is cued, PINK_THIRD (55) when not | **tap, release, tap again** (the same pad twice within `JLMX_CUE_TAP_MS` 400 ms, press to press) toggles that track's cue; one tap does nothing. Each toggle makes `JLAPP_ACT_CUE` (note = mask low byte, step = high byte, vel = the mode, 1 dim / 0 off; says `CUE TRACK 4` / `UNCUE TRACK 4`). **With a protocol 14 Digitone** (below) the cue is the Digitone's: one track at a time (a tap pair on the cued track switches it off, on another moves the cue), written as **CUE SET** (76), and the pads show the mode and mask of the status; a status that arrives within `JLMX_CUE_HOLD_MS` 800 ms of a press is older than the press and is not taken, CUE SET's answer is. **Without it** (protocol 13 and older, status 128 bytes missing) the cue stays local as before (`jlmx.cue`, several tracks may be lit) and the host sends nothing. **Written to the DN2 session's spec (branch claude/cue, not merged): untested on hardware** |

**Colours** (owner 2026-11-25, picked on the Session colour chart; Launchpad 95 has MINT for all three): **volume 25** (row 4 col 2), **pan 17** (row 3 col 2), **the
three sends 50** (purple, row 7 col 3; first 60, row 8 col 5, which showed red on its scene button); the view buttons (scene 1-5) are **in their fader's colour: full (25 / 17, the sends 48) while their view is shown, the third (27 / 19, the sends 51) otherwise; the send faders 50 (owner's chart picks)** (owner
2026-11-25, after a first all-yellow version: "the scene button color must match their relative faders") (owner 2026-11-25: "scene change
color when i select them in mixer. the should be some kind of yellow", then "each color has full, half, third brightness level ... please use that": the
palette's groups of four are light, full, half, third, e.g. RED 4 5 6 7; one hue, its brightness gives the state). Capture
keeps Launchpad 95's MINT (29, MINT_THIRD 31 when off).

**The scene buttons** (right side) switch to the sub modes, from the overview or from each other (the one shown its fader's colour, the others that colour's third):

| scene | sub mode | shows | a press |
|---|---|---|---|
| 1 | volume: the track **LEVEL**, the Digitone's mixer fader (owner 2026-11-25: the sound's VOL, read first, sat near full on every track) | an 8-pad fader (its colour; the empty part in the view's dim colour, as its scene button off, owner 2026-11-25): nothing lit for 0, else the pads up to the first step the value does not pass | writes that pad's step: **Launchpad 95's volume steps** 0, .14, .31, .40, .55, .70, .85, 1.0 of the range (its -42 -24 -18 -12 -6 0 +6 dB) = 0, 18, 39, 51, 70, 89, 108, 127; the lowest pad sets 0 and lights nothing, as there |
| 2 | pan | a bar from the two middle pads out to the value (the middle pair alone for 63 / 64) | writes the pad's step: 0, 23, 43, 64, 64, 84, 104, 127 (Launchpad 95's pan map) |
| 3, 4, 5 | delay, reverb, chorus send | as volume | **Launchpad 95's send steps** 0, .10, .16, .24, .34, .55, .77, 1.0 = 0, 13, 21, 30, 44, 70, 98, 127 |
| 6, 7, 8 | **mute, solo and cue: one screen, three buttons** (owner 2026-11-24: the whole-column version was useless; "on / off buttons for 16 tracks, both solo and mute"; the User 2026-12-01: scene 8 opens it too, and the cue gets two rows) | the **lower six pad rows**, from the top: **mute 1-8, mute 9-16, solo 1-8, solo 9-16, cue 1-8, cue 9-16** (tracks 1-8 above 9-16, as the Digitone's trig keys); mute bright GREEN / dim when muted (Elektron's colour, owner 2026-11-25), solo BLUE when soloed / BLUE_THIRD when not, cue PINK (53) when cued / PINK_THIRD (55) when not (the Session colour chart's pink, row 7 columns 6 and 8, as the overview's cue row); the top two rows dark; the bank does not matter. Scene 8 is PINK_THIRD, PINK while this screen is shown (6, 7 and 8 all bright) | toggles that track's mute or solo (the whole new mask is written); a cue pad is the overview's: **tap, release, tap again** within `JLMX_CUE_TAP_MS` (`JLAPP_ACT_CUE`, one track at a time on a protocol 14 Digitone) |

(The steps are Launchpad 95's fractions of its range laid on the Digitone's 0..127; the Digitone's own volume and send curves are **not measured**.)

**Slow faders** (owner 2026-11-25: "fader mode (hold long to make fader move slower) is not implemented like on lp95"). In Launchpad 95 this is its device mode's
(`DeviceControllerStrip.py` with `ENABLE_TDC`, `ParameterSlides.py`; its mixer faders jump); here it is on every fader view (volume, pan, sends). A fader pad pressed is
only held, and steps through ten colours, one every 0.2 s: RED, AMBER, YELLOW, GREEN, MINT, LIGHT_BLUE, BLUE, PINK, PURPLE, WHITE (`Device.ColorSteps`). Let go, the fader
travels to that pad's step: the time held picks how long a sweep of the whole 0..127 takes, **0, 0.75, 1.5, 3, 5, 8, 12, 17, 25, 40 s** (`TDC_MAP`, 0 to 2 s held in ten
steps), so a tap (under 0.22 s) lands at once and a 2-second hold takes 40 s end to end. The slide writes MIXER SET as it moves, every 100 ms (`jlapp_pump_acts`), its first
50 ms at the release; it keeps going when the view, the bank or the mode changes; a new release on the same track and fader replaces it; and it **stops when the Digitone's
value leaves the path it has travelled** (its own knob moved it), as Launchpad 95's slides stop when something else moves the parameter. Up to 16 slides at once. A pad held
when the screen changes does nothing at its release. Without live control or the mixer writes the slides end. Host-tested; needs stage 6 to be heard.

The faders **move when the Digitone's values do** (MIXER, 45, read every 300 ms while the screen is on: automation, an encoder), and a tap moves its fader at once; the
Digitone's reading is not allowed to put it back for 400 ms (its write applies at its next UI pass, up to 33 ms), nor while a slide runs on the path it travelled. **Writes are the Digitone's stage 6** (MIXER SET 56 and MUTE SET
57, formats confirmed by its session); on a build without them a press says MIXER READ ONLY (at most every 2 s) and the faders are display only. Scene button 5 is chorus here, so
**start / stop is not available inside the mixer**. A dual Launchpad mode is planned (one on tracks 1-8, the other on 9-16). Not tried on hardware. `diag`: `mixreads:`, `mixsets:`.

### Session page: the patterns (`core/jank_lpsess.[ch]`)

Owner, 2026-11-25. **A short press on Session** (let go within a second) opens the page; another short press goes back to the mode it came from (it says SESSION BANKS
A-D / SESSION OFF). Held for a second, Session is the colour chart instead (above).

**What it shows.** The Digitone's 128 patterns are 8 banks, A to H, of 16. Each bank takes two pad rows, four banks a page: from the top A01-A08, A09-A16, then B, C and
D the same way. **Up / down** switch to banks E-H and back (it says BANKS A-D / BANKS E-H); the arrows are green where they can go, dim green at the limit, as in the
mixer. The lights are Launchpad 95's session skin (`SkinMK2.py`, Session): **the playing pattern GREEN (21), pulsing**; **a cued pattern GREEN, flashing** (with dark);
**a pattern of the chain GREEN_THIRD (23)**; **a pattern that holds trigs RED_THIRD (7)**; an empty pattern dark. A bank that has not been read yet is dark too.

**Where it comes from.** PATTERNS (51, the Digitone's stage 4, there today): `u8 bank (0..7, 255 = the playing pattern's bank)` -> `u8 bank, u8 playing pattern, u16 mask`
(bit k: pattern 16 x bank + k holds a trig). It costs the Digitone up to about 0.8 ms per bank in its MIDI task, so Jank asks sparingly: **when the page opens, every bank
once** (one request at least 60 ms after the other, so the page fills within about a second), **then only the playing pattern's bank (255) every 500 ms** while the page is shown, and
**nothing while it is closed**. A bank whose answer never came is asked again with the next 500 ms read, one at a time. When live control lapses the page goes dark; when it
comes back the banks are read again. Other banks' trigs are only read when the page opens (a pattern filled on the Digitone meanwhile shows the next time). **With the LIVE
STATUS of protocol 7** the playing and next patterns come with the status (every 250 ms): no PATTERN read, and the playing bank is read only every 2 s (for its trigs).

**A press cues that pattern**: PATTERN `60 {u8 pattern 0..127, u8 how: 0 cue (switch at the playing pattern's end), 1 jump, 255 read}` -> `{u8 playing, u8 next (255 =
the same), u8 mode, u8 running, u8 jump armed}` (stage 8's format), with how = 0 (it says CUE B10). **PATTERN 60 is provisional**: the Digitone's stage 8, final only after
its lp8 build passes; Jank sends it in that format, as RECORD was built before the Digitone had it. Never a MIDI Program Change (owner: "sysex. we should not rely on this settings"). The pad flashes at
once, and stops when the pattern plays (the 500 ms read or the status says so) or when the Digitone names another next pattern, or none (a "none" within 0.5 s of the
press is taken as older than it). While the page is shown Jank also reads PATTERN (how 255)
with each 500 ms read, so a cue made on the Digitone itself flashes too; that read also goes once when the page opens, so a Digitone without PATTERN is found out before
the first press. **A Digitone without it** answers status 2: the page says **PATTERN: DN2 TOO OLD** (and again at each press), its pads send nothing, and no more PATTERN
requests go until live control is asked for afresh (the Digitone or the Launchpad plugged in again); the reading of the banks goes on. Without live control a press says why,
as a note pad does.

**Chains** (CHAIN, 59, stage 8, provisional: `u8 op` 0 SET `u8 n (2..64), n x pattern` (stock's PTN + held TRIG chain; it loops), 1 CLEAR, 255 READ `u8 first` -> `u8 mode,
u16 count, u16 position, u8 first, u8 k, k x pattern`). **Hold a pad and press others**: the held pad is cued at once and is the chain's first pattern, the others follow
in the order pressed (it says CHAIN 2: B03, ...; up / down may switch pages meanwhile; at most 64, then CHAIN FULL (64)); **letting go of the held pad sends the chain**
(CHAIN SET, it says CHAIN OF 3). The chain's patterns are GREEN_THIRD while it is built and after. **To clear the chain: hold the playing pattern's pad alone for a second**
and let go (CHAIN CLEAR, it says CHAIN CLEARED); any other pad held alone only cues. The chain is read (CHAIN READ, in parts when one answer does not hold it) when the page
opens, after a SET or a CLEAR, and when the status's chain count changes. A Digitone without CHAIN answers 2: nothing said for the probe, CHAIN: DN2 TOO OLD (at the release of a chain that
cannot go); a full queue (status 5) loses that request only (counted). A MIDI Program Change cancels a chain on the Digitone. A CHAIN SET of 64 is the longest request Jank
sends (86 bytes, 29 USB-MIDI packets): it goes out one packet at a time into the Digitone's FIFO, with no buffer for the packets.

**The scene buttons** on this page: only 5, start / stop; Delete (6) and Record (8) are dark and do nothing here (owner 2026-11-25: "rec and mute(delete/erase) should not be on session"); a Delete held from another mode still ends when let go.

`diag`: `hostdiag_pat=reads:<PATTERNS sent>,cues:<PATTERN sent>,ok:<reads not refused>/<PATTERN not refused>,playing:<0..127, -1 none read>`; the chain's in `hostdiag_tr`. Host-tested
(`tests/test_lpsess.c`); **not tried on the Launchpad or the Digitone**.

### Colour language so far (to be decided with the owner)

**A button that does something is always lit: dim when its mode is not on, full brightness when it is** (owner 2026-11-24). Note (light blue, dim in a step mode), Custom (the
step mode it leads to: deep blue (45) melodic / yellow (13) drum, owner 2026-11-25, dim in Note mode), the arrows (dim at a limit), start / stop (green running, green third stopped). A button with no job is dark
(up / down in drum step).

Launchpad 95's own colours stay as they are (scale page, Note mode). What this port adds: **green** a direction or switch that is available / on, dim green
at a limit or off; **amber** FOLLOW (left / right); **light blue** the Note mode button and idle tracks, **blue** the current track, **purple (49)** the scale root,
**white** a track just chosen (for a second), **green** a note or track that sounds.

Not verified on hardware: all of it. TRACK and the push work with the installed stage-2 Digitone build; PLAY (so any playing), FOLLOW's read and MESSAGE need
the Digitone's stage 4 / 5.

## Using the core on another unit (owner 2026-11-26: the FM-1)

The same core drives another unit's Launchpad: the FM-1 (Optimist) hosts the Launchpad itself and calls the core directly, no SysEx between them. The owner's rule:
"make it ultra compact. on fm1 flash is very pricey". So the unit is **configured at compile time** and what a build does not have compiles away; nothing is a
run-time choice. `core/jank_lpunit.h` holds the configuration, its `#ifndef` defaults are jank's Digitone II, and the unit passes `-D` flags:

| macro | jank | FM-1 | what it sets |
|---|---|---|---|
| `JLN_TRACKS` | 16 | 15 | 1..16. The track pads (one row up to 8 tracks, two above), the select overlay, the scale page's track rows, the drum step quadrant and the mixer (a bank per 8 tracks: 8 + 7 for 15; its mute / solo screen) show this many; a pad past the last track is dark and does nothing (`JLN_NO_TRACK`, constant 0 with 16) |
| `JLAPP_CLIPS` | 0 | 1 | the Session page: 0 the Digitone's 128 patterns, 1 the unit's clips (`core/jank_lpclips.[ch]`) |
| `JLCL_TRACKS` | `JLN_TRACKS` | 4 | the clips page's track columns, 1..7 |
| `JLCL_SLOTS` | 16 | 16 | a track's slots, and the scenes |
| `JLAPP_RECHOLD`, `JLAPP_RECHOLD_UNIT`, `JLAPP_MSG_MAX`, `JLAPP_TXT_DELETE` | 1, 0, 21, `DEL NOTE UNDER HEAD` | 1, 1, 32, `DELETE NOTE UNDER PLAYHEAD` | Record held clears the track (ring by the unit or by MESSAGE, below); the message buffer; the Delete text (the FM-1's own, longer, set in its `jank_fm1.h`) |
| `JLAPP_RECORD`, `JLAPP_ERASE` | 1 | 1, 1 | scene 8 Record, scene 4 Delete; 0: dark, doing nothing, their code compiled away. The FM-1 has both since 2026-11-29 (below) |
| `JLAPP_MUTE`, `JLAPP_SOLO` | 1 | 1, 1 | scene 6 Mute (held + a pad), scene 7 Solo (a tap); both through `JLAPP_ACT_MUTE`, the whole mask (the Digitone's MUTE SET); 0: dark, doing nothing, compiled away |
| `JLAPP_GRID` | 1 | 1 | scene 3 is GRID SPEED (`JLAPP_ACT_GRID`; the unit says the current track's division, `jlapp_set_grid`; the Digitone: GRID SPEED (73, "STEP ops 3 / 4 and the lpcmd commands", written to the DN2 session's spec, untested on hardware) through `jlapp_on_grid`); 0, or a Digitone that refused it (`jlapp_set_grid_ok(0)`): dark, doing nothing |
| `JLAPP_CHORD_STEP`, `JLAPP_CHORD_MAX` | 1, 8 | 1, 4 | the chord gesture of the melodic step mode (above); 0: compiled away. MAX: the notes a step's chord holds (the FM-1's `step_t` holds 4, the Digitone's chord 8: `JDL_CHORD_NOTES`, which the FM-1 builds with 4 as well) |
| `JLAPP_STEP_MUTE` | 1 | 1 | Mute held + a step pad mutes that step (`JLAPP_ACT_STEP_MUTE`, `jdl_step.muted` lights it). The Digitone has it through STEP MUTE (75, "STEP ops 3 / 4 and the lpcmd commands", written to the DN2 session's spec, untested on hardware); a Digitone that refused it (`jlapp_set_step_mute(0)`) and a unit with 0 say NO STEP MUTE and change nothing |
| `JLAPP_UNDO` | 0 | 1 | scenes 1 and 2 are UNDO and REDO (`JLAPP_ACT_UNDO` / `REDO`; below); 0 (the Digitone has no such command): dark, doing nothing, compiled away |
| `JLN_PARTS`, `JLN_DRUM_TRACK`, `JLN_LANE0`, `JLN_LANES` | 3, 3, 4, 10 | the same | the parts and lanes layout's tracks (below): parts 0..2, the drum track 3, its lanes 4..13; used only when the unit turns the layout on |
| `JLX_ONLY_X` | 0 | 1 | 1: the Launchpad X alone: the other models' table, SysEx and code paths (`core/jank_lpx.h`) compiled away |
| `JLAPP_FIXED_VEL` | 1 | 0 | the scale page's pad 3, fixed velocity (and the Mini MK3 / MK2 playing fixed); 0: dark, doing nothing |

**The clips page** (`JLAPP_CLIPS` 1, as Ableton's session view): the tracks in columns `0..JLCL_TRACKS-1`, a track's 16 slots in the rows, 8 at a time from the top (up /
down: slots 1-8 / 9-16, it says SLOTS 9-16), the scenes 1-8 / 9-16 on the rightmost column; the scene buttons stay start / stop, as on the Digitone's page. Lights as the
Digitone's page: the playing slot GREEN pulsing (flashing when a stop is queued), a queued slot GREEN flashing, a slot holding a pattern RED_THIRD, empty dark; a stored
scene AMBER_THIRD (my pick, not the owner's yet). A slot pressed: `JLAPP_ACT_CLIP {track, note = slot, vel = when, 0: at the pattern's end}` (TRACK 2 CLIP 5); the
playing slot: a stop (note 255, TRACK 2 STOP); a scene pad: `JLAPP_ACT_SCENE {note = scene}` (SCENE 3). It shows only the unit's news, `jlapp_on_clips`.

With `JLAPP_CLIPS` 1 what only the Digitone has is compiled away too: its transport (TRANSPORT while it leads, `jank_lptrans.[ch]`: scene 5 is the unit's own start /
stop, lit while `jlapp_set_transport` says it plays), its MIDI clock for the playhead (`jlapp_on_dn2_rt`: the playhead runs on `jlapp_set_beat`), and jank's device
roles (`jlapp_role_from_name`, `jlapp_midi_interface_index`: a unit tells a Launchpad by `jlx_model_find`).

**The parts and lanes layout** (the FM-1, the User 2026-11-29; `jlapp_set_lane_layout(a, 1)`, **default off**: the Digitone's layout is exactly as before, the tests check it with the flag off). The unit's tracks are the
`JLN_PARTS` (3) synth parts P1..P3 (tracks 0..2), the drum track as a whole (track 3) and the drum track's lanes, each a track of its own (`JLN_LANE0` + lane: 4..13; the FM-1's ACCENT
lane is not shown). With the flag on:

- **Drum step mode, the lower-left 4x4** (pad rows 4..1): **only the drum track's lanes** (the User 2026-11-29: the part pads were "useless and confusing"): the lowest lane (the kick) at the **bottom left**,
  reading left to right and then upward: row 1 lanes 1-4, row 2 lanes 5-8, row 3 lanes 9-10, two pads spare (dark); the top row of the 4x4 is dark and does nothing. A part is chosen with the left / right arrows. A lane is **YELLOW** (13, the drum quadrant's DrumGroup.PadFilled), the lane shown GREEN (21), one that is down or sounds RED (5), as the drum pads
  were. A lane pad **selects that lane** (the steps then show and edit it: `SELECT` with the lane's track) and **plays** it as the drum pads did (`TRACK_ON`, only while the transport is stopped, **or
  while Record is lit**, so the hit is recorded). The messages: TRACK n for a part, LANE n for a lane.
- **The step mode follows the current track** (the User 2026-11-29: "we autoswitch the stepseq based on the current track ... no tapping on custom"): the drum track and every lane are the **drum step mode** (the lane quadrant), a part (tracks 1-3) the **melodic step mode** (the keyboard), by any route that changes the track (the arrows, a lane pad, the FM-1's panel with follow on), in the very next frame (`jlst` derives the mode from the track at every pad and frame, `kind_of`; `jlapp` mirrors it in `step_kind` at every event). **Custom only enters the step mode** (and Note, as ever, leaves it): it toggles nothing and says nothing (no MELODIC STEP / DRUM STEP: the track change already says TRACK n / LANE n); with the flag off (the Digitone) Custom toggles as ever. The melodic mode on the drum track shows the same lane quadrant.
- **Melodic step mode on a lane**:  A step press on a lane toggles the trig,
  whatever key was picked on a part. A key (or lane pad) that went down before the quadrant changed still ends at its release.
- **Note mode on the drum track** (the User, 2026-11-29: "just show the drum mode notes in the note mode in the lower left quadrant", then "only display the yellow pads, all the rest should be dark"): while
  the current track is the drum track (or a lane, which Note mode counts as it) **only the lanes are lit, on the 64 pads**: the lower-left 4x4 (pad rows 4..1, columns 1..4) is the drum step mode's lane
  layout, YELLOW (13), the kick bottom left, lanes 1-4 / 5-8 / 9-10 on rows 1-3; a lane that is down or sounds RED (5). **Every other pad is dark and does nothing**: no keyboard, no track pads, no part
  pads, no select overlay. A **lane pad plays that lane** (`TRACK_ON` on press, `TRACK_OFF` on release; the lane's own note) and **never selects it** (Note mode stays on the drum track); it plays whether
  or not the transport runs, so **with Record lit the hit is recorded** by the unit. The arrows (left / right), the other top buttons and the scene buttons (start / stop, Record) are not pads and stay as
  they were: **left / right choose the part** (the way to a part from the drum track). On a part (tracks 1-3) Note mode is unchanged, and so it is with the flag off. A lane pad held when Note mode is left
  still ends at its release. `jlst_lanes_track` (`jank_lpstep.h`) is the one map of the 4x4 the step mode and Note mode share.
- **No select overlay in Note mode** (the User 2026-11-29: "on synth tracks the bottom 2 rows are strange and then fix themselves"): the Digitone's layout paints the track pads over the two bottom rows for
  `JLAPP_SELECT_MS` after a track change; with the parts and lanes layout that painted 4 lit pads and 12 dark ones over the keyboard for a second. With the flag on a track change leaves the keyboard as it is
  (the track is said in the message); the track pads appear only when they are switched on (TRIGGER / SELECT).
- **Note mode and the track switches are limited to 4 tracks** (`JLAPP_NOTE_TRACKS`): left / right step through the 3 parts and the drum track and no further; the track pads (TRIGGER, SELECT
  and the scale page's track rows) show **4 pads**: the 3 parts **LIGHT_BLUE** (37 chosen, 39 not), the drum track **YELLOW** (13 chosen, 15 YELLOW_THIRD not); one that sounds RED. A lane
  chosen in the drum step mode counts as the drum track there, and a tap on Note puts it back to the drum track (Note mode has 4 tracks). In Note mode the drum track's notes are still the lanes' GM-style notes.
- The mixer and the clips page are not changed.

**Delete on the FM-1** (the User 2026-11-29: "we need it on fm1 too"): `JLAPP_ERASE` 1, the same button as the Digitone's (scene 4 held, in Note and the step modes; PINK_THIRD, PINK while held; a step pad pressed while it is held clears that step). The press asks `JLAPP_ACT_ERASE` (track = the current track, vel 1; vel 0 when let go or the Launchpad goes away); the unit wipes that track's steps as its playhead reaches them, before they sound.

**Undo and Redo on the FM-1** (the User 2026-11-29: "undo redo of course (on the scene button)", "we use top ones"): `JLAPP_UNDO` 1. **Scene 1 UNDO, scene 2 REDO**, in Note mode and the step modes (the mixer's scenes are views; the Session page keeps them dark). The unit gives its state each pass with `jlapp_set_undo(a, can_undo, can_redo)`; a press with a level asks `JLAPP_ACT_UNDO` / `JLAPP_ACT_REDO` (one act per press) and says UNDO / REDO; with none it says EMPTY and does nothing else (no act, no flash). Lights: UNDO AMBER_THIRD (11) and REDO LIGHT_BLUE_THIRD (39) always, AMBER (9) / LIGHT_BLUE (37) for `JLAPP_UNDO_FLASH_MS` (150 ms) after a press that did something.

**Grid speed, Mute and Solo** (the User 2026-11-29: scenes 3, 6 and 7 of Note and the step modes; the mixer's scenes are views, the Session page keeps them dark).

- **Scene 3, GRID SPEED** (`JLAPP_GRID` 1, the FM-1; a Launchpad 95 quantise button without the triplet options). Each press takes the **current track's** step division one on in 1/4 -> 1/8 -> 1/16 -> 1/32 -> 1/4 (`JLAPP_ACT_GRID`: track = the current track, note = `enum jlapp_grid` 0 1/4, 1 1/8, 2 1/16, 3 1/32) and says `GRID 1/8`. The unit says the track's own division every pass and before each press with `jlapp_set_grid(a, grid)` (`JLAPP_GRID_OTHER`, or anything past 3, for a division that is none of the four: the next press goes to 1/16). PURPLE_THIRD (51) lit, PURPLE (48) for `JLAPP_GRID_FLASH_MS` (150 ms) after a press; dark, doing nothing without `JLAPP_GRID` (or on a Digitone without GRID SPEED, 73). **On the Digitone** the division is not the unit's every pass: it comes from the answers to GRID reads (`jlapp_on_grid`), and until the first one the press goes to 1/16. **In the Digitone's per-pattern mode (its default) one speed holds for the whole pattern, so a press changes EVERY track and the message says `GRID 1/8 ALL`** (the reply's mode byte: 0 one pattern speed, 1 per-track speeds, which says `GRID 1/8`); a speed that is none of the four (the answer says 255: 3/2x, 3/4x, 1/8x) goes to 1/16 on the next press as above.
- **Scene 6, MUTE** (`JLAPP_MUTE`): HELD (YELLOW bright, YELLOW_THIRD otherwise), a pad toggles a mute. Letting go leaves the mutes as set. **Drum step mode:** a lane pad (the parts and lanes layout) or a track pad (the Digitone's 16) mutes that lane / track: it does not select it and does not play it. **Melodic step mode:** a step pad mutes that STEP's notes (`JLAPP_ACT_STEP_MUTE`, `JLAPP_STEP_MUTE` 1; the step keeps its note and does not play), and so does a drum lane's step pad (that lane's hit; the drum track as a whole, with no lane chosen, has no hit to name: nothing); a step with nothing in it has nothing to mute, and Mute never sets a trig; a key of the melodic quadrant does nothing. A unit without `JLAPP_STEP_MUTE`, or a Digitone that has refused STEP MUTE (75), says NO STEP MUTE. **Note mode:** while Mute is held the bottom rows are the **track pads** (the unit's tracks, laid out as the select overlay: the tracks 1..8 row above 9..16; the FM-1's layout shows its 4 tracks, the parts and the drum track, in the first of the two rows) in the mute colours, and a press toggles that track; on the drum track (the lanes layout, only the lane pads lit) a lane pad toggles that lane. The rest of the keyboard still plays while Mute is held. **Lights:** a muted track / lane pad is RED_THIRD (7) wherever it shows (the lane quadrants, Note mode's track overlay and select / trigger pads), the muted one that is the current track RED_HALF (6); a muted step is RED_THIRD (the playhead on it shows as on an empty step: it plays nothing). A lane or track press says `MUTE LANE 3`, `UNMUTE TRACK 2`; a STEP (note) mute says nothing, the step's own pad colour is the feedback (the User, 2026-11-29: "we dont need feedback for muting notes"). The write is the mixer's own, `JLAPP_ACT_MUTE` with the whole new mask (`jlmx_toggle`); without live control it says why, without the mixer writes MIXER READ ONLY, and without the masks known yet (a whole mask would clobber the others) DN2 NOT READY and nothing is written.
- **Scene 7, SOLO** (`JLAPP_SOLO`): a tap toggles the solo of the **current track**, in Note mode too (`JLAPP_ACT_MUTE`, op 1, the whole mask); a lane being the current track (the drum step mode) is that lane, the drum track in Note mode is the whole drum track. BLUE_THIRD lit, BLUE (the mixer's solo colour) while the current track is soloed. `SOLO TRACK 2` / `UNSOLO LANE 3` / `SOLO DRUM`.
- **The masks.** The unit that keeps them itself (the FM-1) says them every pass with `jlapp_set_masks(a, mute, solo)` (bit t = jank's track t; the mixer's `jlmx_set_masks`: taken at once, the unit applies a write at once; a Digitone's MIXER answer is held off for 400 ms after a press); the Digitone's come with the MIXER answers (`jlapp_on_mixer`), which the firmware now also reads, every `JLMX_READ_MS`, in Note and the step modes while `jlapp_masks_wanted` (jank firmware/main/usb_lp.c).
- **Digitone:** Mute held + a track pad (Note mode's bottom rows, the drum step mode's 16 tracks) and Solo are wired to MUTE SET; the step mute is wired to STEP MUTE (75: written to the DN2 session's spec, untested on hardware; a Digitone without it: NO STEP MUTE); scene 3 is wired to GRID SPEED (73: written to the DN2 session's spec, untested on hardware; a Digitone without it leaves the button dark).

**Record on the FM-1** (the same button and pages as the Digitone's, see "Record = scene button 8"): `JLAPP_RECORD` 1. The press asks `JLAPP_ACT_RECORD` (vel 1 arm, 0 off); the unit arms or disarms its
own live record and gives its state back each pass with `jlapp_set_record(a, 1, 1, bits, 0)` (`JDL_REC_ARMED` armed, `JDL_REC_RECORDING` recording): the button is RED while either, RED_THIRD
otherwise, from the unit's state (the panel's REC key moves the light too). It is on Note mode, both step modes, the scale page (Note held) and the colour chart; not in the mixer (scene buttons pick the
view there) and not on the clips page.

**Files.** Copied as they are: `jank_lpunit.h`, `jank_lpstr.h`, `jank_lpact.h`, `jank_lpapp_int.h`, `jank_lpx.[ch]`, `jank_lpnote.[ch]`, `jank_lpapp.[ch]`,
`jank_lpstep.[ch]`, `jank_lpmix.[ch]`, `jank_lpclips.[ch]` and `jank_dn2live.h` (its types and constants: no code). **Replaced: `jank_lpscales.[ch]`**, the unit's own list with the same four functions (`jls_count`, `jls_get`, `jls_index_of`, `jls_mask`),
`JLS_COUNT` and the indexes the relative-scale pad uses (`JLS_MAJOR`, `JLS_MINOR`, `JLS_HARMONIC_MINOR`, `JLS_MELODIC_MINOR`, `JLS_MAJOR_PENTATONIC`,
`JLS_MINOR_PENTATONIC`; a unit without one gives it `JLS_COUNT`); the scale page shows `JLS_COUNT` scales 16 a page, and an index anywhere (`JLAPP_ACT_SCALE`,
`jlapp_on_dn2_scale`) is the unit's. **Not copied:** `jank_lpsess.[ch]` and `jank_lpsessapp.c` (the Digitone's Session page, its stage 8), `jank_lptrans.[ch]` (the
Digitone's transport), `jank_lpprefs.[ch]` (jank's remembered settings; the FM-1 keeps none: Optimist 2026-11-26), `jank_lpout.[ch]` (jank's USB queue). The files need no C library: only the compiler's `<stddef.h>` / `<stdint.h>` and memset, memcpy, memcmp (declared in `jank_lpstr.h`); the messages have their
own `%s` / `%u` formatter on the compiler's varargs. They also build as one unit (the FM-1 includes the `.c` files into one): no file-static name or macro clashes.
`tests/run.sh` checks all of it: no C library header in a `jank_lp*` file, the set above compiled as one unit freestanding, and `tests/test_lpunit.c` with the FM-1's
configuration (15 tracks, 4 clip columns, the X alone, no fixed velocity), and with 4 tracks and jank's other defaults.

**The adapter** (the unit's own code around the core):
- Start: `jlapp_init(a, jls_get(<scale>))`, then `jlapp_set_live(a, JDL_LIVE, 1, read_ok)`: live, PLAY there (`read_ok` 1 when it answers FOLLOW: while
  `jlapp_following()`, `jlapp_on_active_track(track)` when its selected track changes; 0 says DN2 CANNOT FOLLOW). Each pass: `jlapp_tick(now_ms)`,
  `jlapp_pump_acts` (the slow faders), the Launchpad's MIDI through `jlx_decode` into `jlapp_on_lpx_acts` (room for `JLAPP_ACTS_MAX`), `jlapp_frame` and `jlx_diff`
  to the Launchpad, `jlapp_take_message` to its message line; `jlapp_release_acts` when the Launchpad goes away.
- **Acts to carry out:** NOTE_ON / NOTE_OFF (track, note, vel; vel 0: the track's own), TRACK_ON / TRACK_OFF (the track's own note), SELECT, STEP (track, step, op 0
  clear / 1 trig / 2 note / 3 add a note to the chord / 4 remove one (`JLAPP_CHORD_STEP`; `len` 1 on the first of a hold), note; vel and len 255: the track's), MIX (track, op = `enum jdl_mix_param`, vel = 0..127; VOL is the volume view's LEVEL), MUTE (op 0 mute /
  1 solo, the whole mask = note | step << 8), SCALE (note = its index, vel = the root), TRANSPORT (start / stop: the unit leads its own), CLIP, SCENE. RECORD (with `JLAPP_RECORD` 1: arm / disarm
  the unit's own record), REC_RING and REC_CLEAR (with `JLAPP_RECHOLD_UNIT` 1: Record held, below). ERASE (with `JLAPP_ERASE` 1: track, vel 1 on / 0 off), UNDO / REDO (with `JLAPP_UNDO` 1), GRID (with `JLAPP_GRID` 1: track, note = `enum jlapp_grid`), STEP_MUTE (with `JLAPP_STEP_MUTE` 1: track, step, op 1 muted / 0 on). Never made: DN2_TRANSPORT (compiled away), PATTERN and CHAIN (the Digitone's Session page).
- **News to give:** `jlapp_on_push` (each note it plays: track, step, note) for the lights and the playhead's phase; `jlapp_set_transport(playing)` (scene 5's light,
  the step modes' clock) with `jlapp_set_beat(1, sixteenths)` for the playhead; while
  `jlapp_step_wanted` names pages, each through `jlapp_on_page` (`struct jdl_page`: the track's 16 steps of that page, its pages and length), at once while
  `jlapp_step_urgent`; `jlapp_set_masks` (the mute and solo masks) and `jlapp_set_grid` (the current track's division, `JLAPP_GRID` units; the Digitone: `jlapp_on_grid` with the answers to its GRID reads) every pass, `jdl_step.muted` in the pages (`JLAPP_STEP_MUTE` units); while `jlapp_mixer_wanted`, `jlapp_on_mixer` (`struct jdl_mixer`: per track level, pan, the three sends; the mute and solo masks) every
  `JLMX_READ_MS` or on a change; `jlapp_on_dn2_scale(index, 1, root)` when its scale changes; `jlapp_on_clips(a, tracks, scenes)` (per track the playing slot,
  255 none; the queued one, 255 none, 254 a stop; the slots holding a pattern, bit s; the scenes stored, bit n) whenever its clips change, right after a CLIP or SCENE
  act too: a press shows nothing by itself.
- **The FM-1's tracks:** 0..2 its melodic tracks T1..T3; 3 the drum track as a whole (its notes the lanes' GM-style instrument notes, its pages "any lane hit"); 4..14 the
  lanes 0..10 (14 ACCENT), each a track of its own: a note on is that lane's hit, the pitch ignored; mute, solo, pan and VOL per lane; the length and the clips are track
  3's (`JLCL_TRACKS` 4: the lanes share its clip column).

**Size.** The owner (2026-11-26, through Optimist): "my point was more to make the code more compact. not remove features". So the same features in less code: shared
helpers (one act maker returning its count, the tracks-off and recently-played loops once for Note mode and the step modes, one "why not" clock, one ON / OFF message),
the scale page's presses and lights in one function, the mixer's views as tables (a view's field is its MIXER SET parameter), the note colours from 12-bit scale masks,
the small fields of `struct jlapp`, `jlst` and `jlmx` before their arrays (short offsets, shorter code), and `jln_pads_with_note` (used by a test only) moved into its
test. `jlapp_set_act` became `jlapp_act(out, kind, track, note)`, returning 1; the vel, op, step and len are set after it. Measured 2026-11-26, the FM-1's set as one unit
(its flags; the scale list not counted): ESP32-S3 gcc 14.2 `-Os` 13,627 bytes of text and rodata before (2d52079, with `jank_lptrans`, without `jank_lpprefs`), 11,341
after (-16.8 %); clang `-Oz` with tests/lpunit's scale list: thumbv7m 13,585 -> 11,444, rv32imc 16,587 -> 14,366. The jank image 0x17ee10 (2d52079: 0x17f420, 1,552
bytes smaller).

## What is not there yet

The song row. The Digitone's stage 8 (TRANSPORT 61, PATTERN 60, CHAIN 59, LIVE STATUS protocol 7) is built against provisional formats: final only after its lp8 build passes. (The scale sync and the mixer are built; their writes, and the scale's root, wait for the Digitone's stage 6, which is not installed yet.) A **dual Launchpad mode** is planned for later (owner 2026-11-24): in the mixer one Launchpad is tracks 1-8 and the other 9-16
(the mixer's bank is already a parameter of its screen). Order decided with the owner: Note, Step sequencer, Mixer, then patterns and song mode last. The Digitone's current
track, scale and step data need new commands in dn2-wishes (its test channel only answers when asked); that research is
separate.

## Verified against Novation's Launchpad X Programmer's reference manual

- **One USB-MIDI interface, two cables** (measured 2026-11-24: `diag` `ifs:1`; a Mac lists the two ports "LPX DAW" and "LPX MIDI"). "DAW" and "MIDI" are
  the cable numbers in the high nibble of each USB-MIDI packet: 0 is DAW, 1 is MIDI. Programmer mode's lights and setup messages take effect on **cable 1**;
  the unit sent everything on cable 0 at first and the LEDs stayed dark (the Launchpad answered the Programmer message, reported Programmer mode and took
  every light message without an error). (An earlier version of this file said the Launchpad has two interfaces: wrong, only the code's clamp to the last
  interface kept it working.)
- Programmer mode: `F0 00 20 29 02 0C 0E 01 F7` (0 = Live mode; the other models: next section). **Measured** (2026-11-24, Wi-Fi `diag`): the Launchpad X sends the
  same message back (three packets, the last `07 0E 01 F7`). A replugged Launchpad stayed dark after the unit sent the message the
  moment it was claimed (cause not proven; a firmware that is not up yet is the guess). So the unit waits 500 ms after a Launchpad
  appears, sends the message, waits for the answer before any light, and sends it again every 400 ms (at most 4 times, then the lights
  go anyway). `diag`: `hostdiag_lp=...,programmer:<sent>,acked:<answered>`.
- **Two more messages are needed before any light shows** (measured 2026-11-24: with the Launchpad in Programmer mode, answering, and taking about 40
  light messages a second, every LED stayed dark, from the unit and from a Mac alike; Launchpad 95's `Launchpad.py` sends them and the pads then
  lit): `F0 00 20 29 02 0C 0A 00 01 F7` (LED feedback: the pads' own light off, the host's messages on) and `F0 00 20 29 02 0C 09 01 F7` (sleep
  mode off). The unit sends both after the Launchpad's answer (the model's setup list, `diag` `setup:`), then waits 400 ms, then the lights, and every 2 s it
  sends all lights again and asks which mode the Launchpad is in (`diag` `mode:`; a Live answer makes it enter Programmer mode again, `reentered:`).
- A pad is `10 x row + column` (rows 1..8 from the bottom): 11..88. Top buttons CC 91..98 (up, down, left, right, session,
  note, custom, capture), side buttons CC 89 (top) down to 19, logo CC 99. A pad sends Note On, velocity 0 for the release.
- A light is a Note On (a CC for the buttons) on channel 1 static, 2 flashing, 3 pulsing; the velocity is the palette index
  (0 off). A flash flips between the static colour (A) and the flashing one (B), so a flash is sent as A then B.

## Other RGB Launchpads: Mini MK3, MK2, Pro (owner 2026-11-26)

Same pads and numbers as the X, same 128-colour palette (the four programmer's reference manuals' colour tables agree index for index), so they
share all of jank's pages; what differs is one row each of `jlx_models` (`core/jank_lpx.c`), from Novation's manuals and Launchpad 95's
`Launchpad.py` (Mini MK3, MK2):

| | X | Mini MK3 | MK2 | Pro (MK1) |
|---|---|---|---|---|
| USB product name | Launchpad X | Launchpad Mini MK3 | Launchpad MK2 | Launchpad Pro (not "... MK3", another protocol) |
| SysEx header `F0 00 20 29 02 ..` | 0C | 0D | 18 | 10 |
| cable for lights | 1 (MIDI) | 1 (MIDI) | 0 (its only one) | 1 (Standalone) |
| into the mode | `0E 01` | `0E 01` | `22 00` (Session layout) | `21 01` (Standalone), `2C 03` (Programmer layout) |
| then | `0A 00 01`, `09 01` | the same | nothing | nothing |
| its answer / the 2 s check | `0E 01` / `0E` | the same | none | `2F 03` / `2F` |
| top buttons | CC 91..98 | CC 91..98 | CC 104..111 | CC 91..98 |
| side buttons | CC 89..19 | CC 89..19 | **Notes** 89..19 | CC 89..19 |
| logo (CC 99) | yes | yes | none | its side LED |
| flash / pulse | channel 2 / 3 | channel 2 / 3 | channel 2 / 3 | **SysEx** `23 <led> <colour>` / `28 ..` |
| pads send velocity | yes | no (127) | no (127) | yes (and aftertouch, not read) |

Pads that send no velocity play at the track's own VEL (fixed velocity on, whatever the Note page's pad 3 says). The Pro's 16 other buttons
(left column CC 10..80, bottom row CC 1..8) do nothing yet (owner: like an X at first). The Pro Programmer layout's flash and pulse switch between
the given colour and the current one, so a pulse is sent as off first. **None of the three has been plugged into jank yet**: the product names,
their USB interfaces and pipes (the X and the Digitone already use all 8), the Pro's answer to `2F`, the Pro's power draw on the hub, and the
colours by eye are to be checked on the hardware (`diag` `hostdiag_dev`, `hostdiag_lp`).

## Not verified on hardware

- That the product strings are "Launchpad X" / "Digitone..." (roles are told apart by those substrings; the other Launchpads: above).
- The Digitone's cable number for its live-control SysEx (0 assumed; the lights no longer depend on its MIDI notes, they come from the push).
- That the Launchpad takes lights right after the Programmer mode message (a 150 ms wait is a guess, `usb_lp.c`).
- Pipes: the controller has 8 (`usb_hostlib.c`). Hub (2) + Launchpad (control, OUT, IN) + Digitone (control, OUT, IN) = 8, so
  the **Digitone's USB audio is not used** (the beat tracker's audio client skips both devices, `usb_uac_host.c`). A Digitone
  alone, without the Launchpad, is not affected by the pipe count but is skipped the same way.
- A multi-function USB-C dock (hub + card reader + video adapter) used up the pipes (measured 2026-11-24: the Digitone's claim failed
  with 262, the Launchpad's with 257). The unit learns what to leave alone (`core/jank_hostfilter.h`): a device with neither a MIDI
  nor an audio interface is noted; if a Launchpad or Digitone then cannot be claimed for want of pipes, the noted devices go on a
  list kept in flash and the unit restarts once. From then on the library's enumeration filter skips the listed devices behind a hub,
  before they hold a pipe. At most 8 entries (so at most 8 such restarts, ever); `wipe settings` clears the list; `diag` shows it
  (`hostdiag_filter=...,learned:VID:PID+...`). Not verified on hardware yet.
- The Digitone II declares **512-byte bulk endpoints on a full-speed link** (measured 2026-11-24 over Wi-Fi `diag`: `mps:512/512`), which a
  full-speed wire cannot carry and which the USB library's claim refuses for good (`ESP_ERR_NOT_SUPPORTED`, 262, at the interface step) because
  bulk OUT is limited to 64 bytes here. `core/jank_fsclamp.h` corrects the declared size to 64 in the library's copy of the configuration
  descriptor before the claim (`usb_midi_host.c`); `diag` shows how many endpoints it changed (`clamp:`). Not verified on hardware yet.
- A Launchpad or Digitone whose claim fails with ESP_ERR_NO_MEM (257) or NOT_SUPPORTED (262) is **tried again** every 2 s for two minutes (60 tries; on the
  same `diag` device line; the library keeps the device attached meanwhile). Measured 2026-11-24: the Launchpad's claim failed with 257 with 20 KB of
  heap free after it had worked on the same build, in the seconds when an update client was also asking the unit questions (the Wi-Fi service allocates a
  buffer at its first request). A passing memory shortage is the likely cause, not a proven one. After a Wi-Fi update of 2026-11-24 the claim failed for over 30 s (the first version tried for 9 s) and worked at once after a replug, which supports it.
- **An IN transfer that keeps failing is never given up** (2026-11-25, the Digitone session's report of a Digitone that stopped answering while still
  listed): after 3 retries at once it is tried again after 200 ms, doubling up to 2 s, for as long as the device is attached (`usb_midi_host.c`
  in_retry_due). The diag's device lines now count them: `in_err:` the errors, `in_status:` the last status (they were never filled before).
- **The restart after an update** (owner 2026-11-25: "it should recover dn2 and lp automatically"). That day every Wi-Fi update with both plugged in ended with the
  Launchpad's claim failing (257 at the interface claim, `where:1`) until a replug. Tried on the unit and dropped: cycling the root port (the Launchpad did not
  even enumerate again), and keeping the port off until the update was confirmed and Wi-Fi quiet (28 s: the same failure). Every restart of another kind
  (power-on, the role switch a replug makes) claimed both at once. Measured at the failed claim (`diag` `hostdiag_mem=...,fail_dma:<free>/<largest>/<aligned>`):
  9675 bytes of internal DMA heap free, its largest block 2944, one 512-aligned 512-byte block available, while a claim books two descriptor lists aligned to 512
  per endpoint: the update's start leaves the heap cut up (what in that start does it is not found). So **in host mode, 5 s after a new image is confirmed, the
  unit restarts once more** (`ota.c` restart_after_confirm, `last_restart=post-update`), as host at once; the image is no longer on probation.
- No log leaves the unit in host mode (no USB control line, console off): what the pads do is the only readout. Over Wi-Fi
  (`docs/wifi.md`) `diag` ends with the `hostdiag_` lines live.

## Files

`core/jank_lpx.[ch]` (the Launchpad's protocol), `core/jank_lpnote.[ch]` (layouts), `core/jank_lpapp.[ch]` (what a press asks for, as acts,
what the pads show), `core/jank_lpsess.[ch]` (the Session page), `core/jank_lpsessapp.c` (its pads in the app, the Digitone's stage 8), `core/jank_lpclips.[ch]` (the Session page as clips, another unit's), `core/jank_lpunit.h` (the unit, at compile time), `core/jank_lpstr.h` (the C library the core calls), `core/jank_lptrans.[ch]` (who starts and stops), `core/jank_dn2live.[ch]` and `core/jank_dn2rpc.[ch]` (the Digitone's live control: the requests, the answers, the note push), `core/jank_dn2live9.c` (its stage 9: the JANK
page, keys, OPEN, LINK MODE), `core/jank_oled_text.[ch]` (the screens as the page's lines), `core/jank_dn2menu.[ch]` (the menu and LINK MODE logic), `firmware/main/usb_lp.c` (the one state and the two devices), `firmware/main/usb_lpmenu.c`
(stage 9 in the client task), `firmware/main/uis_dn2.c` (the keys' queue and the page's buffer between the client task and the ui task), `firmware/main/usb_midi_host.c` (IN endpoints,
interface choice). Host tests: `tests/test_lpx.c`, `test_lpnote.c`, `test_lpapp.c`, `test_lpsess.c`, `test_lptrans.c`, `test_lpunit.c`, `test_dn2live.c`, `test_dn2live9.c`, `test_dn2menu.c`,
`test_dn2rpc.c`, `test_oled_text.c` (in `tests/run.sh`).

## Request rate (what Jank asks the Digitone)

The Digitone parses USB MIDI inside its USB interrupt, so every live-control request costs it audio CPU. The cause found on the host: a "not live" (status 4) answer to any request cleared "asked", so LIVE ON went out again at once, got an answer, the next request got "not live" again ... one request per pass (a loop; not measured on hardware). Fixed at the cause: **only the LIVE ON retry backs off** after a "not live" (JDL_REASK_MS 20 ms, doubling to 1 s, reset after 4 s live). **No global gap**: a write, and any read the User's action needs (track / page switch, opening the mixer), goes out in the same pass.

What the Digitone pushes today: the notes the sequencer plays (47: track, step, note, velocity, length; the playhead light of a playing step and the note lights), JANK KEY (63), JANK OPEN (64), LINK REQUEST (66), and MIDI real-time (the clock: the playhead between notes). **Not pushed**: the step page (a step set or cleared on the Digitone), the active track, mute / solo, the loop and its mask, the playing / next pattern (these are in the LIVE STATUS, protocol 7+, read 4 a second), the chain.

What Jank reads, and when: LIVE STATUS 4 a second (protocol 7) or every JDL_KEEPALIVE_MS; STEPS at once at a track or page switch (then every 60 ms, 6 tries, until the pages are in), 60 ms after a STEP / LOOP write of its own, at once when a pushed note plays on a step the page shows empty (set on the Digitone; at most every 100 ms), else a slow fallback of 1 a second (2 requests a second for two pages); MIXER 300 ms on the mixer page (at once on opening); **with a Digitone on LIVE STATUS protocol 11 (124 bytes, below) STEPS, MIXER and FOLLOW stop being timed: see the signal table, the fallbacks are STEPS every 5 s, MIXER every 2 s, and no FOLLOW request**; SCALE once a second in Note and the step modes only; the Session page one request a pass, 60 ms apart, and nothing when it is closed; FOLLOW 250 ms; TRANSPORT read 500 ms only before protocol 7. **The lpcmd commands add** one GRID read when live control comes up (once a connection: it also tells whether the Digitone has them), one GRID read 60 ms after each press of scene 3 and one after a track switch in per-track mode (none in per-pattern mode), one STEP NOTES read at the start of a chord hold and one 80 ms after each of its keys, one STEPS read 60 ms after a step mute; **nothing in the quiet state** (measured with the 60 s simulation of `tests/test_dn2live.c`, `test_the_lpcmd_commands_add_no_request_to_the_quiet_state`: 354 requests in 60 s on protocol 11 with and without them, as before; the one probe comes in the connect window).

Worst case, requests a second: steady about 11 (status 4 + FOLLOW 4 + STEPS 2 + SCALE 1, or the mixer page 4 + 4 + 3.3); a track switch adds at most 12 requests in its first 0.4 s; a Digitone that answers nothing: LIVE ON 1 a second and nothing else; one that answers "not live" to everything: at most 14 in the first second, then at most 2. **Protocol 11 (change signals, dn2-wishes live-control.md Stage 12), steady worst case: about 6 a second (step page: LIVE STATUS 4 + STEPS 0.4 + MIXER 0.5 for the masks + SCALE 1 = 5.9; mixer page 4 + 0.5 = 4.5; FOLLOW 0).** A Digitone-side edit shows within 250 ms (the next LIVE STATUS) plus one round trip (the STEPS read goes out in the same pass as the answer); raising LIVE STATUS to 8 a second on the step and mixer pages was left out, it would take the total to about 10 a second. A Digitone on protocol 10 or older keeps the rates above unchanged.

| LIVE STATUS byte (protocol 11, 124 bytes; protocol 12, 125 bytes; protocol 14, 131 bytes) | meaning | what Jank does |
|---|---|---|
| 119 edit counter | any step / note / trig edit of the UI pattern | read STEPS (the shown pages) at once |
| 120 active track 0..15 | the Digitone's UI track | FOLLOW takes it (no TRACK read); a status older than Jank's last select is ignored |
| 121 mute / solo counter | the mute or solo mask changed | read MIXER at once (also once when the page opens) |
| 122 loop / length counter | page mask, loop, pattern length, track mode / length | read STEPS at once |
| 123 UI pattern index | 255 out of range | a change reads STEPS at once |
| 124 mixer counter (protocol 12, 125 bytes) | any track's VOL, PAN, DEL, REV, CHR or LEVEL changed (panel encoder, MIXER SET, pattern / kit load; compared by the Digitone's UI pass) | read MIXER once, at once, while the mixer page or the masks need it (otherwise the read waits and happens once when the page opens); protocol 11 and older do not have the byte (it is ignored) |
| 125 cue mode on, 126 mode, 127..128 cued tracks, 129 knob A, 130 knob B (protocol 14, 131 bytes; 125, 129 and 130 are read and kept, the pads use 126..128) | `u8 mode` (0 off, 1 dim, 2 bright), `u16 mask` big-endian (bit t = track t + 1, one bit, 0 when off); a cue change also moves byte 121 | the Mixer overview's cue pads show it (no request: it rides on the status poll); read only when the protocol says 13 and the answer has 128 bytes, protocol 13 and older: the cue pads stay local |

**CUE SET (76, protocol 14; written to the DN2 session's spec, untested on hardware)**: request `u8 mode (0 off, 1 dim, 2 bright), u16 mask` (big-endian, bit t = track t + 1, at most one bit, 0 = off) -> reply the same 3 bytes (the state after); no data would be a read, Jank never sends one. Sent only to a live Digitone whose last status was protocol 14 (`jdl_cue_set`; a mode over 2 or more than one bit is never sent): one request per pad action (the tap pair), no periodic request and no retry; status 2 (bad argument) or 5 ends that request (`cue_set_refused`, live control stays up), status 4 is live control's usual (LIVE ON again). Jank sends dim (1) only; bright (2) can be set on the Digitone's panel and shows the same pink. Counted with the writes in `hostdiag_rate`. tests/test_dn2live.c, test_lpmix.c, test_lpapp.c.

**STEP ops 3 / 4 and the lpcmd commands (the DN2 session's dn2-wishes branch `claude/lpcmd`, `docs/design/live-control/live-control.md` "Stage 14"; written to its spec, NOT tried on a real Digitone, not merged there; LIVE STATUS is not changed by it, so the protocol number does not tell: Jank learns it from the answers)**:

- **STEP (48) op 3 ADD / op 4 REMOVE**: the request is STEP's (`u8 track, u8 step, u8 op, u8 note, u8 vel, u8 len`, vel / len 255 the track's), the reply `u8 track, u8 step, u8 op, u8 writes waiting`. ADD puts the note into the step's chord (a note already there is left, status 0; a step with no trig gets one as op 2 does); REMOVE takes one out (a missing note, or a step with no trig: nothing; the last note takes the trig away). A chord of 8 answers an ADD with status 2; 4 not live (7 remote off), 5 queue full. The chord gesture sends them (`JDL_STEP_ADD` / `JDL_STEP_REMOVE`), up to 8 notes.
- **How an older Digitone is told from one that has them** (`jdl.lpcmd`: unknown, yes, no): a status 0 to any of ops 3 / 4, STEP NOTES, STEP MUTE or GRID SPEED says YES. While it is not known to have them, a status 2 to one of them is a build without them and that command is latched off (`chord_ok`, `notes_ok`, `mute_ok`, `grid_ok`; none is sent again until the connection starts afresh); a refused first STEP NOTES read or GRID SPEED read (the probes) latches all of them. Once YES, a status 2 is that one request refused (a full chord, a mute of a step with no trig): counted, nothing latched. What the User sees on a Digitone without them: the chord gesture sets or clears the one note (NO CHORD EDIT on a step with a chord), as before.
- **STEP NOTES (74)**: request `u8 track, u8 step` -> reply `u8 track, u8 step, u8 n (0..8)`, then n x `{u8 note, u8 vel, u8 len}`; the first is the main note, vel / len 255 are the track's, n 0 a step with no trig; status 2 for a bad argument; needs only REMOTE CONTROL on (7 otherwise). **When Jank reads it** (`jlapp_step_notes_due`, `jlst_take_notes_due`, `usb_lp.c`): **once when a step is held in the chord gesture, and once 80 ms (`JLST_NOTES_AFTER_MS`) after each key of the hold** (the Digitone applies a write at its next UI pass; the STEPS read after a write goes at 60 ms); never periodically, no new request without a hold: the quiet rate is unchanged. The answer (`jlapp_on_step_notes`) lists all the notes of the held step (`jdl_step.listed`), so every one is lit PINK and a key removes any of them; an answer for another step, track or after the hold ended is dropped, and so is one that is older than the last key (a newer read is due). A STEPS page that comes in during the hold keeps the list while its trig and note count agree. A refusal (status 2) of the first read says the Digitone has no lpcmd (see above): no more reads, the chord ops off.
- **STEP MUTE (75)**: request `u8 track, u8 step, u8 mute (1 muted, 0 on)` -> STEP's reply (`u8 track, u8 step, u8 mute, u8 writes waiting`). The step keeps its note and its trig and does not play. Status 2: a bad argument, or a mute (1) of a step with no trig (nothing to mute); 4 / 7 not live; 5 queue full. Mute held + a step pad (`JLAPP_ACT_STEP_MUTE`, a step with a trig only: the press shows the toggle at once) sends it, and the page is read 60 ms later like after a STEP write. **The muted bit comes from STEPS**: the 16-bit trig flags' bit 2 (`flags & 4`, `jdl_step.muted`: `0x0381` a note trig, `0x0385` the same muted; stock's own trig mute, so it is also read from a Digitone without lpcmd; a muted step is RED_THIRD). (Before the lpcmd work the Digitone page set `muted` to a constant 0 though the bit is there.) A status 2 after the host believed the step had a trig (the Digitone's view differs): counted (`jdl.mute_refused`), nothing is said or sent again, the next page read puts the pad right (no message loop); a status 2 from a Digitone not yet known to have lpcmd is a build without STEP MUTE: `mute_ok` 0, the press then says NO STEP MUTE.
- **GRID SPEED (73)**: request `u8 track` reads, `u8 track, u8 grid` (0 1/4, 1 1/8, 2 1/16, 3 1/32: `enum jlapp_grid`) sets; both reply `u8 track, u8 grid (the division now, 255 = another speed), u8 speed index (0..6), u8 mode (1 per-track speeds, 0 one pattern speed)`. **After a set the reply still shows the OLD value** (the write is queued for the Digitone's UI pass): Jank takes only the answers to its READS (`jdl.grid_read_seq`), and reads again 60 ms after each set (`usb_lp.c`, one request; the same delay as the STEPS read after a write). Status 2: a bad argument; 4 / 7 not live (set only); 5 queue full (that set only). Speed index to division: 1/32 = 0, 1/16 = 2, 1/8 = 4, 1/4 = 5; the indexes 1, 3 and 6 read as 255. Scene 3 steps 1/4 -> 1/8 -> 1/16 -> 1/32 -> 1/4 on the current track (`JLAPP_ACT_GRID`); in per-pattern mode that is every track (message `GRID 1/8 ALL`). The first GRID read of a connection (`jdl_probe_grid`, the current track) doubles as the probe for the lpcmd commands.
- **What there is not**: no UNDO / REDO command (the Digitone has none: `JLAPP_UNDO` stays 0, scenes 1 and 2 dark; a chord hold's `len` 1 "first of a hold" has no effect there).

The first status of a connection is a baseline, not a change. Not covered by the counters (the slow fallbacks and the pushed-note stale read remain): copy / paste / clear, live-record writes, a project load, 256 changes between two statuses; fader values moved on the Digitone (volume, pan, sends) show within the 2 s MIXER fallback on protocol 11; **on protocol 12 the mixer counter (byte 124) reads MIXER at once and the MIXER fallback is 5 s** (`jdl_mixer_fallback_ms`; protocol 11 keeps 2 s, older 300 ms). Jank's own STEP write bumps the edit counter, so it is read back twice (60 ms after the write and at the next status). tests/test_dn2live.c counts requests over 60 s of 1 ms passes, answered, unanswered and "not live".
