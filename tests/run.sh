#!/bin/bash
# Host tests. Binaries and coverage go to the scratch folder, never into the checkout.
# Needs only a C compiler. The cross-check reads Optimist's fm1-base sources at test time: FM1BASE, default ../optimist/fm1base.
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${JANK_SCRATCH:-$HERE/worktrees/jank-scratch}/hosttest"
mkdir -p "$OUT"
CC="${CC:-cc}"
BASEFLAGS="-std=c11 -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all"
FLAGS="$BASEFLAGS -I$HERE/core"

CORE="$HERE/core/jank_core.c $HERE/core/jank_ctl.c $HERE/core/jank_ui.c $HERE/core/jank_home.c $HERE/core/jank_usbrole.c $HERE/core/jank_hold.c $HERE/core/jank_fold.c $HERE/core/jank_lat.c $HERE/core/jank_nets.c"
LINK="$HERE/third_party/link/link.c $HERE/core/jank_start.c"
for t in core ctl ui lat nets; do
    "$CC" $FLAGS "$HERE/tests/test_$t.c" $CORE -o "$OUT/test_$t"
    "$OUT/test_$t"
done
# The device's screen, menus and buttons against the browser emulator's own pixels (tests/oled_ref: gen_cases.js runs
# player.html's code in node; PLAYER_HTML set = make the cases again from it and check they are the ones kept here), and
# the LED language of a unit without a screen. No contraction into fused multiply-adds: the emulator's numbers are
# JavaScript's, rounded after each operation.
OLED="$HERE/core/jank_oled_gfx.c $HERE/core/jank_oled_menu.c $HERE/core/jank_oled_press.c $HERE/core/jank_oled_draw.c $HERE/core/jank_oled_lcd2.c $HERE/core/jank_bigfont.c $HERE/core/jank_bigfont_tables.c $HERE/core/jank_oled_qr.c $HERE/core/jank_oled_input.c"
if [ -n "${PLAYER_HTML:-}" ]; then
    node "$HERE/tests/oled_ref/gen_cases.js" "$PLAYER_HTML" > "$OUT/oled_cases.txt"
    cmp "$OUT/oled_cases.txt" "$HERE/tests/oled_ref/cases.txt" || { echo "oled: tests/oled_ref/cases.txt is not what $PLAYER_HTML draws: make it again"; exit 1; }
fi
# the colour layout's references come from ui/oled.js itself: made again here, they must be the ones kept (else: make them again and
# look at what the C layout does with the change)
if command -v node >/dev/null; then
    node "$HERE/scripts/gen_bigfont.js" > "$OUT/jank_bigfont_tables.c"
    cmp "$OUT/jank_bigfont_tables.c" "$HERE/core/jank_bigfont_tables.c" || { echo "core/jank_bigfont_tables.c is not what ui/bigfont.js says: node scripts/gen_bigfont.js > core/jank_bigfont_tables.c"; exit 1; }
    node "$HERE/tests/oled_ref/gen_cases.js" --ink > "$OUT/oled_cases_ink.txt" 2>/dev/null
    cmp "$OUT/oled_cases_ink.txt" "$HERE/tests/oled_ref/cases_ink.txt" || { echo "oled: tests/oled_ref/cases_ink.txt is not what ui/oled.js draws: make it again (gen_cases.js --ink)"; exit 1; }
fi
"$CC" $FLAGS -ffp-contract=off "$HERE/tests/test_oled.c" $OLED -o "$OUT/test_oled"
"$OUT/test_oled" "$HERE/tests/oled_ref/cases.txt" "$HERE/tests/oled_ref/cases_ink.txt"
# The same screens as a Digitone II's text page (live control JANK PAGE), and every page of it written out to read (dn2_pages.txt).
"$CC" $FLAGS -ffp-contract=off "$HERE/tests/test_oled_text.c" "$HERE/core/jank_oled_text.c" $OLED -o "$OUT/test_oled_text"
"$OUT/test_oled_text"
"$CC" $FLAGS -ffp-contract=off "$HERE/tests/dump_oled_text.c" "$HERE/core/jank_oled_text.c" $OLED -o "$OUT/dump_oled_text"
"$OUT/dump_oled_text" "$OUT/dn2_pages.txt"
"$CC" $FLAGS -ffp-contract=off "$HERE/tests/test_led.c" "$HERE/core/jank_led.c" $OLED $CORE -o "$OUT/test_led"
"$OUT/test_led"
"$CC" $FLAGS "$HERE/tests/test_clock.c" "$HERE/core/jank_clock.c" -o "$OUT/test_clock"
"$CC" $FLAGS "$HERE/tests/test_clockout.c" "$HERE/core/jank_clockout.c" -o "$OUT/test_clockout"
"$OUT/test_clockout"
"$CC" $FLAGS "$HERE/tests/test_dacvol.c" "$HERE/core/jank_dacvol.c" -o "$OUT/test_dacvol"
"$OUT/test_dacvol"
"$CC" $FLAGS "$HERE/tests/test_dacdbg.c" "$HERE/core/jank_dacdbg.c" -o "$OUT/test_dacdbg"
"$OUT/test_dacdbg"
"$CC" $FLAGS "$HERE/tests/test_tlvdac.c" "$HERE/core/jank_tlvdac.c" "$HERE/core/jank_dacvol.c" -o "$OUT/test_tlvdac"
"$OUT/test_tlvdac"
"$CC" $FLAGS "$HERE/tests/test_dacring.c" "$HERE/core/jank_dacring.c" -o "$OUT/test_dacring"
"$OUT/test_dacring"
"$CC" $FLAGS "$HERE/tests/test_lcd.c" "$HERE/core/jank_lcd.c" -o "$OUT/test_lcd"
"$OUT/test_lcd"
"$CC" $FLAGS "$HERE/tests/test_sysex.c" "$HERE/core/jank_sysex.c" -o "$OUT/test_sysex"
"$CC" $FLAGS "$HERE/tests/test_net.c" "$HERE/core/jank_net.c" -o "$OUT/test_net"
"$CC" $FLAGS "$HERE/tests/test_ota.c" "$HERE/core/jank_ota.c" -o "$OUT/test_ota"
"$OUT/test_ota"
"$CC" $FLAGS "$HERE/tests/test_panic.c" "$HERE/core/jank_panic.c" -o "$OUT/test_panic"
"$OUT/test_panic"
"$CC" $FLAGS "$HERE/tests/ota_replay.c" "$HERE/core/jank_ota.c" -o "$OUT/ota_replay"
python3 "$HERE/tests/test_ota.py" "$OUT/ota_replay" "$OUT/ota"
python3 "$HERE/tests/test_ctl_script.py"
python3 "$HERE/tests/test_jankwifi.py"
python3 "$HERE/tests/test_jankota.py"
python3 "$HERE/tests/test_otakey.py"
"$OUT/test_net"
"$OUT/test_sysex"
# the HOME line and the made-up JANK drive that streams jank.bin into the spare slot
"$CC" $FLAGS "$HERE/tests/test_home.c" $CORE -o "$OUT/test_home"
"$OUT/test_home"
"$CC" $FLAGS "$HERE/tests/test_vdrive.c" "$HERE/core/jank_vdrive.c" "$HERE/core/jank_ota.c" -o "$OUT/test_vdrive"
"$OUT/test_vdrive"
"$OUT/test_clock"
if [ -f "$HERE/core/jank_peer.c" ]; then
    "$CC" $FLAGS -I"$HERE/third_party/link" "$HERE/tests/test_peer.c" "$HERE/core/jank_peer.c" "$HERE/core/jank_clock.c" $CORE $LINK -o "$OUT/test_peer"
    "$OUT/test_peer"
    "$CC" $FLAGS -I"$HERE/third_party/link" "$HERE/tests/test_legs.c" "$HERE/core/jank_peer.c" "$HERE/core/jank_core.c" "$HERE/core/jank_start.c" "$HERE/core/jank_clock.c" "$HERE/third_party/link/link.c" -o "$OUT/test_legs"
    "$OUT/test_legs"
fi

# USB host mode: the port's role, the TUSB320 CC chip, a hosted device's audio descriptors and its PCM.
"$CC" $FLAGS "$HERE/tests/test_usbrole.c" "$HERE/core/jank_usbrole.c" -o "$OUT/test_usbrole"
"$CC" $FLAGS "$HERE/tests/test_usbhost.c" "$HERE/core/jank_usbhost.c" "$HERE/core/jank_usbrole.c" -o "$OUT/test_usbhost"
"$OUT/test_usbhost"
"$OUT/test_usbrole"
"$CC" $FLAGS "$HERE/tests/test_tusb320.c" "$HERE/core/jank_tusb320.c" -o "$OUT/test_tusb320"
"$OUT/test_tusb320"
"$CC" $FLAGS -I"$HERE/firmware/main" "$HERE/tests/test_uacdesc.c" "$HERE/core/jank_uacdesc.c" -o "$OUT/test_uacdesc"
"$OUT/test_uacdesc"
"$CC" $FLAGS "$HERE/tests/test_midiq.c" "$HERE/core/jank_midiq.c" -o "$OUT/test_midiq"
"$OUT/test_midiq"
"$CC" $FLAGS "$HERE/tests/test_lpx.c" "$HERE/core/jank_lpx.c" -o "$OUT/test_lpx"
"$OUT/test_lpx"
"$CC" $FLAGS "$HERE/tests/test_lpnote.c" "$HERE/core/jank_lpnote.c" -o "$OUT/test_lpnote"
"$OUT/test_lpnote"
"$CC" $FLAGS "$HERE/tests/test_lpscales.c" "$HERE/core/jank_lpscales_dn2.c" -o "$OUT/test_lpscales"
"$OUT/test_lpscales"
"$CC" $FLAGS "$HERE/tests/test_lpapp.c" "$HERE/core/jank_lpapp.c" "$HERE/core/jank_lpsess.c" "$HERE/core/jank_lpsessapp.c" "$HERE/core/jank_lptrans.c" "$HERE/core/jank_lpstep.c" "$HERE/core/jank_lpmix.c" "$HERE/core/jank_lpnote.c" "$HERE/core/jank_lpscales_dn2.c" "$HERE/core/jank_lpx.c" -o "$OUT/test_lpapp"
"$OUT/test_lpapp"
"$CC" $FLAGS "$HERE/tests/test_lpstep.c" "$HERE/core/jank_lpstep.c" "$HERE/core/jank_lpnote.c" "$HERE/core/jank_lpscales_dn2.c" "$HERE/core/jank_lpx.c" -o "$OUT/test_lpstep"
"$OUT/test_lpstep"
"$CC" $FLAGS "$HERE/tests/test_lpmix.c" "$HERE/core/jank_lpmix.c" "$HERE/core/jank_lpx.c" "$HERE/core/jank_dn2live.c" "$HERE/core/jank_dn2live9.c" "$HERE/core/jank_dn2rpc.c" -o "$OUT/test_lpmix"
"$OUT/test_lpmix"
"$CC" $FLAGS "$HERE/tests/test_lpsess.c" "$HERE/core/jank_lpsess.c" "$HERE/core/jank_lpsessapp.c" "$HERE/core/jank_lptrans.c" "$HERE/core/jank_lpapp.c" "$HERE/core/jank_lpstep.c" "$HERE/core/jank_lpmix.c" "$HERE/core/jank_lpnote.c" "$HERE/core/jank_lpscales_dn2.c" "$HERE/core/jank_lpx.c" "$HERE/core/jank_dn2live.c" "$HERE/core/jank_dn2live9.c" "$HERE/core/jank_dn2rpc.c" -o "$OUT/test_lpsess"
"$OUT/test_lpsess"
"$CC" $FLAGS "$HERE/tests/test_lptrans.c" "$HERE/core/jank_lptrans.c" "$HERE/core/jank_lpsess.c" "$HERE/core/jank_lpsessapp.c" "$HERE/core/jank_lpapp.c" "$HERE/core/jank_lpstep.c" "$HERE/core/jank_lpmix.c" "$HERE/core/jank_lpnote.c" "$HERE/core/jank_lpscales_dn2.c" "$HERE/core/jank_lpx.c" -o "$OUT/test_lptrans"
"$OUT/test_lptrans"
"$CC" $FLAGS "$HERE/tests/test_lpprefs.c" "$HERE/core/jank_lpprefs.c" "$HERE/core/jank_lpapp.c" "$HERE/core/jank_lpsess.c" "$HERE/core/jank_lpsessapp.c" "$HERE/core/jank_lptrans.c" "$HERE/core/jank_lpstep.c" "$HERE/core/jank_lpmix.c" "$HERE/core/jank_lpnote.c" "$HERE/core/jank_lpscales_dn2.c" "$HERE/core/jank_lpx.c" -o "$OUT/test_lpprefs"
"$OUT/test_lpprefs"
"$CC" $FLAGS "$HERE/tests/test_lpout.c" "$HERE/core/jank_lpout.c" -o "$OUT/test_lpout"
"$OUT/test_lpout"
# The Launchpad core on another unit (docs/launchpad.md, "Using the core on another unit"): no C library header in any jank_lp* file; the FM-1's file set copied as it
# copies it (its own scales: tests/lpunit/), built as ONE unit (tests/lpunit_unity.c) freestanding with only the compiler's stddef / stdint, then tested with its
# configuration (15 tracks, 4 clip columns, Record, Delete, Undo, Grid speed and the step mute, the X alone, no fixed velocity, no remembered settings) and with 4 tracks.
if grep -l '#include <\(string\|stdio\|stdarg\|stdlib\)\.h>' "$HERE"/core/jank_lp*.[ch]; then echo "lpunit: a C library header in the Launchpad core (above)"; exit 1; fi
U="$OUT/lpunit"
rm -rf "$U" && mkdir -p "$U"
cp "$HERE"/core/jank_lp{unit,str,act,app_int}.h "$HERE"/core/jank_dn2live.h "$HERE"/core/jank_lp{x,note,app,step,mix,clips}.[ch] "$HERE"/tests/lpunit/jank_lpscales.[ch] "$U"/
FM1="-DJLN_TRACKS=15 -DJLCL_TRACKS=4 -DJLAPP_CLIPS=1 -DJLAPP_RECORD=1 -DJLAPP_ERASE=1 -DJLAPP_UNDO=1 -DJLX_ONLY_X=1 -DJLAPP_FIXED_VEL=0 -DJLAPP_GRID=1 -DJLAPP_STEP_MUTE=1 -DJLAPP_RECHOLD_UNIT=1 -DJLAPP_CHORD_MAX=4u -DJDL_CHORD_NOTES=4u -include $HERE/tests/lpunit/fm1_text.h"
SYSINC="$("$CC" -print-resource-dir 2>/dev/null)/include"   # clang's own headers (gcc: -print-file-name=include)
[ -d "$SYSINC" ] || SYSINC="$("$CC" -print-file-name=include)"
"$CC" -std=c11 -fsyntax-only -ffreestanding -nostdinc -isystem "$SYSINC" -Wall -Wextra -Werror $FM1 -I"$U" "$HERE/tests/lpunit_unity.c"
"$CC" $BASEFLAGS $FM1 -I"$U" "$HERE/tests/test_lpunit.c" -o "$OUT/test_lpunit"
"$OUT/test_lpunit"
"$CC" $BASEFLAGS -DJLN_TRACKS=4 -DJLAPP_CLIPS=1 -I"$U" "$HERE/tests/test_lpunit.c" -o "$OUT/test_lpunit4"
"$OUT/test_lpunit4"
# The unit chosen at run time (JLAPP_UNIT_RT 1, jank_lpunit.h: one core on the FM-1 drives the FM-1 or a Digitone II, the User 2026-12-04): the same checks pass with jank's Digitone tests driving
# jlunit_dn2 (tests/lprt_dn2.h) and the FM-1's driving its descriptor (tests/lpunit/lprt_fm1.h); the core built apart (the tests' shims never reach it), freestanding for the FM-1, -Wundef.
RTO="$OUT/rtobj" && rm -rf "$RTO" && mkdir -p "$RTO/dn2" "$RTO/fm1"
RTDN2=""
for f in jank_lpapp jank_lpsess jank_lpsessapp jank_lptrans jank_lpclips jank_lpstep jank_lpmix jank_lpnote jank_lpscales_dn2 jank_lpx jank_dn2live jank_dn2live9 jank_dn2rpc; do
    "$CC" $FLAGS -Wundef -DJLAPP_UNIT_RT=1 -c "$HERE/core/$f.c" -o "$RTO/dn2/$f.o"
    RTDN2="$RTDN2 $RTO/dn2/$f.o"
done
for t in lpapp lpsess lptrans; do
    "$CC" $FLAGS -DJLAPP_UNIT_RT=1 -include "$HERE/tests/lprt_dn2.h" "$HERE/tests/test_$t.c" $RTDN2 -o "$OUT/test_${t}_rt"
    "$OUT/test_${t}_rt"
done
U="$OUT/lpunit_rt"
rm -rf "$U" && mkdir -p "$U"
cp "$HERE"/core/jank_lp{unit,str,act,app_int}.h "$HERE"/core/jank_dn2live.h "$HERE"/core/jank_lp{x,note,app,step,mix,clips,sess,trans,switch}.[ch] "$HERE"/core/jank_lpsessapp.c "$HERE"/tests/lpunit/jank_lpscales.[ch] "$HERE"/tests/lpunit/lprt_fm1.h "$U"/
FM1RT="-DJLAPP_UNIT_RT=1 -DJLCL_TRACKS=4 -DJLAPP_RECORD=1 -DJLAPP_ERASE=1 -DJLX_ONLY_X=1 -DJLAPP_FIXED_VEL=0 -DJLAPP_GRID=1 -DJLAPP_STEP_MUTE=1 -include $HERE/tests/lpunit/fm1_text.h"
RTFM1=""
for f in jank_lpx jank_lpnote jank_lpscales jank_lpstep jank_lpmix jank_lpapp jank_lpclips jank_lpsess jank_lpsessapp jank_lptrans jank_lpswitch; do
    "$CC" -std=c11 -fsyntax-only -ffreestanding -nostdinc -isystem "$SYSINC" -Wall -Wextra -Werror -Wundef $FM1RT -I"$U" "$U/$f.c"
    "$CC" $BASEFLAGS -Wundef $FM1RT -I"$U" -c "$U/$f.c" -o "$RTO/fm1/$f.o"
    RTFM1="$RTFM1 $RTO/fm1/$f.o"
done
"$CC" $BASEFLAGS $FM1RT -I"$U" "$HERE/tests/test_lpunit.c" $RTFM1 -o "$OUT/test_lpunit_rt"
"$OUT/test_lpunit_rt"
# The unit switch (core/jank_lpswitch.h: Session held + scene 1 the FM-1, scene 2 the Digitone): the two run-time units side by side
"$CC" $FLAGS -Wundef $FM1RT "$HERE/tests/test_lpswitch.c" "$HERE"/core/jank_lp{switch,app,sess,sessapp,trans,clips,step,mix,note,scales_dn2,x}.c "$HERE/tests/lpunit/jank_lpscales.c" -o "$OUT/test_lpswitch"
"$OUT/test_lpswitch"
# Two run-time units side by side, events interleaved: each does what it does alone (no state shared between units)
"$CC" $FLAGS -Wundef $FM1RT "$HERE/tests/test_lprt.c" "$HERE"/core/jank_lp{app,sess,sessapp,trans,clips,step,mix,note,scales_dn2,x}.c "$HERE/tests/lpunit/jank_lpscales.c" -o "$OUT/test_lprt"
"$OUT/test_lprt"
# ... and as the FM-1 compiles it: ONE translation unit in its order (tests/lpunit/fm1_unity_rt.c), freestanding: a static name used in two files fails here
U="$OUT/fm1unity"
rm -rf "$U" && mkdir -p "$U"
cp "$HERE"/core/jank_*.h "$HERE"/core/jank_lp*.c "$HERE"/core/jank_dn2rpc.c "$HERE"/core/jank_dn2live.c "$HERE"/core/jank_dn2live9.c "$HERE"/core/jank_dn2menu.c "$HERE"/tests/lpunit/jank_lpscales.[ch] "$HERE"/tests/lpunit/fm1_unity_rt.c "$U"/
"$CC" -std=c11 -fsyntax-only -ffreestanding -nostdinc -isystem "$SYSINC" -Wall -Wextra -Werror -Wundef $FM1RT -DJDL_STAGE9=1 -DJLPD2_DIAG=0 -I"$U" "$U/fm1_unity_rt.c"
echo "fm1_unity_rt: one translation unit, freestanding: compiles"
# The Digitone side (core/jank_lpdn2.h, was usb_lp.c's) against a fake Digitone: what goes out on its queue, its answers, the host's session and screen
"$CC" $FLAGS -Wundef "$HERE/tests/test_lpdn2.c" "$HERE"/core/jank_lp{dn2,app,sess,sessapp,trans,step,mix,note,scales_dn2,x,out}.c "$HERE"/core/jank_dn2{live,live9,rpc}.c -o "$OUT/test_lpdn2"
"$OUT/test_lpdn2"
"$CC" $FLAGS "$HERE/tests/test_dn2rpc.c" "$HERE/core/jank_dn2rpc.c" -o "$OUT/test_dn2rpc"
"$OUT/test_dn2rpc"
"$CC" $FLAGS "$HERE/tests/test_dn2live.c" "$HERE/core/jank_dn2live.c" "$HERE/core/jank_dn2live9.c" "$HERE/core/jank_dn2rpc.c" -o "$OUT/test_dn2live"
"$OUT/test_dn2live"
# stage 9: the JANK page, the keys, OPEN, LINK MODE (the protocol), and the menu / LINK MODE logic between the page and the Digitone
"$CC" $FLAGS "$HERE/tests/test_dn2live9.c" "$HERE/core/jank_dn2live.c" "$HERE/core/jank_dn2live9.c" "$HERE/core/jank_dn2rpc.c" -o "$OUT/test_dn2live9"
"$OUT/test_dn2live9"
"$CC" $FLAGS "$HERE/tests/test_dn2menu.c" "$HERE/core/jank_dn2menu.c" "$HERE/core/jank_dn2live.c" "$HERE/core/jank_dn2live9.c" "$HERE/core/jank_dn2rpc.c" -o "$OUT/test_dn2menu"
"$OUT/test_dn2menu"
"$CC" $FLAGS "$HERE/tests/test_fsclamp.c" "$HERE/core/jank_fsclamp.c" -o "$OUT/test_fsclamp"
"$OUT/test_fsclamp"
"$CC" $FLAGS "$HERE/tests/test_hostfilter.c" "$HERE/core/jank_hostfilter.c" -o "$OUT/test_hostfilter"
"$OUT/test_hostfilter"
"$CC" $FLAGS "$HERE/tests/test_hostdiag.c" "$HERE/core/jank_hostdiag.c" "$HERE/core/jank_hostfilter.c" -o "$OUT/test_hostdiag"
"$OUT/test_hostdiag"
# ESP-IDF's HCD with the shared control channels patch (scripts/patch_idf_usb.sh), over a simulated controller. The project's ESP-IDF:
# IDF_PATH, default the scratch folder's esp-idf. ESP-IDF's two files get ESP-IDF's own warning options (tools/cmake/build.cmake).
IDF_PATH="${IDF_PATH:-${JANK_SCRATCH:-$HERE/worktrees/jank-scratch}/esp-idf}"
[ -f "$IDF_PATH/components/usb/hcd_dwc.c" ] || { echo "hcd: no ESP-IDF at $IDF_PATH (set IDF_PATH or JANK_SCRATCH)"; exit 1; }
IDF_PATH="$IDF_PATH" "$HERE/scripts/patch_idf_usb.sh" "$OUT/idfusb" > /dev/null
IDFUSB="$OUT/idfusb/third_party/usb"
IDFWARN="-std=gnu17 -Wall -Werror -Wno-error=unused-function -Wno-error=unused-variable -Wno-error=unused-but-set-variable -Wno-error=deprecated-declarations -Wextra -Wno-error=extra -Wno-unused-parameter -Wno-sign-compare"
HCDINC="-I$HERE/tests/hcd_ctrlchan/include -I$HERE/tests/hcd_ctrlchan -I$IDFUSB/private_include -I$IDFUSB/include"
for f in hcd_dwc usb_private; do
    "$CC" $IDFWARN -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all $HCDINC -c "$IDFUSB/$f.c" -o "$OUT/hcd_$f.o"
done
"$CC" $BASEFLAGS $HCDINC "$HERE/tests/test_hcd_ctrlchan.c" "$HERE/tests/hcd_ctrlchan/stub_hcd.c" "$OUT/hcd_hcd_dwc.o" "$OUT/hcd_usb_private.o" -o "$OUT/test_hcd_ctrlchan"
"$OUT/test_hcd_ctrlchan"
"$CC" $FLAGS "$HERE/tests/test_sha256.c" "$HERE/core/jank_sha256.c" -o "$OUT/test_sha256"
"$OUT/test_sha256"
"$CC" $FLAGS "$HERE/tests/test_wota.c" "$HERE/core/jank_wota.c" "$HERE/core/jank_sha256.c" -o "$OUT/test_wota"
"$OUT/test_wota"
"$CC" $FLAGS "$HERE/tests/test_wsvc.c" "$HERE/core/jank_wsvc.c" "$HERE/core/jank_net.c" -o "$OUT/test_wsvc"
"$OUT/test_wsvc"
"$CC" $FLAGS "$HERE/tests/test_pcm.c" "$HERE/core/jank_pcm.c" -lm -o "$OUT/test_pcm"
"$OUT/test_pcm"
# LINE IN: the ADC framing, the timestamp fit, DC / gain / level, the cell, the cubic resampler and the chain on clicks
"$CC" $FLAGS "$HERE/tests/test_line.c" "$HERE/core/jank_line.c" "$HERE/core/jank_pcm.c" -lm -o "$OUT/test_line"
"$OUT/test_line"

# The USB speaker's descriptor (firmware/main/usb_audio.h: macros only).
"$CC" $FLAGS -I"$HERE/firmware/main" "$HERE/tests/test_uac_desc.c" -o "$OUT/test_uac_desc"
"$OUT/test_uac_desc"

# Sound on the source (AUDIO mode) and the input meter; AUDIO mode's Stop / Start of the outputs.
"$CC" $FLAGS "$HERE/tests/test_live.c" "$HERE/core/jank_live.c" "$HERE/core/jank_hold.c" -lm -o "$OUT/test_live"
"$CC" $FLAGS "$HERE/tests/test_fold.c" "$HERE/core/jank_fold.c" -lm -o "$OUT/test_fold"
# LOW CONFIDENCE: the grid-fit confidence and its gate against beat-listener's live/confidence.py (golden vectors, tests/conf_ref).
"$CC" $FLAGS -I"$HERE/core/beat" "$HERE/tests/test_conf.c" "$HERE/core/jank_conf.c" "$HERE/core/beat/jb_mode.c" -lm -o "$OUT/test_conf"
"$OUT/test_conf" "$HERE/tests/conf_ref"
"$CC" $FLAGS "$HERE/tests/test_prefs.c" "$HERE/core/jank_prefs.c" $CORE -o "$OUT/test_prefs"
"$OUT/test_prefs"
# Advanced beat follow (M2i): the tempo glide, the line confidence and the spectral rate against beat-listener's
# eval/follow_bpm.py, live/follow.py and live/rate.py (golden vectors, tests/follow_ref).
"$CC" $FLAGS -I"$HERE/core/beat" "$HERE/tests/test_follow.c" "$HERE/core/jank_conf.c" "$HERE/core/beat/jb_follow.c" "$HERE/core/beat/jb_mode.c" "$HERE/core/beat/jb_rate.c" "$HERE/core/beat/jb_fe.c" "$HERE/core/beat/beat_model.c" -lm -o "$OUT/test_follow"
"$OUT/test_follow" "$HERE/tests/follow_ref" "$HERE/tests/tempo_ref"
# The tuned follow (M2j): the weak-signal hold, the fast jump, the weak confidence and gate against beat-listener's
# studies/tempo-changes chain (tuned-l16; golden vectors, tests/tempo_ref, scripts/tempo_golden.py).
"$CC" $FLAGS -I"$HERE/core/beat" "$HERE/tests/test_tempo.c" "$HERE/core/jank_conf.c" "$HERE/core/beat/jb_follow.c" "$HERE/core/beat/jb_weak.c" "$HERE/core/beat/jb_lost.c" "$HERE/core/beat/jb_kick.c" "$HERE/core/beat/jb_song.c" "$HERE/core/beat/jb_resume.c" "$HERE/core/beat/beat_model.c" "$HERE/core/beat/jb_mode.c" -lm -o "$OUT/test_tempo"
"$OUT/test_tempo" "$HERE/tests/tempo_ref"
# The robust follower, all-d-f60 (M2m): the comb checks, the DBN's tempo prior, the lock and jump gate, the agreement
# confidence and the coast against beat-listener's studies/follow-robust (golden vectors, tests/robust_ref, scripts/robust_golden.py);
# and SKIP (jb_skip.c: ACT / PAT) with the graded shown confidence (jb_graded.c) against its skip configs (tests/skip_ref, robust_golden.py --skip-out).
"$CC" $FLAGS -I"$HERE/core/beat" "$HERE/tests/test_robust.c" "$HERE/core/jank_conf.c" "$HERE/core/beat/jb_follow.c" "$HERE/core/beat/jb_weak.c" "$HERE/core/beat/jb_mode.c" "$HERE/core/beat/jb_dbn.c" "$HERE/core/beat/jb_comb.c" "$HERE/core/beat/jb_robust.c" "$HERE/core/beat/jb_skip.c" "$HERE/core/beat/jb_graded.c" -lm -o "$OUT/test_robust"
# The tuned follower's graded confidence (jb_graded.h jg_tuned_step): the parts on synthetic beats, and the tuned chain replayed on the real activations
# (tests/beat_ref) and the synthetic tracks (tests/robust_ref) with and without it: the gate and the follower decide exactly the same.
"$CC" $FLAGS -I"$HERE/core/beat" "$HERE/tests/test_graded.c" "$HERE/core/jank_conf.c" "$HERE/core/beat/jb_follow.c" "$HERE/core/beat/jb_weak.c" "$HERE/core/beat/jb_mode.c" "$HERE/core/beat/jb_dbn.c" "$HERE/core/beat/jb_comb.c" "$HERE/core/beat/jb_robust.c" "$HERE/core/beat/jb_skip.c" "$HERE/core/beat/jb_graded.c" -lm -o "$OUT/test_graded"
"$OUT/test_graded" "$HERE/tests/beat_ref" "$HERE/tests/robust_ref"
"$OUT/test_robust" "$HERE/tests/robust_ref" "$HERE/tests/skip_ref"
"$OUT/test_fold"
"$OUT/test_live"

# The beat tracker as the Link session's master.
"$CC" $FLAGS -I"$HERE/third_party/link" "$HERE/tests/test_beatlink.c" "$HERE/core/jank_beatlink.c" "$HERE/core/jank_clock.c" $LINK -lm -o "$OUT/test_beatlink"
"$OUT/test_beatlink"
# AUDIO mode alone: a session of its own led by the tracker, the MIDI clock on its bar line; peers coming and going.
"$CC" $FLAGS -I"$HERE/third_party/link" "$HERE/tests/test_solo.c" "$HERE/core/jank_peer.c" "$HERE/core/jank_beatlink.c" "$HERE/core/jank_hold.c" "$HERE/core/jank_clock.c" $LINK -lm -o "$OUT/test_solo"
"$OUT/test_solo"

# The beat network's weights: madmom's, never in the source (core/beat/beat_weights.h). The blob is made here from madmom's
# model with the Install page's converter (ui/beatw.js), so the results below also check that converter. MADMOM_BEATS_PKL
# names the model (default: the one in beat/.venv's madmom; or madmom's own repository: CPJKU/madmom_models,
# beats/2016/beats_lstm_1.pkl).
MADMOM_BEATS_PKL="${MADMOM_BEATS_PKL:-$(ls "$HERE"/beat/.venv/lib/python3*/site-packages/madmom/models/beats/2016/beats_lstm_1.pkl 2>/dev/null | head -1)}"
[ -n "$MADMOM_BEATS_PKL" ] && [ -f "$MADMOM_BEATS_PKL" ] || { echo "beat: no madmom model: set MADMOM_BEATS_PKL to beats_lstm_1.pkl (madmom's models, beats/2016)"; exit 1; }
node "$HERE/scripts/beat_weights.js" "$MADMOM_BEATS_PKL" "$OUT/beat_weights.bin" >/dev/null
export BEAT_WEIGHTS="$OUT/beat_weights.bin"
# The beat tracker. BEAT_WAV_DIR (mono 44.1 kHz WAVs, see test_beat.c) adds the run on audio against madmom's results.
"$CC" $FLAGS -std=c11 -I"$HERE/core/beat" "$HERE/tests/test_beat.c" "$HERE"/core/beat/*.c -lm -o "$OUT/test_beat"
"$OUT/test_beat" "$HERE/tests/beat_ref"

# The front end's cheap stages (fast sqrt, ...) against their exact references: JB_FE_STAGES makes the stages public.
"$CC" $FLAGS -std=c11 -DJB_FE_STAGES -I"$HERE/core/beat" "$HERE/tests/test_fe_approx.c" "$HERE/core/beat/jb_fe.c" "$HERE/core/beat/jb_lstm.c" "$HERE/core/beat/beat_model.c" "$HERE/core/beat/beat_weights.c" -lm -o "$OUT/test_fe_approx"

# The two-stage FFT kernel the firmware runs (core/beat/jb_fft_r22.c) against the scalar FFT and a double DFT.
"$CC" $FLAGS -std=c11 -I"$HERE/core/beat" "$HERE/tests/test_fft_r22.c" "$HERE/core/beat/jb_fft_r22.c" "$HERE/core/beat/jb_fe.c" "$HERE/core/beat/beat_model.c" -lm -o "$OUT/test_fft_r22"
"$OUT/test_fft_r22"
"$OUT/test_fe_approx"

# AUTO BAR: the downbeat estimator against beat-listener's live/downbeat.py (golden vectors, tests/down_ref).
"$CC" $FLAGS -I"$HERE/core/beat" "$HERE/tests/test_down.c" "$HERE/core/beat/jb_down.c" "$HERE/core/beat/down_model.c" -lm -o "$OUT/test_down"
"$OUT/test_down" "$HERE/tests/down_ref"

FM1BASE="${FM1BASE:-$HERE/../optimist/fm1base}"
if [ ! -f "$FM1BASE/wifi/wifi_jank.c" ]; then echo "crosscheck: no fm1-base Wi-Fi sources at $FM1BASE (set FM1BASE to an Optimist checkout's fm1base)"; exit 1; fi
OPT="$FM1BASE/wifi"
# The harness pulls in Optimist's FM-1 side of the air format at test time only: nothing of it is copied here or shipped.
"$CC" -std=gnu11 -g -O1 -Wall -fsanitize=address,undefined -fno-sanitize-recover=all -I"$HERE/core" -I"$OPT" -I"$HERE/third_party/link" "$HERE/tests/crosscheck_optimist.c" "$HERE/core/jank_peer.c" $CORE $LINK -o "$OUT/crosscheck"
"$OUT/crosscheck"

if command -v node >/dev/null; then
    node "$HERE/tests/test_page.js"
    node "$HERE/tests/test_stick.js"
    node "$HERE/tests/test_lcd2.js"
    node "$HERE/tests/test_box3.js"
    node "$HERE/tests/test_lcd_palette.js"
    node "$HERE/tests/test_player.js"
    node "$HERE/tests/test_tags.js"
    node "$HERE/tests/test_connect.js"
    node "$HERE/tests/test_site.js"
    node "$HERE/tests/test_midiota.js"
    node "$HERE/tests/test_flavour.js"
    node "$HERE/tests/test_installports.js"
else
    echo "page: node not found, control page logic NOT tested"
    exit 1
fi
echo "all host tests passed"
