#!/usr/bin/env bash
# Builds everything and runs every check. Prints one PASS or FAIL line per
# check and a total. Only lines starting with FAIL count as failures.
#
#   scripts/check.sh            all checks
#   CC=gcc scripts/check.sh     with another compiler
set -u
cd "$(dirname "$0")/.."
ROOT=$(pwd)
B=$ROOT/build
CC=${CC:-cc}
CFLAGS="-std=c11 -O1 -Wall -Wextra"
rm -rf "$B"
mkdir -p "$B/obj" "$B/rc" "$B/gen"
WARN=$B/warnings.txt
: > "$WARN"

cc_obj() { "$CC" $CFLAGS -c "$1" -o "$2" 2>>"$WARN"; }
cc_exe() { local out=$1; shift; "$CC" $CFLAGS "$@" -o "$out" 2>>"$WARN"; }

# Run a test program; a crash (killed by a signal) is a FAIL of its own.
run() {
    "$@"
    local rc=$?
    if [ $rc -ge 128 ]; then echo "FAIL crash: $(basename "$1") ${*:2} ended with signal $((rc - 128))"; fi
    return 0
}

# ---- step 11: the Mac app (plans/11-macos-app.md) ----
app_checks() {
    local ad=$B/app dd=$B/app/disc
    mkdir -p "$dd"
    if ! "$B/sh2asm" tests/app/demo.s -o "$ad/demo.prog" 2>"$ad/err" || \
       ! args=$("$B/sh2test" --disc-args tests/app/demo.s "$ad/demo.prog" 2>"$ad/err") || \
       ! "$B/mkdisc" --cue "$dd/demo.cue" $args >/dev/null 2>"$ad/err"; then
        echo "FAIL app/build: cannot make the demo disc: $(cat "$ad/err")"; return
    fi
    if ! scripts/mkapp.sh --frames 120 --out "$ad" "$dd/demo.cue" Demo >"$ad/mkapp.log" 2>&1; then
        grep 'warning:' "$ad/mkapp.log" >>"$WARN"
        echo "FAIL app/build: mkapp.sh failed: $(tail -3 "$ad/mkapp.log")"; return
    fi
    grep 'warning:' "$ad/mkapp.log" >>"$WARN"
    echo "PASS app/build: mkapp.sh made Demo.app from the demo disc (recompiled in two passes)"
    local A=$ad/Demo.app C=$ad/Demo.app/Contents E=$ad/Demo.app/Contents/MacOS/Demo
    local why=""
    plutil -lint "$C/Info.plist" >/dev/null 2>&1 || why="Info.plist does not pass plutil -lint"
    [ -z "$why" ] && [ "$(plutil -extract CFBundleExecutable raw "$C/Info.plist" 2>/dev/null)" != Demo ] && why="CFBundleExecutable is not Demo"
    [ -z "$why" ] && [ "$(plutil -extract CFBundleIdentifier raw "$C/Info.plist" 2>/dev/null)" != org.saturn-recomp.demo ] && why="wrong CFBundleIdentifier"
    [ -z "$why" ] && [ "$(plutil -extract CFBundlePackageType raw "$C/Info.plist" 2>/dev/null)" != APPL ] && why="CFBundlePackageType is not APPL"
    [ -z "$why" ] && [ "$(plutil -extract CFBundleIconFile raw "$C/Info.plist" 2>/dev/null)" != AppIcon ] && why="no CFBundleIconFile"
    [ -z "$why" ] && [ "$(plutil -extract CFBundleDocumentTypes.0.CFBundleTypeExtensions json -o - "$C/Info.plist" 2>/dev/null)" != '["cue","iso","bin"]' ] && why="the disc types it opens are not cue, iso, bin"
    [ -z "$why" ] && [ ! -x "$E" ] && why="no program in Contents/MacOS"
    [ -z "$why" ] && [ ! -s "$C/Resources/AppIcon.icns" ] && why="no AppIcon.icns"
    [ -z "$why" ] && ! cmp -s "$dd/demo.cue" "$C/Resources/disc/demo.cue" && why="the disc's .cue is not in Resources/disc"
    [ -z "$why" ] && ! cmp -s "$dd/demo.bin" "$C/Resources/disc/demo.bin" && why="the file the .cue names is not in Resources/disc"
    [ -z "$why" ] && [ ! -s "$C/Frameworks/libSDL3.0.dylib" ] && why="no SDL3 in Frameworks"
    if [ -n "$why" ]; then echo "FAIL app/bundle: $why"; else echo "PASS app/bundle: Info.plist, program, icon, disc and SDL3 in place"; fi
    why=""
    if otool -L "$E" "$C/Frameworks/libSDL3.0.dylib" | grep -E -q '/opt/homebrew|/usr/local'; then why="a link points outside the bundle: $(otool -L "$E" | grep -E '/opt/homebrew|/usr/local' | head -1)"
    elif otool -l "$E" | grep -A2 LC_RPATH | grep -E -q '/opt/homebrew|/usr/local'; then why="an rpath points at Homebrew"
    elif ! otool -l "$E" | grep -A2 LC_RPATH | grep -q '@executable_path/../Frameworks'; then why="no rpath to Contents/Frameworks"
    elif ! otool -L "$E" | grep -q '@rpath/libSDL3.0.dylib'; then why="the program does not load SDL3 through @rpath"
    fi
    if [ -n "$why" ]; then echo "FAIL app/portable: $why"; else echo "PASS app/portable: nothing in the bundle needs Homebrew"; fi
    if codesign --verify --deep --strict "$A" 2>"$ad/err"; then echo "PASS app/signed: codesign --verify passes"
    else echo "FAIL app/signed: $(cat "$ad/err")"; fi

    # recompiled: the bundle's program runs the demo; nothing left for a third pass
    local out
    out=$("$E" --headless --mute --frames 60 --stats --prefs "$ad/p0" 2>&1)
    if echo "$out" | grep -E -q '^RECOMP master calls=[1-9][0-9]* interp=0 missing=0 changed=0 '; then
        echo "PASS app/recompiled: the demo ran in recompiled code only ($(echo "$out" | grep '^RECOMP master' | cut -d' ' -f3))"
    else
        echo "FAIL app/recompiled: $(echo "$out" | tr '\n' ' ')"
    fi

    # backup RAM: two runs with an empty prefs folder count 1 boot, then 2 more
    # (the second run is reset with Cmd-R, which saves and boots again)
    local P=$ad/p1 bup=$ad/p1/backup/T-00000_V1000.bup
    if "$E" --headless --mute --frames 20 --prefs "$P" --screenshot "$ad/demo1.png" 2>"$ad/err"; then
        run "$B/pngcmp" app/backup-run1 "$ad/demo1.png" tests/app/ref/demo1.png \
            0,0=000050 319,111=000050 0,112=282828 0,209=282828 0,210=00F800 319,223=00F800
    else echo "FAIL app/backup-run1: $(cat "$ad/err")"; fi
    if "$E" --headless --mute --frames 20 --prefs "$P" --keys 8:+cmd+R,9:-cmd+R --screenshot "$ad/demo2.png" 2>"$ad/err"; then
        run "$B/pngcmp" app/backup-run2 "$ad/demo2.png" tests/app/ref/demo2.png \
            0,0=000050 0,181=282828 0,182=282828 0,195=282828 0,196=00F800 319,209=00F800 0,210=00F800 319,223=00F800
    else echo "FAIL app/backup-run2: $(cat "$ad/err")"; fi
    if [ "$(wc -c < "$bup" 2>/dev/null | tr -d ' ')" != 32768 ]; then echo "FAIL app/backup-file: $bup is missing or not 32768 bytes"
    elif [ "$(head -c 64 "$bup")" != "BackUpRam FormatBackUpRam FormatBackUpRam FormatBackUpRam Format" ]; then echo "FAIL app/backup-file: no formatted header"
    elif [ "$(od -An -tu1 -j128 -N1 "$bup" | tr -d ' ')" != 3 ]; then echo "FAIL app/backup-file: the boot counter is $(od -An -tu1 -j128 -N1 "$bup" | tr -d ' '), want 3"
    else echo "PASS app/backup-file: backup RAM saved between runs and on reset (header, count 3)"; fi

    # settings by keys and by menu items, remembered in settings.txt; a key
    # with Cmd held (Cmd-Z, held to the end) does not reach the pad
    if "$E" --headless --mute --frames 20 --prefs "$ad/p2" --keys 3:+cmd+2,4:-cmd+2,6:+cmd+Return,7:-cmd+Return,14:+cmd+Z \
           --menu "10:Volume Down,11:Show FPS,12:Mute" --screenshot "$ad/settings.png" 2>"$ad/err"; then
        if diff "$ad/p2/settings.txt" tests/app/settings.txt >"$ad/diff" 2>&1; then
            echo "PASS app/settings: Cmd-2, Cmd-Return, Volume Down, Mute and Show FPS saved"
        else echo "FAIL app/settings: settings.txt differs: $(tr '\n' ' ' < "$ad/diff")"; fi
        run "$B/pngcmp" app/cmd-keys "$ad/settings.png" tests/app/ref/demo1.png 0,35=000050 0,41=000050
    else echo "FAIL app/settings: $(cat "$ad/err")"; fi
    if "$E" --menu-dump >"$ad/menu.txt" 2>"$ad/err" && diff "$ad/menu.txt" tests/app/menu.txt >"$ad/diff" 2>&1; then
        echo "PASS app/menu: the menu bar has every item with its key"
    else echo "FAIL app/menu: $(cat "$ad/err" "$ad/diff" | tr '\n' ' ')"; fi

    # another disc dropped on the window replaces the demo; a missing one does not
    if "$E" --headless --mute --frames 20 --prefs "$ad/p3" --drop "5:$B/frontend/padpaint.iso" \
           --screenshot "$ad/drop.png" 2>"$ad/err"; then
        run "$B/pngcmp" app/open-drop "$ad/drop.png" tests/app/ref/drop.png 0,0=000050 0,111=000050 0,112=500000 319,223=500000
    else echo "FAIL app/open-drop: $(cat "$ad/err")"; fi
    if "$E" --headless --mute --frames 20 --prefs "$ad/p4" --drop "5:$ad/no-such-disc.iso" \
           --screenshot "$ad/nodisc.png" 2>"$ad/err"; then
        if grep -q 'cannot open the disc' "$ad/err"; then
            run "$B/pngcmp" app/open-missing "$ad/nodisc.png" tests/app/ref/demo1.png 0,0=000050 0,210=00F800
        else echo "FAIL app/open-missing: no message about the missing disc"; fi
    else echo "FAIL app/open-missing: $(cat "$ad/err")"; fi
}

# ---- step 13 (plans/13-gui.md) ----
# sum DIR ARGS...: the Demo app's machine sum after a headless run
demo_sum() {
    local P=$1; shift
    rm -rf "$P"
    "$B/app/Demo.app/Contents/MacOS/Demo" --headless --mute --prefs "$P" --state-sum "$@" 2>>"$B/app/s13.err" | sed -n 's/^STATE //p'
}

# kseq FRAME KEY...: each key pressed and let go in turn from FRAME on
kseq() {
    local f=$1 out=""; shift
    for k in "$@"; do out="$out,$f:+$k,$((f + 1)):-$k"; f=$((f + 2)); done
    echo "${out#,}"
}

# ---- step 13b: the FPS box and the menu extras (plans/13b-extras.md) ----
step13b_checks() {
    local ad=$B/app E=$B/app/Demo.app/Contents/MacOS/Demo s=$B/s13 out
    # F shows the FPS box: "60 FPS" in the top-right corner (a check's clock
    # moves one Saturn frame per frame), and it is remembered
    if "$E" --headless --mute --frames 70 --prefs "$s/f1" --keys 5:+F,6:-F --ui-shot "$s/fps.png" 2>>"$ad/s13.err" && \
       grep -q '^fps=1$' "$s/f1/settings.txt"; then
        run "$B/pngcmp" app/fps-box "$s/fps.png" tests/app/ref/fps.png
    else echo "FAIL app/fps-box: F did not turn the FPS box on ($(grep fps "$s/f1/settings.txt" 2>&1))"; fi
    # F again turns it off; the pause menu's FPS row turns it on
    "$E" --headless --mute --frames 20 --prefs "$s/f2" --keys 5:+F,6:-F,9:+F,10:-F 2>>"$ad/s13.err" >/dev/null
    "$E" --headless --mute --frames 40 --prefs "$s/f3" --keys "$(kseq 5 Escape Down Down Down Down Down Down Down Down Return Escape)" \
        2>>"$ad/s13.err" >/dev/null
    if grep -q '^fps=0$' "$s/f2/settings.txt" && grep -q '^fps=1$' "$s/f3/settings.txt"; then
        echo "PASS app/fps-toggle: F twice turns the box off again; the menu's FPS row turns it on"
    else echo "FAIL app/fps-toggle: F twice: $(grep fps "$s/f2/settings.txt" 2>&1), FPS row: $(grep fps "$s/f3/settings.txt" 2>&1)"; fi
    # the real rate, paced on the real clock: about 60; Tab held: about 240
    out=$("$E" --headless --mute --frames 150 --paced --fps-log --prefs "$s/f4" 2>>"$ad/s13.err" | tee "$s/fps4.log" | sed -n 's/^FPS \([0-9]*\).*/\1/p' | tr '\n' ' ')
    local n=0 okr=1 v
    grep -q '^FPS [0-9]* INT 0%$' "$s/fps4.log" || okr=0     # step 15: the app says how much ran interpreted
    for v in $out; do n=$((n + 1)); { [ "$v" -ge 50 ] && [ "$v" -le 65 ]; } || okr=0; done
    if [ $n -ge 3 ] && [ $okr = 1 ]; then echo "PASS app/fps-real: paced, the demo measures $out"
    else echo "FAIL app/fps-real: measured '$out' (want 3 or more, 50 to 65)"; fi
    out=$("$E" --headless --mute --frames 150 --paced --fps-log --prefs "$s/f5" --keys 2:+Tab 2>>"$ad/s13.err" | sed -n 's/^FPS \([0-9]*\).*/\1/p' | tr '\n' ' ')
    v=$(echo "$out" | awk '{print $NF}')
    if [ -n "$v" ] && [ "$v" -ge 150 ]; then echo "PASS app/fps-fast: fast forward measures $out"
    else echo "FAIL app/fps-fast: measured '$out' (want the last 150 or more)"; fi

    # the button test shows the keyboard: on CONTROLLERS, A and Q held light X and LT
    if "$E" --headless --mute --frames 40 --prefs "$s/f6" \
           --keys "$(kseq 5 Escape Down Down Down Down Down Down Down Down Down Return),30:+A,31:+Q" \
           --ui-shot "$s/kbtest.png" 2>>"$ad/s13.err"; then
        run "$B/pngcmp" app/pause-keyboard "$s/kbtest.png" tests/app/ref/pause-keyboard.png
    else echo "FAIL app/pause-keyboard: $(tail -1 "$ad/s13.err")"; fi
    # ALL KEYS: up three rows from RESUME, its two pages
    if "$E" --headless --mute --frames 30 --prefs "$s/f7" --keys "$(kseq 5 Escape Up Up Up Return)" \
           --ui-shot "$s/keys1.png" 2>>"$ad/s13.err"; then
        run "$B/pngcmp" app/all-keys-game "$s/keys1.png" tests/app/ref/all-keys-1.png
    else echo "FAIL app/all-keys-game: $(tail -1 "$ad/s13.err")"; fi
    if "$E" --headless --mute --frames 30 --prefs "$s/f8" --keys "$(kseq 5 Escape Up Up Up Return Right)" \
           --ui-shot "$s/keys2.png" 2>>"$ad/s13.err"; then
        run "$B/pngcmp" app/all-keys-window "$s/keys2.png" tests/app/ref/all-keys-2.png
    else echo "FAIL app/all-keys-window: $(tail -1 "$ad/s13.err")"; fi
    # SOUND left: 90%; WINDOW left: 2X; WINDOW right four times from 3X: 4X, 5X, 6X, full screen
    "$E" --headless --mute --frames 40 --prefs "$s/f9" --keys "$(kseq 5 Escape Down Down Down Down Down Left Down Left Escape)" \
        2>>"$ad/s13.err" >/dev/null
    "$E" --headless --mute --frames 40 --prefs "$s/f10" --scale 3 --keys "$(kseq 5 Escape Down Down Down Down Down Down Right Right Right Right Escape)" \
        2>>"$ad/s13.err" >/dev/null
    if grep -q '^volume=90$' "$s/f9/settings.txt" && grep -q '^scale=2$' "$s/f9/settings.txt" && \
       grep -q '^fullscreen=0$' "$s/f9/settings.txt" && grep -q '^fullscreen=1$' "$s/f10/settings.txt"; then
        echo "PASS app/menu-sound-window: SOUND and WINDOW rows change the volume, the size and full screen, and they are saved"
    else echo "FAIL app/menu-sound-window: $(tr '\n' ' ' < "$s/f9/settings.txt" 2>&1) / $(tr '\n' ' ' < "$s/f10/settings.txt" 2>&1)"; fi
}

step13_checks() {
    local ad=$B/app E=$B/app/Demo.app/Contents/MacOS/Demo dd=$B/app/disc s=$B/s13
    rm -rf "$s"
    mkdir -p "$s"
    : > "$ad/s13.err"

    # save states in memory, in files, refused ones, and rewind (the demo disc and padpaint)
    run "$B/state_unit" "$dd/demo.cue" "$s"
    mkdir -p "$s/pp"
    run "$B/state_unit" "$B/frontend/padpaint.iso" "$s/pp"
    # a state saved by one process and loaded by another gives the same machine
    local a b c
    a=$("$B/state_unit" --run "$dd/demo.cue" 60 2>&1)
    "$B/state_unit" --save "$dd/demo.cue" 25 "$s/x.state" >/dev/null 2>&1
    b=$("$B/state_unit" --load "$dd/demo.cue" "$s/x.state" 35 2>&1)
    if [ -n "$a" ] && [ "$a" = "$b" ]; then echo "PASS state/two-processes: saved in one run, loaded in another: same machine ($a)"
    else echo "FAIL state/two-processes: straight $a, saved and loaded $b"; fi

    [ -x "$E" ] || { echo "FAIL app/state: no Demo.app (app/build failed)"; return; }

    # Cmd-S after 30 frames, Cmd-L at 90, 30 more frames: as 60 frames straight (recompiled code)
    a=$(demo_sum "$s/p1" --frames 120 --keys 30:+cmd+S,31:-cmd+S,90:+cmd+L,91:-cmd+L)
    b=$(demo_sum "$s/p2" --frames 60)
    if [ -n "$a" ] && [ "$a" = "$b" ] && [ -s "$s/p1/states/T-00000_V1000.slot1.state" ]; then
        echo "PASS app/state: saved, loaded and ran on: the same machine as running straight"
    else echo "FAIL app/state: loaded $a, straight $b ($(tail -2 "$ad/s13.err" | tr '\n' ' '))"; fi
    # slots: Ctrl-3 then Cmd-S; the State menu's Slot 2 and Save State
    rm -rf "$s/p3"
    "$E" --headless --mute --frames 20 --prefs "$s/p3" --keys 5:+ctrl+3,6:-ctrl+3,8:+cmd+S,9:-cmd+S \
        --menu "12:Slot 2,14:Save State" >/dev/null 2>>"$ad/s13.err"
    if [ -s "$s/p3/states/T-00000_V1000.slot3.state" ] && [ -s "$s/p3/states/T-00000_V1000.slot2.state" ] && \
       [ ! -e "$s/p3/states/T-00000_V1000.slot1.state" ] && grep -q '^slot=2$' "$s/p3/settings.txt"; then
        echo "PASS app/slots: Ctrl-3 and the State menu's Slot 2 pick the slot saved to, and it is remembered"
    else echo "FAIL app/slots: $(ls "$s/p3/states" 2>&1 | tr '\n' ' ') $(grep slot "$s/p3/settings.txt" 2>&1)"; fi
    # loading an empty slot leaves the machine alone
    a=$(demo_sum "$s/p4" --frames 40 --keys 20:+cmd+L,21:-cmd+L)
    b=$(demo_sum "$s/p5" --frames 40)
    if [ -n "$a" ] && [ "$a" = "$b" ]; then echo "PASS app/load-empty: an empty slot loads nothing"
    else echo "FAIL app/load-empty: $a, not $b"; fi

    # rewind: Backspace held for 10 frames goes back 20 (twice the speed it was kept)
    a=$(demo_sum "$s/p6" --frames 110 --keys 100:+Backspace)
    b=$(demo_sum "$s/p7" --frames 80)
    if [ -n "$a" ] && [ "$a" = "$b" ]; then echo "PASS app/rewind: 10 frames of rewind went back 20 frames exactly"
    else echo "FAIL app/rewind: rewound $a, want $b"; fi
    # L3 on a controller does the same
    a=$(demo_sum "$s/p8" --frames 110 --vpad 100:+leftstick)
    b=$(demo_sum "$s/p9" --frames 80 --vpad 200:+leftstick)
    if [ -n "$a" ] && [ "$a" = "$b" ]; then echo "PASS app/rewind-pad: L3 rewinds"
    else echo "FAIL app/rewind-pad: rewound $a, want $b"; fi
    # turned off in the State menu: Backspace does nothing, the game runs on
    a=$(demo_sum "$s/p10" --frames 110 --menu 40:Rewind --keys 100:+Backspace)
    b=$(demo_sum "$s/p11" --frames 110)
    if [ -n "$a" ] && [ "$a" = "$b" ] && grep -q '^rewind=0$' "$s/p10/settings.txt"; then echo "PASS app/rewind-off: the State menu turns rewind off"
    else echo "FAIL app/rewind-off: $a, want $b"; fi
    # fast forward: Tab held for 10 frames runs 40
    a=$(demo_sum "$s/p12" --frames 30 --keys 10:+Tab,20:-Tab)
    b=$(demo_sum "$s/p13" --frames 60)
    if [ -n "$a" ] && [ "$a" = "$b" ]; then echo "PASS app/fast: 10 frames of fast forward ran 40"
    else echo "FAIL app/fast: $a, want $b"; fi

    # the pause menu: nothing runs while it is open (Esc, or a pad's Back)
    a=$(demo_sum "$s/p14" --frames 60 --keys 10:+Escape,11:-Escape)
    b=$(demo_sum "$s/p15" --frames 10)
    c=$(demo_sum "$s/p16" --frames 60 --vpad 10:+back,11:-back)
    if [ -n "$a" ] && [ "$a" = "$b" ] && [ "$c" = "$b" ]; then echo "PASS app/pause: the machine stops while the menu is open (Esc, Back)"
    else echo "FAIL app/pause: Esc $a, Back $c, want $b"; fi
    # its SAVE STATE (Esc, Down, Return) saves and goes back to the game
    rm -rf "$s/p17"
    if "$E" --headless --mute --frames 40 --prefs "$s/p17" --keys 5:+Escape,6:-Escape,8:+Down,9:-Down,11:+Return,12:-Return \
           --ui-shot "$s/saved.png" 2>>"$ad/s13.err" && [ -s "$s/p17/states/T-00000_V1000.slot1.state" ]; then
        run "$B/pngcmp" app/pause-save "$s/saved.png" tests/app/ref/pause-saved.png
    else echo "FAIL app/pause-save: no state saved from the menu"; fi
    # the menu as it looks, and its controllers page
    if "$E" --headless --mute --frames 20 --prefs "$s/p18" --keys 5:+Escape,6:-Escape,8:+Down,9:-Down \
           --ui-shot "$s/menu.png" 2>>"$ad/s13.err"; then
        run "$B/pngcmp" app/pause-menu "$s/menu.png" tests/app/ref/pause-menu.png
    else echo "FAIL app/pause-menu: $(tail -1 "$ad/s13.err")"; fi
    if "$E" --headless --mute --frames 30 --prefs "$s/p19" --vpad 3:+back,4:-back,8:+dpup,9:-dpup,10:+dpup,11:-dpup,12:+dpup,13:-dpup,14:+dpup,15:-dpup,16:+dpup,17:-dpup,18:+dpup,19:-dpup,20:+a,21:-a,24:+x \
           --ui-shot "$s/pads.png" 2>>"$ad/s13.err"; then
        run "$B/pngcmp" app/pause-pads "$s/pads.png" tests/app/ref/pause-pads.png
    else echo "FAIL app/pause-pads: $(tail -1 "$ad/s13.err")"; fi

    step13b_checks

    # controllers: players in the order they join, an old player kept
    local out
    out=$("$E" --headless --mute --frames 40 --prefs "$s/p20" --pad-log \
            --vpad 5:+2.a,10:unplug.1,11:unplug.2,20:plug.2,30:plug.1 2>&1 | grep '^PAD' | tr '\n' '|')
    if [ "$out" = "PAD PLAYER 1: VIRTUAL PAD|PAD PLAYER 2: VIRTUAL PAD 2|PAD PLAYER 1: VIRTUAL PAD LEFT|PAD PLAYER 2: VIRTUAL PAD 2 LEFT|PAD PLAYER 2: VIRTUAL PAD 2|PAD PLAYER 1: VIRTUAL PAD|" ]; then
        echo "PASS app/pads: players by joining order, a pad that comes back gets its player back"
    else echo "FAIL app/pads: $out"; fi

    # ---- the launcher ----
    local L=$B/launcher_run LA=launcher/art
    rm -rf "$L"
    mkdir -p "$L"
    if "$B/launcher" --headless --frames 3 --root "$L/r0" --art "$LA" --kit . --shot "$L/empty.png" 2>"$L/err"; then
        run "$B/pngcmp" launcher/render-empty "$L/empty.png" tests/launcher/ref/empty.png
    else echo "FAIL launcher/render-empty: $(cat "$L/err")"; fi
    if "$B/launcher" --headless --frames 3 --root "$L/r1" --art "$LA" --kit . --drag "1:240;60" --shot "$L/drag.png" 2>"$L/err"; then
        run "$B/pngcmp" launcher/render-drag "$L/drag.png" tests/launcher/ref/drag.png
    else echo "FAIL launcher/render-drag: $(cat "$L/err")"; fi
    # the app, then a game built with the kit inside it, from a dropped disc
    if ! scripts/mklauncher.sh --out "$L/app" >"$L/mk.log" 2>&1; then
        grep 'warning:' "$L/mk.log" >>"$WARN"
        echo "FAIL launcher/bundle: mklauncher.sh failed: $(tail -3 "$L/mk.log")"; return
    fi
    grep 'warning:' "$L/mk.log" >>"$WARN"
    local LC="$L/app/Saturn Recomp.app/Contents"
    local LE="$LC/MacOS/Saturn Recomp" why=""
    plutil -lint "$LC/Info.plist" >/dev/null 2>&1 || why="Info.plist does not pass plutil -lint"
    [ -z "$why" ] && [ "$(plutil -extract CFBundleExecutable raw "$LC/Info.plist" 2>/dev/null)" != "Saturn Recomp" ] && why="CFBundleExecutable"
    [ -z "$why" ] && [ ! -x "$LE" ] && why="no program in Contents/MacOS"
    [ -z "$why" ] && [ ! -s "$LC/Resources/art/room.png" ] && why="no art"
    [ -z "$why" ] && ! { iconutil -c iconset "$LC/Resources/AppIcon.icns" -o "$L/icon.iconset" 2>/dev/null && [ -s "$L/icon.iconset/icon_512x512@2x.png" ]; } && why="no icon"
    [ -z "$why" ] && [ ! -x "$LC/Resources/kit/scripts/mkapp.sh" ] && why="no mkapp.sh in the kit"
    [ -z "$why" ] && [ ! -s "$LC/Resources/kit/runtime/saturn/state.c" ] && why="the kit has no runtime"
    [ -z "$why" ] && otool -L "$LE" "$LC/Frameworks/libSDL3.0.dylib" | grep -E -q '/opt/homebrew|/usr/local' && why="a link points at Homebrew"
    [ -z "$why" ] && ! codesign --verify --deep --strict "$L/app/Saturn Recomp.app" 2>/dev/null && why="codesign --verify fails"
    if [ -n "$why" ]; then echo "FAIL launcher/bundle: $why"; else echo "PASS launcher/bundle: the launcher app with its art, icon, kit and SDL3, signed"; fi
    # built as on a Mac without Homebrew: its folders cannot be read
    out=$(sandbox-exec -p '(version 1)(allow default)(deny file-read* (subpath "/opt/homebrew") (subpath "/usr/local"))' \
          "$LE" --headless --frames 5 --wait-build --build-frames 120 --root "$L/game lib" --no-launch --list \
            --drop "2:$dd/demo.cue" --shot "$L/built.png" 2>"$L/err")
    local G="$L/game lib/Games/Saturn-recomp Test Disc"
    if echo "$out" | grep -q "^BUILT $G\$" && echo "$out" | grep -q '^SHELF 1 Saturn-recomp Test Disc$' && \
       echo "$out" | grep -q "^LAUNCH $G/Saturn-recomp Test Disc.app\$" && [ -s "$G/cover.png" ] && grep -q '^product=T-00000$' "$G/game.txt"; then
        echo "PASS launcher/build: a dropped disc was built with the app's own kit, without Homebrew, and put on the shelf"
    else echo "FAIL launcher/build: $(echo "$out" | tr '\n' ' ') $(tail -2 "$L/err" | tr '\n' ' ')"; fi
    if "$G/Saturn-recomp Test Disc.app/Contents/MacOS/Saturn-recomp Test Disc" --headless --mute --frames 20 --prefs "$L/gp" \
           --screenshot "$L/game.png" 2>"$L/err"; then
        run "$B/pngcmp" launcher/game-runs "$L/game.png" tests/app/ref/demo1.png
    else echo "FAIL launcher/game-runs: $(cat "$L/err")"; fi
    # a newer kit with older dates still compiles its own files
    local K2="$L/newer kit"
    cp -R "$LC/Resources/kit" "$K2"
    echo 'static const char kit_mark[] __attribute__((used)) = "KIT-MARK-2";' >>"$K2/runtime/frontend/frontend.c"
    find "$K2" -type f -exec touch -t 202001010000 {} +
    if "$K2/scripts/mkapp.sh" --frames 20 --out "$L/game lib/Build" "$dd/demo.cue" "Newer" >"$L/newer.log" 2>&1 && \
       grep -q KIT-MARK-2 "$L/game lib/Build/Newer.app/Contents/MacOS/Newer"; then
        echo "PASS launcher/newer-kit: a newer launcher's files are used, whatever their dates"
    else echo "FAIL launcher/newer-kit: the old compiled files were used ($(tail -1 "$L/newer.log"))"; fi
    [ -s "$L/built.png" ] && run "$B/pngcmp" launcher/render-shelf "$L/built.png" tests/launcher/ref/shelf.png
    # the case picked with the keyboard plays (Return), Delete asks and takes it off
    out=$("$B/launcher" --headless --frames 12 --root "$L/game lib" --art "$LA" --kit . --no-launch --list \
            --keys 2:+Right,3:-Right,4:+Return,5:-Return,7:+Delete,8:-Delete,9:+Return,10:-Return 2>"$L/err")
    if echo "$out" | grep -q '^LAUNCH ' && ! echo "$out" | grep -q '^SHELF' && [ ! -e "$G" ] && [ -s "$dd/demo.cue" ]; then
        echo "PASS launcher/shelf-keys: Return plays the picked game, Delete then Return takes it off (the disc stays)"
    else echo "FAIL launcher/shelf-keys: $(echo "$out" | tr '\n' ' ')"; fi
}

# ---- step 16: movies and pictures (plans/16-record-screenshots.md) ----
# mval OUT KEY [N]: field N (default 1) after KEY in movcheck's output OUT
mval() { awk -v k="$2" -v n="${3:-1}" '$1 == k { print $(n + 1); exit }' "$1"; }
# near A B TOL: |A - B| <= TOL (decimals)
near() { awk -v a="$1" -v b="$2" -v t="$3" 'BEGIN { d = a - b; if (d < 0) d = -d; exit !(a != "" && b != "" && d <= t) }'; }
# pngpx F X Y: the dot's colour, RRGGBB (8-bit RGB PNGs as png_write makes them)
pngpx() {
    python3 -I - "$@" <<'PY'
import struct, sys, zlib
f, x, y = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
d = open(f, "rb").read()
w, h = struct.unpack(">II", d[16:24])
i, raw = 8, b""
while i < len(d):
    n, t = struct.unpack(">I4s", d[i:i + 8])
    if t == b"IDAT": raw += d[i + 8:i + 8 + n]
    i += 12 + n
raw = zlib.decompress(raw)
bpp, stride = 3, 1 + 3 * w
rows, prev = [], bytearray(3 * w)
for r in range(h):
    ft, line = raw[r * stride], bytearray(raw[r * stride + 1:(r + 1) * stride])
    for k in range(len(line)):
        a = line[k - bpp] if k >= bpp else 0
        b, c = prev[k], prev[k - bpp] if k >= bpp else 0
        if ft == 1: line[k] = (line[k] + a) & 255
        elif ft == 2: line[k] = (line[k] + b) & 255
        elif ft == 3: line[k] = (line[k] + (a + b) // 2) & 255
        elif ft == 4:
            p = a + b - c; pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
            line[k] = (line[k] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
    rows.append(line); prev = line
print("%02X%02X%02X" % tuple(rows[y][3 * x:3 * x + 3]))
PY
}
# reddish / bluish / black RRGGBB
is_red()   { local c=$1; [ ${#c} = 6 ] && [ $((16#${c:0:2})) -gt 200 ] && [ $((16#${c:2:2})) -lt 48 ] && [ $((16#${c:4:2})) -lt 48 ]; }
is_blue()  { local c=$1; [ ${#c} = 6 ] && [ $((16#${c:0:2})) -lt 48 ] && [ $((16#${c:2:2})) -lt 48 ] && [ $((16#${c:4:2})) -gt 200 ]; }
is_black() { local c=$1; [ ${#c} = 6 ] && [ $((16#${c:0:2})) -lt 24 ] && [ $((16#${c:2:2})) -lt 24 ] && [ $((16#${c:4:2})) -lt 24 ]; }

# movie_ok NAME OUT FRAMES [SECONDS [STEP]]: 1280x960, exactly FRAMES
# frames, SECONDS long, every frame STEP seconds after the one before (game
# time), stereo 44100 Hz sound. Prints a FAIL line and returns 1 if not.
movie_ok() {
    local name=$1 o=$2 want=$3 secs=${4:-} step=${5:-} why=""
    grep -q '^ERROR' "$o" && why="movcheck: $(grep '^ERROR' "$o" | head -1)"
    [ -z "$why" ] && [ "$(mval "$o" SIZE 1) $(mval "$o" SIZE 2)" != "1280 960" ] && why="the movie is $(mval "$o" SIZE 1)x$(mval "$o" SIZE 2), not 1280x960"
    [ -z "$why" ] && [ "$(mval "$o" FRAMES)" != "$want" ] && why="$(mval "$o" FRAMES) frames, want $want"
    [ -z "$why" ] && [ -n "$secs" ] && ! near "$(mval "$o" VIDEO)" "$secs" 0.002 && why="$(mval "$o" VIDEO) s long, want $secs"
    [ -z "$why" ] && [ -n "$step" ] && { ! near "$(mval "$o" STEP 1)" "$step" 0.00002 || ! near "$(mval "$o" STEP 2)" "$step" 0.00002; } && \
        why="frames are $(mval "$o" STEP 1) to $(mval "$o" STEP 2) s apart, want $step"
    [ -z "$why" ] && [ "$(mval "$o" AUDIO 2) $(mval "$o" AUDIO 3)" != "2 44100" ] && why="the sound is $(mval "$o" AUDIO 2) channel(s) at $(mval "$o" AUDIO 3) Hz, want 2 at 44100"
    if [ -n "$why" ]; then echo "FAIL $name: $why"; return 1; fi
    return 0
}

step16_checks() {
    local s=$B/s16 SV=$B/satview MC=$B/movcheck E=$B/app/Demo.app/Contents/MacOS/Demo fd=$B/frontend o why a b n f
    rm -rf "${B:?}/s16"
    mkdir -p "$s"
    : > "$s/err"
    # one frame of game time: lines x cycles a line at the master clock the
    # sound runs on (sound.c): NTSC 263 x 1708 at 26874100 Hz, PAL 313 x 1708
    # at 26687500 Hz
    local ntsc pal
    ntsc=$(awk 'BEGIN { printf "%.7f", 263 * 1708 / 26874100 }')
    pal=$(awk 'BEGIN { printf "%.7f", 313 * 1708 / 26687500 }')

    # 300 frames, NTSC and PAL: every frame, on game time, and exactly the
    # sound --wav wrote in the same run
    local tv
    for tv in ntsc pal; do
        local fl=$ntsc opt=""
        [ $tv = pal ] && { fl=$pal; opt=--pal; }
        if "$SV" --headless --mute $opt --frames 300 --record "$s/$tv.mov" --wav "$s/$tv.wav" "$fd/beep.iso" 2>>"$s/err"; then
            "$MC" "$s/$tv.mov" --wav "$s/$tv.wav" >"$s/$tv.txt" 2>&1
            if movie_ok "record/$tv" "$s/$tv.txt" 300 "$(awk -v f="$fl" 'BEGIN { printf "%.6f", 300 * f }')" "$fl"; then
                echo "PASS record/$tv: 300 frames, $(mval "$s/$tv.txt" VIDEO) s on game time ($(awk -v f="$fl" 'BEGIN { printf "%.3f", 1 / f }') frames a second), 1280x960"
            fi
            a=$(mval "$s/$tv.txt" AUDIO); n=$(mval "$s/$tv.txt" WAV 2)
            if [ -n "$a" ] && [ "$a" -gt 100000 ] && [ "$a" = "$n" ] && [ "$(mval "$s/$tv.txt" WAV 4)" = "$n" ] && [ "$(mval "$s/$tv.txt" WAV 6)" = 0 ]; then
                echo "PASS record/$tv-sound: $a stereo samples, the same ones --wav wrote"
            else echo "FAIL record/$tv-sound: the movie has $a samples, --wav $n ($(grep '^WAV' "$s/$tv.txt"))"; fi
        else echo "FAIL record/$tv: satview failed: $(tail -2 "$s/err")"; fi
    done

    # a frame of the movie is the screenshot of the same frame: right colours,
    # red and blue not swapped, no REC sign (the window has it)
    if "$SV" --headless --mute --frames 21 --keys 5:+Z,10:+Return,20:-Z --vpad 12:+b,15:+dpdown --record "$s/pp.mov" \
           --screenshot "$s/pp.png" --ui-shot "$s/ppui.png" "$fd/padpaint.iso" 2>>"$s/err"; then
        "$MC" "$s/pp.mov" --compare 20 "$s/pp.png" >"$s/pp.txt" 2>&1
        read -r _ _ a b n < <(grep '^COMPARE' "$s/pp.txt")
        if [ -n "$a" ] && near "$a" 0 3 && [ "$b" = 0 ] && ! near "$n" 0 20; then
            echo "PASS record/picture: frame 20 of the movie is the screenshot (mean difference $a, red and blue swapped would be $n)"
        else echo "FAIL record/picture: frame 20 against the screenshot: mean $a, $b dots off, swapped $n"; fi
        a=$(pngpx "$s/ppui.png" 8 9); b=$(pngpx "$s/pp.png" 8 9)
        if [ "$a" = FF7070 ] && [ "$b" != FF7070 ]; then echo "PASS record/rec-sign: the window shows the red REC dot, the game picture has none"
        else echo "FAIL record/rec-sign: the window's dot at 8,9 is $a, the picture's $b"; fi
    else echo "FAIL record/picture: satview failed: $(tail -2 "$s/err")"; fi

    # the size changes twice (tests/frontend/recmodes.s): still 1280x960,
    # each picture placed as the window shows it, black bars around it
    if "$B/sh2asm" tests/frontend/recmodes.s -o "$s/rm.bin" 2>>"$s/err" && \
       args=$("$B/sh2test" --disc-args tests/frontend/recmodes.s "$s/rm.bin" 2>>"$s/err") && \
       "$B/mkdisc" -o "$s/rm.iso" $args >/dev/null 2>>"$s/err"; then
        "$SV" --headless --mute --frames 50 --screenshot "$s/rm50.png" "$s/rm.iso" 2>>"$s/err"
        if "$SV" --headless --mute --frames 180 --record "$s/rm.mov" --screenshot "$s/rm180.png" "$s/rm.iso" 2>>"$s/err"; then
            "$MC" "$s/rm.mov" --compare 49 "$s/rm50.png" --pixel 40:640,20 --pixel 40:640,40 --pixel 40:640,920 \
                --pixel 100:640,20 --pixel 100:640,50 --pixel 100:640,920 --pixel 170:640,20 --pixel 170:640,50 --pixel 170:640,920 \
                >"$s/rm.txt" 2>&1
            "$MC" "$s/rm.mov" --compare 179 "$s/rm180.png" >"$s/rm2.txt" 2>&1
            if movie_ok record/sizes "$s/rm.txt" 180; then
                why=""
                px() { awk -v n="$1" -v x="$2" -v y="$3" '$1 == "PIXEL" && $2 == n && $3 == x && $4 == y { print $5 }' "$s/rm.txt"; }
                is_black "$(px 40 640 20)" && is_red "$(px 40 640 40)" && is_blue "$(px 40 640 920)" || \
                    why="320x224 is not 1280x896 between bars 32 high ($(px 40 640 20) $(px 40 640 40) $(px 40 640 920))"
                [ -z "$why" ] && { is_black "$(px 100 640 20)" && is_red "$(px 100 640 50)" && is_black "$(px 100 640 920)" || \
                    why="352x240 is not 1280x873 between bars 43 high ($(px 100 640 20) $(px 100 640 50) $(px 100 640 920))"; }
                [ -z "$why" ] && { is_black "$(px 170 640 20)" && is_red "$(px 170 640 50)" && is_black "$(px 170 640 920)" || \
                    why="704x480 is not placed as 352x240 ($(px 170 640 20) $(px 170 640 50) $(px 170 640 920))"; }
                read -r _ _ a b _ < <(grep '^COMPARE' "$s/rm.txt")
                [ -z "$why" ] && { [ -n "$a" ] && near "$a" 0 3 && [ "$b" = 0 ] || why="the 320x224 frame against its screenshot: mean $a, $b dots off"; }
                read -r _ _ a _ _ < <(grep '^COMPARE' "$s/rm2.txt")
                [ -z "$why" ] && { [ -n "$a" ] && near "$a" 0 3 || why="the 704x480 frame against its screenshot: mean $a"; }
                if [ -z "$why" ]; then echo "PASS record/sizes: 320x224, 352x240 and 704x480 in one 1280x960 movie, each placed right"
                else echo "FAIL record/sizes: $why"; fi
            fi
        else echo "FAIL record/sizes: satview failed: $(tail -2 "$s/err")"; fi
    else echo "FAIL record/sizes: cannot build tests/frontend/recmodes.s: $(tail -2 "$s/err")"; fi

    # free homebrew (plans/12): the 480P Mode Demo through 12 modes with C
    local H=$HOME/Desktop/CLAUDE/saturn-homebrew/480P-Mode-Demo/game.cue keys="" k
    if [ -e "$H" ]; then
        for k in 1 2 3 4 5 6 7 8 9 10 11; do keys="$keys,$((k * 50)):+C,$((k * 50 + 5)):-C"; done
        if "$SV" --headless --mute --frames 591 --keys "${keys#,}" --record "$s/480p.mov" --screenshot "$s/480p.png" "$H" 2>>"$s/err"; then
            "$MC" "$s/480p.mov" --compare 590 "$s/480p.png" --pixel 590:20,480 --pixel 40:640,10 >"$s/480p.txt" 2>&1
            if movie_ok record/480p "$s/480p.txt" 591; then
                read -r _ _ a _ _ < <(grep '^COMPARE' "$s/480p.txt")
                if [ -n "$a" ] && near "$a" 0 4 && is_black "$(awk '$1=="PIXEL" && $2==590 {print $5}' "$s/480p.txt")" && \
                   is_black "$(awk '$1=="PIXEL" && $2==40 {print $5}' "$s/480p.txt")"; then
                    echo "PASS record/480p: the 480P Mode Demo from 320x224 to 640x512 in a 1280x960 movie with bars, the last frame matches (mean $a)"
                else echo "FAIL record/480p: last frame mean $a, bars $(grep '^PIXEL' "$s/480p.txt" | tr '\n' ' ')"; fi
            fi
        else echo "FAIL record/480p: satview failed: $(tail -2 "$s/err")"; fi
    else
        echo "NOTE record/480p: no $H (free homebrew, plans/12): not checked"
    fi

    [ -x "$E" ] || { echo "FAIL record/app: no Demo.app (app/build failed)"; return; }
    # fast forward: Tab held 10 frames runs 40, and all 40 are in the movie, with their sound
    if "$E" --headless --mute --frames 30 --keys 10:+Tab,20:-Tab --prefs "$s/p1" --record "$s/ff.mov" --wav "$s/ff.wav" 2>>"$s/err"; then
        "$MC" "$s/ff.mov" --wav "$s/ff.wav" >"$s/ff.txt" 2>&1
        if movie_ok record/fast "$s/ff.txt" 60 "" "$ntsc"; then
            if [ -n "$(mval "$s/ff.txt" WAV 2)" ] && [ "$(mval "$s/ff.txt" WAV 2)" = "$(mval "$s/ff.txt" WAV 4)" ] && [ "$(mval "$s/ff.txt" WAV 6)" = 0 ]; then
                echo "PASS record/fast: 10 frames of fast forward ran 40: all 60 frames in the movie, at normal speed, with their sound"
            else echo "FAIL record/fast: the sound is not --wav's: $(grep '^WAV' "$s/ff.txt")"; fi
        fi
    else echo "FAIL record/fast: $(tail -2 "$s/err")"; fi
    # rewind: 10 frames shown going back, silent; the game's sound untouched
    if "$E" --headless --mute --frames 110 --keys 100:+Backspace --prefs "$s/p2" --record "$s/rw.mov" --wav "$s/rw.wav" 2>>"$s/err"; then
        "$MC" "$s/rw.mov" --wav "$s/rw.wav" >"$s/rw.txt" 2>&1
        if movie_ok record/rewind "$s/rw.txt" 110 "" "$ntsc"; then
            n=$(( $(mval "$s/rw.txt" WAV 4) - $(mval "$s/rw.txt" WAV 2) ))
            if [ "$(mval "$s/rw.txt" WAV 6)" = 0 ] && [ "$n" -ge 7000 ] && [ "$n" -le 8000 ] && [ "$(mval "$s/rw.txt" WAV 8)" = "$n" ]; then
                echo "PASS record/rewind: 100 frames with their sound, then 10 rewound frames with $n samples of silence"
            else echo "FAIL record/rewind: $(grep '^WAV' "$s/rw.txt")"; fi
        fi
    else echo "FAIL record/rewind: $(tail -2 "$s/err")"; fi
    # the pause menu: nothing recorded while it is open, and never the menu
    if "$E" --headless --mute --frames 60 --keys 10:+Escape,11:-Escape --prefs "$s/p3" --record "$s/pa.mov" \
           --screenshot "$s/pa.png" 2>>"$s/err"; then
        "$MC" "$s/pa.mov" --compare 9 "$s/pa.png" >"$s/pa.txt" 2>&1
        if movie_ok record/pause "$s/pa.txt" 10; then
            read -r _ _ a b _ < <(grep '^COMPARE' "$s/pa.txt")
            if [ -n "$a" ] && near "$a" 0 3 && [ "$b" = 0 ]; then echo "PASS record/pause: 10 frames before Esc, none while the menu was open, no menu in them"
            else echo "FAIL record/pause: the last frame is not the game's picture (mean $a, $b dots off)"; fi
        fi
    else echo "FAIL record/pause: $(tail -2 "$s/err")"; fi
    # load state: the movie goes on (one file, every frame); the machine is
    # the same as without recording
    a=$("$E" --headless --mute --frames 120 --keys 30:+cmd+S,31:-cmd+S,90:+cmd+L,91:-cmd+L --prefs "$s/p4" \
          --record "$s/ls.mov" --state-sum 2>>"$s/err" | sed -n 's/^STATE //p')
    b=$(demo_sum "$s/p5" --frames 60)
    "$MC" "$s/ls.mov" >"$s/ls.txt" 2>&1
    if movie_ok record/load-state "$s/ls.txt" 120 "" "$ntsc"; then
        if [ -n "$a" ] && [ "$a" = "$b" ]; then echo "PASS record/load-state: saved, loaded and recorded on: one movie of all 120 frames, the same machine"
        else echo "FAIL record/load-state: recording changed the machine ($a, want $b)"; fi
    fi
    # reset keeps recording; another disc finishes the movie first
    "$E" --headless --mute --frames 40 --keys 20:+cmd+R,21:-cmd+R --prefs "$s/p6" --record "$s/rs.mov" 2>>"$s/err" >/dev/null
    "$MC" "$s/rs.mov" >"$s/rs.txt" 2>&1
    movie_ok record/reset "$s/rs.txt" 40 && echo "PASS record/reset: Cmd-R keeps recording (40 frames)"
    "$E" --headless --mute --frames 40 --drop "20:$fd/padpaint.iso" --prefs "$s/p7" --record "$s/nd.mov" 2>>"$s/err" >/dev/null
    "$MC" "$s/nd.mov" >"$s/nd.txt" 2>&1
    movie_ok record/new-disc "$s/nd.txt" 20 && echo "PASS record/new-disc: opening another disc finished the movie (20 frames, playable)"
    # step 15's save states still load (a state from the step 15 build, in the
    # slot, loaded while recording). Step 18 changed the timing, so the
    # machine no longer matches 60 frames straight; instead the state,
    # upgraded, must run on the same wherever it is loaded (frame 90 or 10)
    mkdir -p "$s/p8/states" "$s/p8b/states"
    cp tests/app/ref/step15-demo.slot1.state "$s/p8/states/T-00000_V1000.slot1.state"
    cp tests/app/ref/step15-demo.slot1.state "$s/p8b/states/T-00000_V1000.slot1.state"
    a=$("$E" --headless --mute --frames 120 --keys 90:+cmd+L,91:-cmd+L --prefs "$s/p8" --record "$s/s15.mov" --state-sum 2>"$s/s15.err" | sed -n 's/^STATE //p')
    b=$("$E" --headless --mute --frames 40 --keys 10:+cmd+L,11:-cmd+L --prefs "$s/p8b" --state-sum 2>>"$s/s15.err" | sed -n 's/^STATE //p')
    if [ -n "$a" ] && [ "$a" = "$b" ] && ! grep -q 'SLOT 1:' "$s/s15.err"; then echo "PASS record/step15-state: a step 15 save state loads and runs on the same wherever it is loaded"
    else echo "FAIL record/step15-state: $a, want $b ($(grep 'SLOT' "$s/s15.err" | head -1))"; fi
    # the same for a state from step 18's first part (version 2: no
    # instruction fetch fields yet)
    mkdir -p "$s/p8c/states" "$s/p8d/states"
    cp tests/app/ref/step18a-demo.slot1.state "$s/p8c/states/T-00000_V1000.slot1.state"
    cp tests/app/ref/step18a-demo.slot1.state "$s/p8d/states/T-00000_V1000.slot1.state"
    a=$("$E" --headless --mute --frames 120 --keys 90:+cmd+L,91:-cmd+L --prefs "$s/p8c" --state-sum 2>"$s/s18.err" | sed -n 's/^STATE //p')
    b=$("$E" --headless --mute --frames 40 --keys 10:+cmd+L,11:-cmd+L --prefs "$s/p8d" --state-sum 2>>"$s/s18.err" | sed -n 's/^STATE //p')
    if [ -n "$a" ] && [ "$a" = "$b" ] && ! grep -q 'SLOT 1:' "$s/s18.err"; then echo "PASS record/step18a-state: a save state from step 18's first part loads and runs on the same wherever it is loaded"
    else echo "FAIL record/step18a-state: $a, want $b ($(grep 'SLOT' "$s/s18.err" | head -1))"; fi
    # and for a state from step 19 (version 3: before the DSP ran along and
    # the division unit had copies, plans/20)
    mkdir -p "$s/p8e/states" "$s/p8f/states"
    cp tests/app/ref/step19-demo.slot1.state "$s/p8e/states/T-00000_V1000.slot1.state"
    cp tests/app/ref/step19-demo.slot1.state "$s/p8f/states/T-00000_V1000.slot1.state"
    a=$("$E" --headless --mute --frames 120 --keys 90:+cmd+L,91:-cmd+L --prefs "$s/p8e" --state-sum 2>"$s/s19.err" | sed -n 's/^STATE //p')
    b=$("$E" --headless --mute --frames 40 --keys 10:+cmd+L,11:-cmd+L --prefs "$s/p8f" --state-sum 2>>"$s/s19.err" | sed -n 's/^STATE //p')
    if [ -n "$a" ] && [ "$a" = "$b" ] && ! grep -q 'SLOT 1:' "$s/s19.err"; then echo "PASS record/step19-state: a step 19 save state loads and runs on the same wherever it is loaded"
    else echo "FAIL record/step19-state: $a, want $b ($(grep 'SLOT' "$s/s19.err" | head -1))"; fi
    # and for a state from step 22 (version 4: no cartridge, the BIOS tables
    # in their old places, plans/23)
    mkdir -p "$s/p8g/states" "$s/p8h/states"
    cp tests/app/ref/step22-demo.slot1.state "$s/p8g/states/T-00000_V1000.slot1.state"
    cp tests/app/ref/step22-demo.slot1.state "$s/p8h/states/T-00000_V1000.slot1.state"
    a=$("$E" --headless --mute --frames 120 --keys 90:+cmd+L,91:-cmd+L --prefs "$s/p8g" --state-sum 2>"$s/s22.err" | sed -n 's/^STATE //p')
    b=$("$E" --headless --mute --frames 40 --keys 10:+cmd+L,11:-cmd+L --cart 1m --prefs "$s/p8h" --state-sum 2>>"$s/s22.err" | sed -n 's/^STATE //p')
    if [ -n "$a" ] && [ "$a" = "$b" ] && ! grep -q 'SLOT 1:' "$s/s22.err"; then echo "PASS record/step22-state: a step 22 save state loads and runs on the same wherever it is loaded, without a cartridge as when it was saved"
    else echo "FAIL record/step22-state: $a, want $b ($(grep 'SLOT' "$s/s22.err" | head -1))"; fi
    # --cart (plans/23): three different machines, 4 MB unless told otherwise
    why=""; o=""
    for c in "" none 1m 4m; do
        o="$o $("$E" --headless --mute --frames 20 ${c:+--cart $c} --prefs "$s/p8i${c:-0}" --state-sum 2>>"$s/err" | sed -n 's/^STATE //p')"
    done
    set -- $o
    [ $# = 4 ] && [ "$1" = "$4" ] && [ "$2" != "$3" ] && [ "$2" != "$4" ] && [ "$3" != "$4" ] || why="sums$o"
    "$E" --headless --mute --frames 1 --cart 2m --prefs "$s/p8i" >/dev/null 2>&1 && why="--cart 2m accepted"
    if [ -z "$why" ]; then echo "PASS app/cart: --cart none, 1m and 4m are three machines, 4m is the usual one, others are refused"
    else echo "FAIL app/cart: $why"; fi

    # names: "<title> <time>.png", " 2" for the second in the same second,
    # a file already there kept; the movie in the same folder
    local T="2026-12-07 at 09.30.12" N="SATURN-RECOMP TEST DISC" R=$s/rd
    mkdir -p "$R"
    echo keep >"$R/$N $T.mov"
    "$E" --headless --mute --frames 30 --record-dir "$R" --record-time "$T" --prefs "$s/p9" \
        --keys 5:+P,6:-P,8:+P,9:-P,10:+V,11:-V,20:+V,21:-V,24:snap,25:record 2>>"$s/err" >/dev/null
    why=""
    [ "$(cat "$R/$N $T.mov")" = keep ] || why="a file that was there was overwritten"
    for f in "$N $T.png" "$N $T 2.png" "$N $T 3.png" "$N $T 2.mov" "$N $T 3.mov"; do
        [ -z "$why" ] && [ ! -s "$R/$f" ] && why="no '$f' ($(ls "$R" | tr '\n' '|'))"
    done
    [ -z "$why" ] && [ "$(ls "$R" | wc -l | tr -d ' ')" != 6 ] && why="$(ls "$R" | wc -l | tr -d ' ') files, want 6 ($(ls "$R" | tr '\n' '|'))"
    "$MC" "$R/$N $T 2.mov" >"$s/v.txt" 2>&1
    [ -z "$why" ] && [ "$(mval "$s/v.txt" FRAMES)" != 10 ] && why="V at 10 and 20 made $(mval "$s/v.txt" FRAMES) frames, want 10"
    if [ -z "$why" ]; then echo "PASS record/names: '$N $T.png', then ' 2', ' 3'; V started and stopped a movie; nothing overwritten"
    else echo "FAIL record/names: $why"; fi
    # the picture is the game's exact pixels at its own size
    [ -s "$R/$N $T.png" ] && run "$B/pngcmp" record/png "$R/$N $T.png" tests/app/ref/demo1.png
    # SAVE PICTURE in the pause menu: the game, never the menu
    "$E" --headless --mute --frames 40 --record-dir "$s/rm1" --record-time T --prefs "$s/p10" \
        --keys "$(kseq 5 Escape Down Down Down Down Down Down Down Down Down Down Down Return)" \
        --screenshot "$s/menu-game.png" 2>>"$s/err" >/dev/null
    if [ -s "$s/rm1/$N T.png" ]; then run "$B/pngcmp" record/menu-picture "$s/rm1/$N T.png" "$s/menu-game.png"
    else echo "FAIL record/menu-picture: SAVE PICTURE saved nothing ($(ls "$s/rm1" 2>&1))"; fi
    # RECORD in the pause menu, Esc, then (the menu opened by a pad's Back:
    # Esc again so soon would count as the same press) the menu's RECORD again
    "$E" --headless --mute --frames 70 --record-dir "$s/rm2" --record-time T --prefs "$s/p11" --vpad 42:+back,43:-back \
        --keys "$(kseq 5 Escape Down Down Down Down Down Down Down Down Down Down Return Escape),$(kseq 44 Down Down Down Down Down Down Down Down Down Down Return)" \
        2>>"$s/err" >/dev/null
    "$MC" "$s/rm2/$N T.mov" >"$s/rm2.txt" 2>&1
    movie_ok record/menu-record "$s/rm2.txt" 13 && echo "PASS record/menu-record: the menu's RECORD started and stopped a movie of the 13 frames played between"
    # the Capture menu; Show Recordings Folder (headless: says which)
    o=$("$E" --headless --mute --frames 12 --record-dir "$s/rm3" --record-time T --prefs "$s/p12" \
          --menu "3:Save Picture,5:Record Movie,9:Show Recordings Folder" 2>>"$s/err")
    "$MC" "$s/rm3/$N T.mov" >"$s/rm3.txt" 2>&1
    if [ -s "$s/rm3/$N T.png" ] && [ "$(mval "$s/rm3.txt" FRAMES)" = 7 ] && [ "$o" = "REVEAL $s/rm3" ]; then
        echo "PASS record/capture-menu: Save Picture, Record Movie and Show Recordings Folder"
    else echo "FAIL record/capture-menu: $(ls "$s/rm3" 2>&1 | tr '\n' '|') frames $(mval "$s/rm3.txt" FRAMES) '$o'"; fi
    # ~/Movies/SATURN RECOMP by default (HOME pointed at a scratch folder)
    HOME="$s/home" "$E" --headless --mute --frames 10 --record-time T --prefs "$s/p13" --keys 5:+P,6:-P 2>>"$s/err" >/dev/null
    if [ -s "$s/home/Movies/SATURN RECOMP/$N T.png" ]; then echo "PASS record/folder: pictures go to ~/Movies/SATURN RECOMP"
    else echo "FAIL record/folder: nothing in ~/Movies/SATURN RECOMP ($(find "$s/home" -type f 2>&1 | head -3))"; fi
    # a pad's Share: tapped, a picture; held a second, a movie
    "$E" --headless --mute --frames 100 --record-dir "$s/rm4" --record-time T --prefs "$s/p14" \
        --vpad 5:+misc1,6:-misc1,20:+misc1 2>>"$s/err" >/dev/null
    "$MC" "$s/rm4/$N T.mov" >"$s/rm4.txt" 2>&1
    n=$(mval "$s/rm4.txt" FRAMES)
    if [ -s "$s/rm4/$N T.png" ] && [ -n "$n" ] && [ "$n" -ge 19 ] && [ "$n" -le 23 ]; then
        echo "PASS record/share: Share tapped saved a picture; held from frame 20, a movie started a second later ($n frames)"
    else echo "FAIL record/share: $(ls "$s/rm4" 2>&1 | tr '\n' '|') movie frames '$n'"; fi

    # Ctrl+C while recording finishes the movie (started from python so that
    # Ctrl+C reaches a program run in the background); a hard kill still
    # leaves a movie that plays
    python3 -I - "$SV" "$s/q.mov" "$fd/padpaint.iso" "$s/q.err" <<'PY'
import signal, subprocess, sys, time
sv, mov, disc, err = sys.argv[1:5]
p = subprocess.Popen([sv, "--headless", "--mute", "--frames", "100000", "--record", mov, disc], stderr=open(err, "w"),
                     preexec_fn=lambda: signal.signal(signal.SIGINT, signal.SIG_DFL))
time.sleep(3)
p.send_signal(signal.SIGINT)
try:
    p.wait(60)
except subprocess.TimeoutExpired:
    p.kill()
PY
    n=$(sed -n 's/^recorded \([0-9]*\) frame.*/\1/p' "$s/q.err")
    "$MC" "$s/q.mov" >"$s/q.txt" 2>&1
    if [ -z "$n" ]; then echo "FAIL record/ctrl-c: the movie was not finished ($(tail -1 "$s/q.err"))"
    elif movie_ok record/ctrl-c "$s/q.txt" "$n"; then echo "PASS record/ctrl-c: Ctrl+C finished the movie: all $n frames play"; fi
    "$SV" --headless --mute --frames 100000 --record "$s/k.mov" "$fd/padpaint.iso" 2>/dev/null &
    local pid=$!
    sleep 4
    kill -9 $pid 2>/dev/null
    wait $pid 2>/dev/null
    "$MC" "$s/k.mov" >"$s/k.txt" 2>&1
    n=$(mval "$s/k.txt" FRAMES)
    if ! grep -q '^ERROR' "$s/k.txt" && [ -n "$n" ] && [ "$n" -ge 60 ]; then echo "PASS record/killed: killed hard, the movie still plays ($n frames, up to its last piece)"
    else echo "FAIL record/killed: $(head -3 "$s/k.txt" | tr '\n' ' ')"; fi
}


# ---- step 19: buttons, the picture in the window, filters (plans/19-polish.md) ----
# dots F X,Y=RRGGBB...: the first dot that is not as said, or nothing
dots() {
    local f=$1 p xy c; shift
    for p in "$@"; do
        xy=${p%=*}
        c=$(pngpx "$f" "${xy%,*}" "${xy#*,}" 2>&1 | tail -1)
        [ "$c" = "${p#*=}" ] || { echo "dot $xy is $c, want ${p#*=}"; return; }
    done
}
step19_checks() {
    local s=$B/s19 SV=$B/satview MC=$B/movcheck fd=$B/frontend rm=$B/s16/rm.iso R=tests/frontend/ref why a b c f i
    rm -rf "${B:?}/s19"
    mkdir -p "$s"
    : > "$s/err"
    local pp="$fd/padpaint.iso" H="--headless --mute"
    # the same test disc as another game (its product number changed)
    python3 -I -c 'import sys; d = bytearray(open(sys.argv[1], "rb").read()); d[0x20:0x27] = b"T-00001"; open(sys.argv[2], "wb").write(d)' "$pp" "$s/other.iso"

    # ---- SHARP is the picture as it was before step 19, dot for dot (the
    # references are the window of the step 18 build) ----
    "$SV" $H --frames 30 --win-shot "$s/w320.png" "$pp" 2>>"$s/err"
    run "$B/pngcmp" window/sharp-320 "$s/w320.png" $R/window-320.png 0,0=000050 959,671=500000
    "$SV" $H --frames 100 --win-shot "$s/w352.png" "$rm" 2>>"$s/err"
    run "$B/pngcmp" window/sharp-352 "$s/w352.png" $R/window-352.png 127,96=000000 128,96=F80000
    # interlaced hi-res has the shape of 352x240 (before step 19 it was half as wide)
    "$SV" $H --frames 170 --win-shot "$s/w704.png" "$rm" 2>>"$s/err"
    why=$(dots "$s/w704.png" 127,100=000000 128,100=F80000 831,100=F80000 832,100=000000 400,95=000000 400,96=F80000 400,255=00F800 400,256=0000F8)
    if [ -z "$why" ]; then echo "PASS window/sharp-704: 704x480 is placed as 352x240"; else echo "FAIL window/sharp-704: $why"; fi

    # ---- FILL and STRETCH, in a window that is no whole size, by the View
    # menu; remembered for the next run ----
    "$SV" $H --frames 20 --prefs "$s/fill" --menu "3:Scaling: Fill" "$pp" 2>>"$s/err" >/dev/null
    "$SV" $H --frames 20 --prefs "$s/fill" --window 1100x700 --win-shot "$s/fill.png" "$pp" 2>>"$s/err"
    why=$(dots "$s/fill.png" 49,100=000000 50,0=000050 1049,0=000050 1050,100=000000 500,349=000050 500,350=500000 500,699=500000)
    if [ -z "$why" ] && grep -q '^scaling=1$' "$s/fill/settings.txt"; then echo "PASS window/fill: FILL makes 320x224 1000x700 in 1100x700, and is remembered"
    else echo "FAIL window/fill: $why $(grep scaling "$s/fill/settings.txt" 2>&1)"; fi
    "$SV" $H --frames 20 --prefs "$s/str" --menu "3:Scaling: Stretch" "$pp" 2>>"$s/err" >/dev/null
    "$SV" $H --frames 20 --prefs "$s/str" --window 1100x700 --win-shot "$s/str.png" "$pp" 2>>"$s/err"
    why=$(dots "$s/str.png" 0,0=000050 1099,0=000050 0,699=500000 1099,699=500000 500,349=000050 500,350=500000)
    if [ -z "$why" ]; then echo "PASS window/stretch: STRETCH fills the whole window"; else echo "FAIL window/stretch: $why"; fi
    # 4:3: 352x240 and 704x480 are 896x672 in a 960x672 window
    mkdir -p "$s/43"
    printf 'scale=3\nscaling=1\nshape=1\n' >"$s/43/settings.txt"
    for f in 100 170; do
        "$SV" $H --frames $f --prefs "$s/43" --win-shot "$s/43-$f.png" "$rm" 2>>"$s/err"
        why=$(dots "$s/43-$f.png" 31,100=000000 32,100=F80000 927,100=F80000 928,100=000000 400,0=F80000 400,$([ $f = 100 ] && echo 671 || echo 340)=0000F8)
        if [ -z "$why" ]; then echo "PASS window/4:3-$f: a 240-line picture is 4:3 ($([ $f = 100 ] && echo 352x240 || echo 704x480))"
        else echo "FAIL window/4:3-$f: $why"; fi
    done
    # crisp: FILL between whole sizes smooths only where colours meet (the red
    # to green edge of line 80 is at row 250 of 700, 5 rows down: row 253 alone is
    # mixed; none mixed is jagged, three mixed is blurry)
    mkdir -p "$s/crisp"
    cp "$s/fill/settings.txt" "$s/crisp/"
    "$SV" $H --frames 40 --prefs "$s/crisp" --window 1100x710 --win-shot "$s/crisp.png" "$rm" 2>>"$s/err"
    why=$(dots "$s/crisp.png" 500,250=F80000 500,252=F80000 500,254=00F800 500,256=00F800)
    c=$(pngpx "$s/crisp.png" 500 253 2>&1 | tail -1)
    [ -z "$why" ] && case $c in F80000|00F800|*[!0-9A-F]*|"") why="row 253, on the edge, is $c, want a mix of F80000 and 00F800" ;; esac
    if [ -z "$why" ]; then echo "PASS window/crisp: at 3.13 times, only the one row on an edge is mixed"; else echo "FAIL window/crisp: $why"; fi

    # ---- the VIDEO page: scaling, shape, filter by keys, remembered ----
    "$SV" $H --frames 50 --prefs "$s/vp" --keys "$(kseq 3 cmd+P Down Down Down Down Down Down Down Return Right Down Down Right Down Right Down Left)" \
        --ui-shot "$s/vpage.png" --win-shot "$s/vwin.png" "$pp" 2>>"$s/err"
    if [ "$(grep -E '^(scale|scaling|shape|filter)=' "$s/vp/settings.txt" | tr '\n' ' ')" = "scale=4 scaling=1 shape=1 filter=2 " ]; then
        echo "PASS window/video-page: size, scaling, shape and filter changed in the VIDEO page and saved"
    else echo "FAIL window/video-page: $(tr '\n' ' ' <"$s/vp/settings.txt" 2>&1)"; fi
    run "$B/pngcmp" window/video-look "$s/vpage.png" $R/video-page.png

    # ---- filters ----
    for i in 1 2; do
        mkdir -p "$s/filt$i"
        printf 'scale=3\nfilter=%d\n' $i >"$s/filt$i/settings.txt"
        "$SV" $H --frames 40 --prefs "$s/filt$i" --win-shot "$s/filt$i.png" --record "$s/filt$i.mov" --screenshot "$s/fs$i.png" \
            --record-dir "$s/fd$i" --record-time T --keys 38:snap "$rm" 2>>"$s/err"
    done
    why=$(dots "$s/filt1.png" 10,0=F80000 10,1=F80000 10,2=560000 10,3=F80000 10,671=000056)
    if [ -z "$why" ]; then echo "PASS filter/scanlines: one row in three is dark at 3x, the others untouched"; else echo "FAIL filter/scanlines: $why"; fi
    run "$B/pngcmp" filter/crt-look "$s/filt2.png" $R/window-crt.png
    # never in a movie or a picture
    "$SV" $H --frames 40 --screenshot "$s/clean.png" "$rm" 2>>"$s/err"
    for i in 1 2; do
        f=$(ls "$s/fd$i"/*.png 2>/dev/null | head -1)
        "$MC" "$s/filt$i.mov" --compare 39 "$s/clean.png" >"$s/filt$i.txt" 2>&1
        read -r _ _ a b _ < <(grep '^COMPARE' "$s/filt$i.txt")
        if [ -n "$f" ] && cmp -s "$f" "$s/clean.png" && cmp -s "$s/fs$i.png" "$s/clean.png" && [ -n "$a" ] && near "$a" 0 3 && [ "$b" = 0 ]; then
            echo "PASS filter/clean-$i: no filter in the picture (P) or the movie (V)"
        else echo "FAIL filter/clean-$i: picture '$f' or the movie (mean $a, $b dots off) is not the clean frame"; fi
    done
    # the menu and the FPS box are drawn over it: their dots are pure
    "$SV" $H --frames 70 --prefs "$s/filt2" --keys 5:+F,6:-F --ui-shot "$s/fpsui.png" --win-shot "$s/fpswin.png" "$pp" 2>>"$s/err"
    "$SV" $H --frames 20 --prefs "$s/filt1" --keys 5:+cmd+P --ui-shot "$s/menui.png" --win-shot "$s/menwin.png" "$pp" 2>>"$s/err"
    why=$(python3 -I tests/harness/uiover.py "$s/fpsui.png" "$s/fpswin.png" F4F0FF 26204A 2>&1)
    [ -z "$why" ] && why=$(python3 -I tests/harness/uiover.py "$s/menui.png" "$s/menwin.png" FFD860 26204A 3E3478 2>&1)
    if [ -z "$why" ]; then echo "PASS filter/menu-over: the menu and the FPS box have no filter on them"; else echo "FAIL filter/menu-over: $why"; fi

    # ---- buttons: A on K in the menu, then K plays A and Z does nothing ----
    local TOA="cmd+P Up Up Up Up Up Return Down Return Down Down Down Down Down Return"
    "$SV" $H --frames 60 --prefs "$s/k" --shared "$s/shared" --keys "$(kseq 3 $TOA K Escape),50:+K" --screenshot "$s/k1.png" "$pp" 2>>"$s/err"
    why=$(dots "$s/k1.png" 0,35=F8F8F8 0,42=000050)
    [ -z "$why" ] && ! ls "$s/k/states" | grep -q '^T-00000_V1000.buttons.txt$' && why="no T-00000_V1000.buttons.txt ($(ls "$s/k/states"))"
    if [ -z "$why" ]; then echo "PASS buttons/remap: A put on K in the menu: K plays A"; else echo "FAIL buttons/remap: $why"; fi
    # remembered by this game, not by another one
    "$SV" $H --frames 30 --prefs "$s/k" --shared "$s/shared" --keys 10:+K --screenshot "$s/k2.png" "$pp" 2>>"$s/err"
    "$SV" $H --frames 30 --prefs "$s/k" --shared "$s/shared" --keys 10:+Z --screenshot "$s/k3.png" "$pp" 2>>"$s/err"
    "$SV" $H --frames 30 --prefs "$s/k" --shared "$s/shared" --keys 10:+Z --screenshot "$s/k4.png" "$s/other.iso" 2>>"$s/err"
    why=$(dots "$s/k2.png" 0,35=F8F8F8)
    [ -z "$why" ] && why=$(dots "$s/k3.png" 0,35=000050)
    [ -z "$why" ] && why=$(dots "$s/k4.png" 0,35=F8F8F8) && [ -n "$why" ] && why="the other game: $why"
    if [ -z "$why" ]; then echo "PASS buttons/per-game: the next run still has it, Z no longer does anything, another game keeps its own"
    else echo "FAIL buttons/per-game: $why"; fi
    # USE FOR ALL GAMES: a game without its own gets it; RESET TO DEFAULT
    # takes this game back to the built-in one, and only this game
    mkdir -p "$s/shared"
    "$SV" $H --frames 70 --prefs "$s/k" --shared "$s/shared" --keys "$(kseq 3 cmd+P Up Up Up Up Up Return Down Return Up Up Up Return Down Return Escape),50:+Z" \
        --screenshot "$s/k5.png" "$pp" 2>>"$s/err"
    "$SV" $H --frames 30 --prefs "$s/k-b" --shared "$s/shared" --keys 10:+K --screenshot "$s/k6.png" "$s/other.iso" 2>>"$s/err"
    why=$(dots "$s/k5.png" 0,35=F8F8F8) && [ -n "$why" ] && why="after RESET: $why"
    [ -z "$why" ] && why=$(dots "$s/k6.png" 0,35=F8F8F8) && [ -n "$why" ] && why="another game: $why"
    [ -z "$why" ] && [ ! -s "$s/shared/buttons.txt" ] && why="no buttons.txt for all games"
    if [ -z "$why" ]; then echo "PASS buttons/all-games: USE FOR ALL GAMES reaches another game, RESET TO DEFAULT brings this one's Z back"
    else echo "FAIL buttons/all-games: $why"; fi
    # Tab and F are refused and said so, Esc cancels: nothing changed or saved
    "$SV" $H --frames 45 --prefs "$s/r" --keys "$(kseq 3 $TOA Tab F)" --ui-shot "$s/refused.png" "$pp" 2>>"$s/err"
    run "$B/pngcmp" buttons/refused "$s/refused.png" $R/remap-refused.png
    "$SV" $H --frames 60 --prefs "$s/r" --keys "$(kseq 3 $TOA Tab Escape Escape),50:+Z" --screenshot "$s/r.png" "$pp" 2>>"$s/err"
    why=$(dots "$s/r.png" 0,35=F8F8F8)
    [ -z "$why" ] && ls "$s/r/states" | grep -q buttons && why="a buttons file was written"
    if [ -z "$why" ]; then echo "PASS buttons/cancel: Esc leaves the button as it was"; else echo "FAIL buttons/cancel: $why"; fi
    # a key in use swaps, as the page and ALL KEYS show: A on X, so B on Z
    "$SV" $H --frames 45 --prefs "$s/sw" --keys "$(kseq 3 $TOA X)" --ui-shot "$s/swap.png" "$pp" 2>>"$s/err"
    run "$B/pngcmp" buttons/swap "$s/swap.png" $R/remap-swap.png
    "$SV" $H --frames 30 --prefs "$s/sw" --keys "$(kseq 3 cmd+P Up Up Return)" --ui-shot "$s/swapkeys.png" "$pp" 2>>"$s/err"
    run "$B/pngcmp" buttons/all-keys "$s/swapkeys.png" $R/all-keys-swap.png
    # the pad, all with the pad: A on LB (Z's button, so they swap); the
    # menu still works with the pad's own A
    local P="4:+back,5:-back" n=7
    for f in dpup dpup dpup dpup dpup dpup a dpdown a dpright dpdown dpdown dpdown dpdown dpdown a leftshoulder; do
        P="$P,$n:+$f,$((n + 1)):-$f"; n=$((n + 2))
    done
    "$B/app/Demo.app/Contents/MacOS/Demo" $H --frames 70 --prefs "$s/pad" --vpad "$P,$n:+back,$((n + 1)):-back,60:+leftshoulder" \
        --screenshot "$s/pad.png" "$pp" 2>>"$s/err" >/dev/null
    why=$(dots "$s/pad.png" 0,35=F8F8F8 0,77=000050)
    if [ -z "$why" ]; then echo "PASS buttons/pad: LB put on A with the pad alone: LB plays A, not Z"; else echo "FAIL buttons/pad: $why"; fi
    # the menu keeps the pad's own d-pad whatever the game's is: with up and
    # down swapped, down then A is still SAVE STATE
    mkdir -p "$s/padud/states"
    sed 's/^pad1.UP=.*/pad1.UP=12/; s/^pad1.DOWN=.*/pad1.DOWN=11/' "$s/pad/states/T-00000_V1000.buttons.txt" >"$s/padud/states/T-00000_V1000.buttons.txt"
    "$B/app/Demo.app/Contents/MacOS/Demo" $H --frames 40 --prefs "$s/padud" --vpad 4:+back,5:-back,8:+dpdown,9:-dpdown,12:+a,13:-a,25:+dpdown \
        --screenshot "$s/padud.png" "$pp" 2>>"$s/err" >/dev/null
    why=$(dots "$s/padud.png" 0,21=F8F8F8 0,14=000050)
    [ -z "$why" ] && [ ! -s "$s/padud/states/T-00000_V1000.slot1.state" ] && why="down and A did not save a state"
    if [ -z "$why" ]; then echo "PASS buttons/menu-pad: the menu uses the pad's own d-pad, the game the changed one"; else echo "FAIL buttons/menu-pad: $why"; fi
    # player 2 on the keyboard: A on M, port 2 has a pad and sees it
    "$SV" $H --frames 60 --prefs "$s/p2" --keys "$(kseq 3 cmd+P Up Up Up Up Up Return Down Return Right Right Down Down Down Down Down Return M Escape),55:+M" \
        --screenshot "$s/p2.png" "$pp" 2>>"$s/err"
    why=$(dots "$s/p2.png" 0,35=000050 0,147=F8F8F8 0,154=500000)
    if [ -z "$why" ]; then echo "PASS buttons/player-2: a key given to player 2 plays on port 2"; else echo "FAIL buttons/player-2: $why"; fi
}

run_checks() {
    # ---- build ----
    local ok=1
    cc_obj runtime/sh2/sh2_isa.c        "$B/obj/sh2_isa.o"   || ok=0
    cc_obj runtime/sh2/sh2.c            "$B/obj/sh2.o"       || ok=0
    cc_obj tools/sh2asm/sh2asm.c        "$B/obj/sh2asm.o"    || ok=0
    cc_obj tests/harness/testprog.c     "$B/obj/testprog.o"  || ok=0
    cc_obj runtime/recomp/rc_runtime.c  "$B/obj/rc_runtime.o" || ok=0
    cc_obj tests/harness/difftest.c     "$B/obj/difftest.o"  || ok=0
    cc_obj runtime/sh2/sh2_onchip.c     "$B/obj/sh2_onchip.o" || ok=0
    cc_obj runtime/sh2/dualsh2.c        "$B/obj/dualsh2.o"   || ok=0
    cc_obj tests/harness/dualtest.c     "$B/obj/dualtest.o"  || ok=0
    cc_obj runtime/saturn/saturn.c      "$B/obj/saturn.o"    || ok=0
    cc_obj runtime/saturn/smpc.c        "$B/obj/smpc.o"      || ok=0
    cc_obj runtime/saturn/scu.c         "$B/obj/scu.o"       || ok=0
    cc_obj runtime/saturn/scu_dma.c     "$B/obj/scu_dma.o"   || ok=0
    cc_obj runtime/saturn/scu_dsp.c     "$B/obj/scu_dsp.o"   || ok=0
    cc_obj runtime/saturn/vdp2.c        "$B/obj/vdp2.o"      || ok=0
    cc_obj runtime/saturn/vdp2_render.c "$B/obj/vdp2_render.o" || ok=0
    cc_obj runtime/saturn/vdp1.c        "$B/obj/vdp1.o"      || ok=0
    cc_obj runtime/saturn/vdp1_draw.c   "$B/obj/vdp1_draw.o" || ok=0
    cc_obj runtime/saturn/vdp1_hi.c     "$B/obj/vdp1_hi.o"   || ok=0
    cc_obj runtime/m68k/m68k.c          "$B/obj/m68k.o"      || ok=0
    cc_obj runtime/saturn/scsp.c        "$B/obj/scsp.o"      || ok=0
    cc_obj runtime/saturn/scsp_slot.c   "$B/obj/scsp_slot.o" || ok=0
    cc_obj runtime/saturn/scsp_dsp.c    "$B/obj/scsp_dsp.o"  || ok=0
    cc_obj runtime/saturn/sound.c       "$B/obj/sound.o"     || ok=0
    cc_obj tools/m68kasm/m68kasm.c      "$B/obj/m68kasm.o"   || ok=0
    cc_obj tests/harness/saturntest.c   "$B/obj/saturntest.o" || ok=0
    cc_obj tests/harness/vdp2_ref.c     "$B/obj/vdp2_ref.o" || ok=0
    cc_obj runtime/util/png.c           "$B/obj/png.o"       || ok=0
    cc_obj runtime/util/wav.c           "$B/obj/wav.o"       || ok=0
    cc_obj tests/harness/satcompare.c   "$B/obj/satcompare.o" || ok=0
    cc_obj runtime/disc/disc.c          "$B/obj/disc.o"      || ok=0
    cc_obj runtime/disc/cdsector.c      "$B/obj/cdsector.o"  || ok=0
    cc_obj runtime/saturn/cdblock.c     "$B/obj/cdblock.o"   || ok=0
    cc_obj runtime/saturn/cdblock_fs.c  "$B/obj/cdblock_fs.o" || ok=0
    cc_obj runtime/disc/ip.c            "$B/obj/ip.o"        || ok=0
    cc_obj runtime/saturn/state.c       "$B/obj/state.o"     || ok=0
    cc_obj runtime/hle/hle_bios.c       "$B/obj/hle_bios.o"  || ok=0
    cc_obj runtime/hle/hle_bup.c        "$B/obj/hle_bup.o"  || ok=0
    cc_obj runtime/saturn/report.c      "$B/obj/report.o"    || ok=0
    cc_obj tools/mkdisc/mkdisc_lib.c    "$B/obj/mkdisc_lib.o" || ok=0
    cc_obj tests/harness/disctest.c     "$B/obj/disctest.o"  || ok=0
    local L="$B/obj/sh2_isa.o $B/obj/sh2asm.o"
    cc_exe "$B/sh2asm"    tools/sh2asm/main.c $L || ok=0
    cc_exe "$B/test_isa"  tests/harness/test_isa.c $L || ok=0
    cc_exe "$B/sh2test"   tests/harness/sh2test.c "$B/obj/testprog.o" "$B/obj/sh2.o" $L || ok=0
    cc_exe "$B/sh2recomp" recomp/sh2recomp.c "$B/obj/sh2_isa.o" || ok=0
    cc_exe "$B/genprog"   tools/genprog/genprog.c || ok=0
    cc_exe "$B/onchip_unit" tests/harness/onchip_unit.c "$B/obj/sh2_onchip.o" "$B/obj/sh2.o" "$B/obj/sh2_isa.o" || ok=0
    local SAT="$B/obj/saturn.o $B/obj/smpc.o $B/obj/scu.o $B/obj/scu_dma.o $B/obj/scu_dsp.o $B/obj/vdp2.o $B/obj/vdp2_render.o $B/obj/vdp1.o $B/obj/vdp1_draw.o $B/obj/vdp1_hi.o $B/obj/dualsh2.o $B/obj/sh2_onchip.o $B/obj/m68k.o $B/obj/scsp.o $B/obj/scsp_slot.o $B/obj/scsp_dsp.o $B/obj/sound.o $B/obj/cdblock.o $B/obj/cdblock_fs.o $B/obj/disc.o $B/obj/cdsector.o"
    cc_exe "$B/saturn_unit" tests/harness/saturn_unit.c $SAT "$B/obj/sh2.o" "$B/obj/sh2_isa.o" || ok=0
    cc_exe "$B/vdp2_unit" tests/harness/vdp2_unit.c $SAT "$B/obj/sh2.o" "$B/obj/sh2_isa.o" || ok=0
    cc_exe "$B/vdp1_unit" tests/harness/vdp1_unit.c $SAT "$B/obj/sh2.o" "$B/obj/sh2_isa.o" || ok=0
    cc_exe "$B/vdp1_hi_unit" tests/harness/vdp1_hi_unit.c $SAT "$B/obj/sh2.o" "$B/obj/sh2_isa.o" -lm || ok=0
    cc_exe "$B/scu_unit" tests/harness/scu_unit.c $SAT "$B/obj/sh2.o" "$B/obj/sh2_isa.o" || ok=0
    cc_exe "$B/m68kasm" tools/m68kasm/main.c "$B/obj/m68kasm.o" || ok=0
    cc_exe "$B/m68ktest" tests/harness/m68ktest.c "$B/obj/m68kasm.o" "$B/obj/m68k.o" || ok=0
    cc_exe "$B/scsp_unit" tests/harness/scsp_unit.c $SAT "$B/obj/m68kasm.o" "$B/obj/sh2.o" "$B/obj/sh2_isa.o" || ok=0
    local DISCL="$B/obj/ip.o"     # with $SAT, which holds the disc layer
    cc_exe "$B/mkdisc"  tools/mkdisc/main.c "$B/obj/mkdisc_lib.o" "$B/obj/cdsector.o" || ok=0
    cc_exe "$B/satdisc" tools/satdisc/satdisc.c "$B/obj/disc.o" "$B/obj/cdsector.o" "$B/obj/ip.o" || ok=0
    cc_exe "$B/cd_unit" tests/harness/cd_unit.c "$B/obj/mkdisc_lib.o" $SAT "$B/obj/sh2.o" "$B/obj/sh2_isa.o" || ok=0
    cc_exe "$B/disc_unit" tests/harness/disc_unit.c "$B/obj/hle_bios.o" "$B/obj/hle_bup.o" "$B/obj/mkdisc_lib.o" $DISCL $SAT \
        "$B/obj/sh2.o" "$B/obj/sh2_isa.o" || ok=0
    # ---- step 6: the SDL3 front end (SDL3 from Homebrew, or SDL3_PREFIX) ----
    local sdl=""
    for sdl in ${SDL3_PREFIX:-} /opt/homebrew /usr/local; do
        [ -e "$sdl/include/SDL3/SDL.h" ] && break
        sdl=""
    done
    SDL_OK=0
    if [ -n "$sdl" ]; then
        local SDLC="-I$sdl/include" SDLL="-L$sdl/lib -lSDL3 -Wl,-rpath,$sdl/lib"
        cc_exe "$B/padmap_unit" $SDLC tests/harness/padmap_unit.c runtime/frontend/padmap.c || ok=0
        # step 11: the front end is a library (frontend.c) with a menu bar (Objective-C)
        "$CC" -O1 -Wall -Wextra -fobjc-arc $SDLC -c runtime/frontend/menu_mac.m -o "$B/obj/menu_mac.o" 2>>"$WARN" || ok=0
        # step 16: movies with AVFoundation, and movcheck to read them back
        "$CC" -O1 -Wall -Wextra -fobjc-arc -c runtime/frontend/record_mac.m -o "$B/obj/record_mac.o" 2>>"$WARN" || ok=0
        local AVF="-framework AVFoundation -framework CoreMedia -framework CoreVideo"
        "$CC" -O1 -Wall -Wextra -fobjc-arc tools/movcheck/movcheck.m "$B/obj/png.o" "$B/obj/wav.o" -lz -framework Foundation $AVF \
            -o "$B/movcheck" 2>>"$WARN" || ok=0
        cc_exe "$B/record_unit" tests/harness/record_unit.c "$B/obj/record_mac.o" -framework Foundation $AVF || ok=0
        # step 13: save states, rewind, pause menu, controllers (plans/13-gui.md)
        local FE13="runtime/frontend/pads.c runtime/frontend/pause.c runtime/frontend/overlay.c runtime/frontend/video.c runtime/frontend/font.c runtime/frontend/rewind.c"
        cc_exe "$B/satview" $SDLC runtime/frontend/satview.c runtime/frontend/frontend.c runtime/frontend/padmap.c \
            runtime/frontend/settings.c $FE13 "$B/obj/state.o" "$B/obj/menu_mac.o" "$B/obj/hle_bios.o" "$B/obj/hle_bup.o" \
            "$B/obj/report.o" "$B/obj/ip.o" "$B/obj/png.o" "$B/obj/wav.o" $SAT "$B/obj/sh2.o" "$B/obj/sh2_isa.o" "$B/obj/record_mac.o" \
            -lz $SDLL -framework Cocoa $AVF || ok=0
        # step 13: the launcher
        cc_exe "$B/launcher" $SDLC launcher/launcher.c launcher/library.c launcher/build.c runtime/frontend/pads.c \
            runtime/frontend/padmap.c runtime/frontend/font.c "$B/obj/png.o" "$B/obj/disc.o" "$B/obj/cdsector.o" \
            "$B/obj/ip.o" -lz -lm $SDLL || ok=0
        SDL_OK=1
    fi
    cc_exe "$B/settings_unit" tests/harness/settings_unit.c runtime/frontend/settings.c runtime/frontend/video.c || ok=0
    cc_exe "$B/state_unit" tests/harness/state_unit.c runtime/frontend/rewind.c "$B/obj/state.o" "$B/obj/hle_bios.o" "$B/obj/hle_bup.o" \
        "$B/obj/ip.o" $SAT "$B/obj/sh2.o" "$B/obj/sh2_isa.o" -lz || ok=0
    cc_exe "$B/launcher_unit" tests/harness/launcher_unit.c launcher/library.c runtime/frontend/font.c \
        runtime/frontend/pause.c runtime/frontend/overlay.c runtime/frontend/video.c "$B/obj/png.o" -lz || ok=0
    cc_exe "$B/video_unit" tests/harness/video_unit.c runtime/frontend/video.c || ok=0
    cc_exe "$B/pngcmp" tests/harness/pngcmp.c "$B/obj/png.o" -lz || ok=0
    cc_exe "$B/wavcmp" tests/harness/wavcmp.c "$B/obj/wav.o" || ok=0
    if [ $ok = 1 ]; then echo "PASS build: tools and libraries compiled"; else echo "FAIL build: something did not compile (see $WARN)"; return; fi

    # ---- step 1 ----
    run "$B/test_isa"
    run "$B/sh2test" tests/sh2 tests/recomp
    run "$B/sh2test" --asm-errors tests/asm_errors

    # ---- step 3: exact values of the on-chip modules ----
    run "$B/onchip_unit"

    # ---- step 4: exact values of the memory map, SMPC and SCU ----
    run "$B/saturn_unit"

    # ---- step 6: exact values of the VDP2 timing, registers and small pictures ----
    run "$B/vdp2_unit"
    run "$B/vdp1_unit"
    run "$B/vdp1_hi_unit"       # step 24: the large polygons

    # ---- step 8: exact values of the SCU: timers, DMA, the DSP ----
    run "$B/scu_unit"

    # ---- step 9: the 68000 (assembler encodings and errors, hand-worked
    # programs) and exact values of the SCSP ----
    run "$B/m68ktest" --encodings tests/m68kasm/encodings.txt
    run "$B/m68ktest" --asm-errors tests/asm_errors_68k
    run "$B/m68ktest" tests/m68k
    run "$B/scsp_unit"

    # ---- step 6: the front end: key map, and a test disc run headless with
    # scripted keys and a virtual controller, its last frame checked ----
    if [ "$SDL_OK" = 1 ]; then
        mkdir -p "$B/layout_files"
        run "$B/padmap_unit" "$B/layout_files"
        local fd=$B/frontend
        mkdir -p "$fd"
        if "$B/sh2asm" tests/frontend/padpaint.s -o "$fd/prog.bin" 2>"$fd/err" && \
           args=$("$B/sh2test" --disc-args tests/frontend/padpaint.s "$fd/prog.bin" 2>"$fd/err") && \
           "$B/mkdisc" -o "$fd/padpaint.iso" $args 2>"$fd/err"; then
            # port 1: Z (A) pressed then let go, Return (Start) held, controller east button ("b" in SDL mapping names: B) and d-pad down held
            # 21 frames: the first frame that shows Z let go at frame 20, so a screenshot taken a frame early fails
            if "$B/satview" --headless --frames 21 --keys 5:+Z,10:+Return,20:-Z --vpad 12:+b,15:+dpdown \
                   --screenshot "$fd/padpaint.png" "$fd/padpaint.iso" 2>"$fd/err"; then
                run "$B/pngcmp" frontend/padpaint "$fd/padpaint.png" tests/frontend/ref/padpaint.png \
                    0,0=000050 0,13=000050 0,14=F8F8F8 0,20=F8F8F8 0,21=000050 0,28=F8F8F8 319,34=F8F8F8 \
                    0,35=000050 0,41=000050 0,49=F8F8F8 319,55=F8F8F8 0,56=000050 0,111=000050 0,112=500000 319,223=500000
            else
                echo "FAIL frontend/padpaint: satview failed: $(cat "$fd/err")"
            fi
        else
            echo "FAIL frontend/padpaint: cannot build its disc: $(cat "$fd/err")"
        fi
        # step 20: --vram-timing. This program gives NBG0 no slot for its dots:
        # drawn as always without the option, only the green back screen with it
        why=""
        if "$B/sh2asm" tests/vdp2/cell16.s -o "$fd/cells.bin" 2>"$fd/err" && \
           "$B/mkdisc" -o "$fd/cells.iso" --first 0x06004000 --title CELLS "$fd/cells.bin=0.BIN" >/dev/null 2>"$fd/err" && \
           "$B/satview" --headless --mute --frames 40 --screenshot "$fd/vt0.png" "$fd/cells.iso" 2>"$fd/err" && \
           "$B/satview" --headless --mute --vram-timing --frames 40 --screenshot "$fd/vt1.png" "$fd/cells.iso" 2>"$fd/err"; then
            why=$(dots "$fd/vt0.png" 0,0=F80000 1,0=F8F8F8 100,100=00F800; dots "$fd/vt1.png" 0,0=00F800 1,0=00F800 100,100=00F800)
        else why="cannot run it: $(cat "$fd/err")"; fi
        if [ -z "$why" ]; then echo "PASS frontend/vram-timing: a layer without its reading slots shows as always, and is gone with --vram-timing"
        else echo "FAIL frontend/vram-timing: $why"; fi
        # step 24: --polygons and the View menu. The diamond's edge is finer in
        # the window, in a picture (P) and in a movie, the sprite corner is
        # not; the machine and --screenshot are as without it
        local po=$fd/poly a b
        rm -rf "${po:?}"; mkdir -p "$po"
        why=""
        if "$B/sh2asm" tests/vdp1/distorted.s -o "$po/d.bin" 2>"$fd/err" && \
           "$B/mkdisc" -o "$po/d.iso" --first 0x06004000 --title DISTORTED "$po/d.bin=0.BIN" >/dev/null 2>"$fd/err"; then
            for a in 1 3; do
                "$B/satview" --headless --mute --frames 40 --polygons $a --state-sum --screenshot "$po/s$a.png" --win-shot "$po/w$a.png" \
                    --record "$po/m$a.mov" --record-dir "$po/r$a" --record-time T --keys 38:snap "$po/d.iso" 2>"$fd/err" >"$po/sum$a" || why="satview failed: $(cat "$fd/err")"
            done
            [ -z "$why" ] && { grep -q '^STATE' "$po/sum1" && cmp -s "$po/sum1" "$po/sum3" || why="the machine's state is not the same"; }
            [ -z "$why" ] && { cmp -s "$po/s1.png" "$po/s3.png" || why="--screenshot is not the same"; }
            # the diamond's left corner is dot 63,7: at 3x its upper edge has one-dot steps
            [ -z "$why" ] && why=$(dots "$po/w1.png" 192,18=00F800 192,20=00F800 191,18=000000)
            [ -z "$why" ] && why=$(dots "$po/w3.png" 211,22=00F800 200,18=00F800 192,18=000000 21,0=080000 23,2=080000)
            a=$(ls "$po"/r3/*.png 2>/dev/null | head -1); b=$(ls "$po"/r1/*.png 2>/dev/null | head -1)
            [ -z "$why" ] && { [ -n "$b" ] && cmp -s "$b" "$po/s1.png" || why="the picture (P) at 1x is not the frame"; }
            [ -z "$why" ] && { [ -n "$a" ] && why=$(dots "$a" 211,22=00F800 192,18=000000 959,671=000000) || why="no picture (P) at 3x"; }
            # dot 192,18 of the 3x picture is black, the whole Saturn dot 64,6 green: 256,56 in the movie
            for a in 1 3; do
                b=$("$B/movcheck" "$po/m$a.mov" --pixel 1:256,56 | awk '/^SIZE 1280 960$/ { z = 1 } /^PIXEL/ && z { print $5 }')
                [ -z "$why" ] && { [ "$a$([ $((16#${b:2:2})) -gt 128 ] && echo green || echo black)" = "$([ $a = 1 ] && echo 1green || echo 3black)" ] || why="the movie at ${a}x has '$b' at 256,56"; }
            done
        else why="cannot build its disc: $(cat "$fd/err")"; fi
        if [ -z "$why" ]; then echo "PASS frontend/polygons: --polygons 3 sharpens the window, the picture (P) and the movie; state and --screenshot are the same"
        else echo "FAIL frontend/polygons: $why"; fi
        # a movie of a moving road, switched to 4x and back while it records:
        # frames 10, 30 and 50 are the pictures saved then. (A 4x picture
        # differs more: H.264 has the colours at half size. The normal
        # picture in its place would differ by 9.3, the right one by 5.8.)
        why=""
        if python3 -I tests/stress/gen.py polygons 1 "$po/road.s" --tools "$B" 2>"$fd/err" && "$B/sh2asm" "$po/road.s" -o "$po/road.bin" 2>"$fd/err" && \
           "$B/mkdisc" -o "$po/road.iso" --first 0x06004000 --title ROAD "$po/road.bin=0.BIN" >/dev/null 2>"$fd/err" && \
           "$B/satview" --headless --mute --frames 60 --prefs "$po/pr" --record "$po/road.mov" --record-dir "$po/rr" --record-time T \
               --keys 11:snap,31:snap,51:snap --menu "20:Polygons: 4x,40:Polygons: Original" "$po/road.iso" >/dev/null 2>"$fd/err"; then
            "$B/movcheck" "$po/road.mov" >"$po/road.txt"
            movie_ok record/polygons "$po/road.txt" 60 || why="-"
            for a in "10:ROAD T.png:1" "30:ROAD T 2.png:7" "50:ROAD T 3.png:1"; do
                b=${a#*:}
                b=$("$B/movcheck" "$po/road.mov" --compare "${a%%:*}" "$po/rr/${b%:*}" | awk '$1 == "COMPARE" { print $3 }')
                [ -z "$why" ] && { near "$b" 0 "${a##*:}" || why="frame ${a%%:*} is not the picture saved then (mean difference '$b')"; }
            done
        else why="cannot run it: $(tail -2 "$fd/err")"; fi
        if [ -z "$why" ]; then echo "PASS record/polygons: switched to 4x and back while recording, the movie shows each as it was shown"
        elif [ "$why" != - ]; then echo "FAIL record/polygons: $why"; fi
        # its dots exactly: 3x made 4x (averaged), and a 640x224 frame's shape
        why=""
        if "$B/record_unit" "$po/u.mov" 2>"$fd/err"; then
            b=""
            for a in 0 1 2 3 4 5 6 7; do b="$b --pixel 0:$((640 + a)),480 --pixel 1:640,$((480 + a))"; done
            # shellcheck disable=SC2086
            "$B/movcheck" "$po/u.mov" $b --pixel 2:640,20 --pixel 2:640,40 --pixel 2:640,920 --pixel 2:640,940 >"$po/u.txt"
            why=$(python3 -I - "$po/u.txt" <<'PY'
import sys
bar = [255, 85, 85, 255, 0, 170, 170, 0]
want = {(0, 640 + i, 480): v for i, v in enumerate(bar)}
want.update({(1, 640, 480 + i): v for i, v in enumerate(bar)})
want.update({(2, 640, 20): 0, (2, 640, 40): 255, (2, 640, 920): 255, (2, 640, 940): 0})
got = {}
for l in open(sys.argv[1]):
    if l.startswith("PIXEL"):
        n, x, y, c = l.split()[1:]
        got[int(n), int(x), int(y)] = int(c[2:4], 16)
bad = [f"frame {k[0]} dot {k[1]},{k[2]} is {got.get(k)}, want {v}" for k, v in want.items() if abs(got.get(k, 999) - v) > 12]
print(bad[0] if bad else "", end="")
PY
)
        else why="record_unit failed: $(tail -2 "$fd/err")"; fi
        if [ -z "$why" ]; then echo "PASS record/polygons-dots: large pictures averaged and placed right in the movie"
        else echo "FAIL record/polygons-dots: $why"; fi
        why=""
        "$B/satview" --headless --mute --frames 10 --prefs "$po/p" --menu "3:Polygons: 3x" "$po/d.iso" >/dev/null 2>"$fd/err"
        grep -q '^polygons=3$' "$po/p/settings.txt" 2>/dev/null || why="the View menu's 3x is not saved"
        "$B/satview" --headless --mute --frames 40 --prefs "$po/p" --win-shot "$po/w3p.png" "$po/d.iso" 2>"$fd/err"
        "$B/satview" --headless --mute --frames 40 --polygons 3 --win-shot "$po/w3n.png" "$po/d.iso" 2>"$fd/err"
        [ -z "$why" ] && { cmp -s "$po/w3p.png" "$po/w3n.png" || why="the next run does not use it"; }
        # the menu over the large picture; from 3X right, right: ORIGINAL
        "$B/satview" --headless --mute --frames 30 --prefs "$po/p" --ui-shot "$po/ui.png" --win-shot "$po/uiw.png" --keys 20:+cmd+P "$po/d.iso" 2>"$fd/err"
        [ -z "$why" ] && why=$(python3 -I tests/harness/uiover.py "$po/ui.png" "$po/uiw.png" FFD860 26204A 3E3478 2>&1)
        "$B/satview" --headless --mute --frames 50 --prefs "$po/p" --keys "$(kseq 3 cmd+P Down Down Down Down Down Down Down Return Down Down Down Down Down Right Right)" "$po/d.iso" 2>"$fd/err"
        [ -z "$why" ] && { grep -q '^polygons=1$' "$po/p/settings.txt" || why="POLYGONS in the VIDEO page: $(grep polygons "$po/p/settings.txt")"; }
        if [ -z "$why" ]; then echo "PASS frontend/polygons-menu: set in the View menu and the VIDEO page, remembered, the menu is drawn over the large picture"
        else echo "FAIL frontend/polygons-menu: $why"; fi
        # step 9: the sound of a test disc, 10 frames, written with --wav
        if "$B/sh2asm" tests/frontend/beep.s -o "$fd/beep.bin" 2>"$fd/err" && \
           args=$("$B/sh2test" --disc-args tests/frontend/beep.s "$fd/beep.bin" 2>"$fd/err") && \
           "$B/mkdisc" -o "$fd/beep.iso" $args 2>"$fd/err"; then
            if "$B/satview" --headless --frames 10 --wav "$fd/beep.wav" "$fd/beep.iso" 2>"$fd/err"; then
                run "$B/wavcmp" frontend/beep "$fd/beep.wav" tests/frontend/ref/beep.wav \
                    6000,12000 6000,12000 -6000,-12000 -6000,-12000 6000,12000 6000,12000 -6000,-12000 -6000,-12000
            else
                echo "FAIL frontend/beep: satview failed: $(cat "$fd/err")"
            fi
        else
            echo "FAIL frontend/beep: cannot build its disc: $(cat "$fd/err")"
        fi
        # step 10: CD audio of a test disc's audio track, 20 frames
        if "$B/sh2asm" tests/frontend/cdaudio.s -o "$fd/cdaudio.bin" 2>"$fd/err" && \
           args=$("$B/sh2test" --disc-args tests/frontend/cdaudio.s "$fd/cdaudio.bin" 2>"$fd/err") && \
           "$B/mkdisc" --cue "$fd/cdaudio.cue" $args 2>"$fd/err"; then
            if "$B/satview" --headless --frames 20 --wav "$fd/cdaudio.wav" "$fd/cdaudio.cue" 2>"$fd/err"; then
                run "$B/wavcmp" frontend/cdaudio "$fd/cdaudio.wav" tests/frontend/ref/cdaudio.wav \
                    2000,4000 2007,3995 2014,3990 2021,3985 2028,3980
            else
                echo "FAIL frontend/cdaudio: satview failed: $(cat "$fd/err")"
            fi
        else
            echo "FAIL frontend/cdaudio: cannot build its disc: $(cat "$fd/err")"
        fi
        # step 14: the black-screen report names the right reason (tests/report)
        local rf rn ok_r want
        for rf in tests/report/*.s; do
            rn=$(basename "$rf" .s)
            if "$B/sh2asm" "$rf" -o "$fd/rep_$rn.bin" 2>"$fd/err" && \
               args=$("$B/sh2test" --disc-args "$rf" "$fd/rep_$rn.bin" 2>"$fd/err") && \
               "$B/mkdisc" -o "$fd/rep_$rn.iso" $args 2>"$fd/err"; then
                rm -f "$fd/rep_$rn.txt"
                if "$B/satview" --headless --mute --frames 620 --report "$fd/rep_$rn.txt" "$fd/rep_$rn.iso" 2>"$fd/err"; then
                    ok_r=1
                    while IFS= read -r want; do
                        grep -qF "$want" "$fd/rep_$rn.txt" || { echo "FAIL report/$rn: the report does not say: $want"; ok_r=0; }
                    done < <(sed -n 's/^; REPORT //p' "$rf")
                    [ -n "$(sed -n 's/^; REPORT //p' "$rf")" ] || { echo "FAIL report/$rn: no REPORT line"; ok_r=0; }
                    [ $ok_r = 1 ] && echo "PASS report/$rn: $(sed -n 's/^Most likely: //p' "$fd/rep_$rn.txt")"
                else
                    echo "FAIL report/$rn: satview failed: $(cat "$fd/err")"
                fi
            else
                echo "FAIL report/$rn: cannot build its disc: $(cat "$fd/err")"
            fi
        done
        # under 10 seconds dark is not a black screen yet: no note, the report says so
        if [ -e "$fd/rep_dark.iso" ] && "$B/satview" --headless --mute --frames 590 --report "$fd/rep_dark590.txt" "$fd/rep_dark.iso" 2>"$fd/err"; then
            if grep -q "^No black screen" "$fd/rep_dark590.txt"; then echo "PASS report/short: 590 dark frames are not a black screen yet"
            else echo "FAIL report/short: 590 dark frames already reported as a black screen"; fi
        else
            echo "FAIL report/short: satview failed"
        fi
        # ---- step 11: the Mac app, made by scripts/mkapp.sh from our demo disc ----
        app_checks
        # ---- step 13: save states, rewind, controllers, the launcher ----
        step13_checks
        # ---- step 16: movies and pictures ----
        step16_checks
        # ---- step 19: buttons, the picture in the window, filters ----
        step19_checks
    else
        echo "FAIL frontend/sdl3: SDL3 not found in /opt/homebrew or /usr/local (brew install sdl3, or set SDL3_PREFIX)"
    fi

    # ---- step 13: the launcher's library and layout, the pause menu ----
    rm -rf "$B/launcher_files"
    mkdir -p "$B/launcher_files"
    run "$B/launcher_unit" launcher/art "$B/launcher_files"
    run "$B/video_unit"

    # ---- step 11: settings and backup RAM files ----
    mkdir -p "$B/settings_files"
    run "$B/settings_unit" "$B/settings_files"

    # ---- step 5: disc images, IP.BIN and the HLE BIOS from C ----
    run "$B/disc_unit" "$B/unit_discs"

    # ---- step 10: sectors, cue sheets and the CD block from C ----
    mkdir -p "$B/cd_unit_discs"
    run "$B/cd_unit" "$B/cd_unit_discs"

    # ---- step 2: differential tests ----
    for seed in 1 2 3 4 5 6 7 8 9 10 11 12; do
        "$B/genprog" "$seed" > "$B/gen/gen$seed.s"
    done
    local f name bin src exe entries
    local D="$B/obj/dualtest.o $B/obj/dualsh2.o $B/obj/sh2_onchip.o"
    local S="$B/obj/saturntest.o $B/obj/satcompare.o $B/obj/vdp2_ref.o $B/obj/png.o $B/obj/wav.o $B/obj/m68kasm.o $SAT"
    for f in tests/sh2/*.s tests/recomp/*.s "$B"/gen/*.s tests/onchip/*.s tests/twocpu/*.s tests/saturn/*.s tests/vdp2/*.s tests/vdp1/*.s tests/scu/*.s tests/sound/*.s; do
        [ -e "$f" ] || continue
        local kind
        kind=$(basename "$(dirname "$f")")
        name=$(basename "$(dirname "$f")")_$(basename "$f" .s)
        bin=$B/rc/$name.bin
        src=$B/rc/$name.c
        exe=$B/rc/$name
        if ! "$B/sh2asm" "$f" -o "$bin" 2>"$B/rc/$name.err"; then
            echo "FAIL rc/$name: does not assemble: $(cat "$B/rc/$name.err")"; continue
        fi
        entries=$("$B/sh2test" --entries "$f")
        if ! "$B/sh2recomp" -i "$bin" $entries -o "$src" 2>"$B/rc/$name.log"; then
            echo "FAIL rc/$name: sh2recomp failed: $(cat "$B/rc/$name.log")"; continue
        fi
        # step 4: the Saturn machine
        if [ "$kind" = saturn ] || [ "$kind" = vdp2 ] || [ "$kind" = vdp1 ] || [ "$kind" = scu ] || [ "$kind" = sound ]; then
            if ! "$CC" $CFLAGS -I runtime/recomp "$src" $S "$B/obj/rc_runtime.o" \
                 "$B/obj/testprog.o" "$B/obj/sh2.o" $L -lz -o "$exe.sat" 2>>"$WARN"; then
                echo "FAIL rc/$name: generated C does not link with the Saturn harness"; continue
            fi
            mkdir -p "$B/pictures"
            run "$exe.sat" --out "$B/pictures" "$f"
            continue
        fi
        # step 2: one CPU on plain RAM (not for programs that need the chip)
        if [ "$kind" != onchip ] && [ "$kind" != twocpu ]; then
            if ! "$CC" $CFLAGS -I runtime/recomp "$src" "$B/obj/difftest.o" "$B/obj/rc_runtime.o" \
                 "$B/obj/testprog.o" "$B/obj/sh2.o" $L -o "$exe" 2>>"$WARN"; then
                echo "FAIL rc/$name: generated C does not compile"; continue
            fi
            run "$exe" "$f"
        fi
        # step 3: the two-CPU machine with the on-chip modules
        if ! "$CC" $CFLAGS -I runtime/recomp "$src" $D "$B/obj/rc_runtime.o" \
             "$B/obj/testprog.o" "$B/obj/sh2.o" $L -o "$exe.dual" 2>>"$WARN"; then
            echo "FAIL rc/$name: generated C does not link with the two-CPU harness"; continue
        fi
        run "$exe.dual" "$f"
    done
    # ---- step 5: programs booted from our own discs, recompiled in two
    # passes: first from the first-read entry alone, then again with the
    # addresses the first run had to interpret ----
    local DT="$B/obj/disctest.o $B/obj/satcompare.o $B/obj/hle_bios.o $B/obj/hle_bup.o $DISCL $SAT"
    # step 10: the CD programs the plan names must all be there
    for f in cd_files cd_irqdma cd_mode2 cd_audio; do
        [ -e "tests/cd/$f.s" ] || echo "FAIL cd/$f: tests/cd/$f.s is missing"
    done
    # (step 10: tests/cd programs too; their discs have mode 2 sectors or
    # audio tracks, which only the .cue holds, so they run from the .cue)
    local dd args ent img v
    # step 15: the stress programs at level 1, stopping after 12 frames
    local sn
    mkdir -p "$B/stress"
    rm -f "$B"/stress/*.s
    for sn in sprites polygons backgrounds twocpu interrupts latecode sound scu cdstream everything; do
        python3 -I tests/stress/gen.py "$sn" 1 "$B/stress/$sn.s" --frames 12 --tools "$B" 2>"$B/stress/err" || \
            echo "FAIL stress/$sn: gen.py: $(tail -3 "$B/stress/err")"
    done
    # step 17: the hardware-wait programs, one disc each (plans/17-hardware-waits.md);
    # every wait must end and every test show 1 (EXPECT lines), interpreted and recompiled
    local wn
    mkdir -p "$B/waits"
    rm -f "$B"/waits/*.s
    for wn in $(python3 -I tests/waits/gen.py --list); do
        python3 -I tests/waits/gen.py "$wn" "$B/waits/wait_$wn.s" --tools "$B" 2>"$B/waits/err" || \
            echo "FAIL waits/$wn: gen.py: $(tail -3 "$B/waits/err")"
    done
    for wn in vdp1 vdp2 scudma scudsp smpc cd sound onchip bios startup; do
        [ -e "$B/waits/wait_$wn.s" ] || echo "FAIL waits/$wn: the wait program $wn was not made"
    done
    # step 18: the accuracy measuring programs (plans/18-accuracy.md), one
    # disc each: interpreted and recompiled the same, every measurement
    # within what real hardware gives (acctest)
    local an
    mkdir -p "$B/accuracy"
    rm -f "$B"/accuracy/*.s
    for an in $(python3 -I tests/accuracy/gen.py --list); do
        python3 -I tests/accuracy/gen.py "$an" "$B/accuracy/$an.s" 2>"$B/accuracy/err" || \
            echo "FAIL accuracy/$an: gen.py: $(tail -3 "$B/accuracy/err")"
    done
    for an in sh2 memory vdp1 video; do
        [ -e "$B/accuracy/$an.s" ] || echo "FAIL accuracy/$an: the measuring program $an was not made"
    done
    "$CC" $CFLAGS tests/harness/acctest.c $B/obj/hle_bios.o $B/obj/hle_bup.o $DISCL $SAT $B/obj/sh2.o $L -lz -o "$B/acctest" 2>>"$WARN" || \
        echo "FAIL accuracy/build: acctest does not build"
    for f in tests/disc/*.s tests/cd/*.s "$B"/stress/*.s "$B"/waits/*.s "$B"/accuracy/*.s; do
        [ -e "$f" ] || continue
        name=$(basename "$(dirname "$f")")_$(basename "$f" .s)
        dd=$B/disc/$name
        mkdir -p "$dd"
        if ! "$B/sh2asm" "$f" -o "$dd/prog.bin" 2>"$dd/err"; then
            echo "FAIL rc-disc/$name: does not assemble: $(cat "$dd/err")"; continue
        fi
        if ! args=$("$B/sh2test" --disc-args "$f" "$dd/prog.bin" 2>"$dd/err") || \
           ! "$B/mkdisc" -o "$dd/disc.iso" --cue "$dd/disc.cue" $args 2>"$dd/err"; then
            echo "FAIL rc-disc/$name: cannot make its disc: $(cat "$dd/err")"; continue
        fi
        if ! ent=$("$B/satdisc" extract "$dd/disc.iso" -o "$dd/first.bin" 2>"$dd/err"); then
            echo "FAIL rc-disc/$name: satdisc: $(cat "$dd/err")"; continue
        fi
        local p
        for p in 1 2; do
            local extra=""
            [ $p = 2 ] && extra="-E $dd/log1.txt"
            if ! "$B/sh2recomp" -i "$dd/first.bin" $ent $extra -o "$dd/pass$p.c" 2>"$dd/recomp$p.log"; then
                echo "FAIL rc-disc$p/$name: sh2recomp failed: $(cat "$dd/recomp$p.log")"; break
            fi
            if ! "$CC" $CFLAGS -I runtime/recomp "$dd/pass$p.c" $DT "$B/obj/rc_runtime.o" \
                 "$B/obj/testprog.o" "$B/obj/sh2.o" $L -o "$dd/pass$p" 2>>"$WARN"; then
                echo "FAIL rc-disc$p/$name: generated C does not link with the disc harness"; break
            fi
            img=$dd/disc.iso
            case $f in tests/cd/*) img=$dd/disc.cue ;; esac
            if [ $p = 1 ]; then
                run "$dd/pass1" --pass 1 --log "$dd/log1.txt" "$f" "$img" "$dd/disc.cue"
                [ -e "$dd/log1.txt" ] || { echo "FAIL rc-disc1/$name: no log for the second pass"; break; }
            else
                run "$dd/pass2" --pass 2 "$f" "$img" "$dd/disc.cue" | tee "$dd/pass2.txt"
            fi
        done
        # step 18: the measurements against the hardware ranges
        case $f in "$B"/accuracy/*)
            sn=$(basename "$f" .s)
            "$B/acctest" "$f" "$dd/disc.iso" >"$dd/acc.txt" 2>&1
            v=$(sed -n 's/^TOTAL \([0-9]*\) OK, \([0-9]*\) OFF$/\1 \2/p' "$dd/acc.txt")
            if [ -n "$v" ] && [ "${v#* }" = 0 ] && [ "${v% *}" -gt 0 ] && ! grep -q '^NOTE\|^MISS' "$dd/acc.txt"; then
                echo "PASS accuracy/$sn: all ${v% *} measurements within what real hardware gives"
            else
                echo "FAIL accuracy/$sn: $(grep '^OFF\|^MISS\|^NOTE\|^FAIL' "$dd/acc.txt" | head -3 | tr '\n' ' ')(${v:-no total})"
            fi ;;
        esac
        # step 15: the stress programs' last picture against its reference
        case $f in "$B"/stress/*)
            sn=$(basename "$f" .s)
            if [ "$SDL_OK" = 1 ]; then
                if "$B/satview" --headless --mute --frames 20 --screenshot "$dd/pic.png" --prefs "$dd/prefs" \
                       "$dd/disc.iso" >"$dd/err" 2>&1; then
                    run "$B/pngcmp" "stress/$sn" "$dd/pic.png" "tests/stress/ref/$sn.png"
                else
                    echo "FAIL stress/$sn: satview failed: $(cat "$dd/err")"
                fi
            fi
            # step 15: two CPUs in one function must not re-check its code at
            # every switch, and interpreted cycles are counted for "INT %"
            case $sn in
                twocpu)
                    v=$(sed -n 's/^PASS rc-disc2.* \([0-9]*\) re-hashes.*/\1/p' "$dd/pass2.txt")
                    if [ -n "$v" ] && [ "$v" -lt 2000 ]; then echo "PASS stress/rechecks: two CPUs share code with $v code checks"
                    else echo "FAIL stress/rechecks: '$v' code checks with both CPUs in one function (want under 2000)"; fi ;;
                latecode)
                    v=$(sed -n 's/^PASS rc-disc2.* \([0-9]*\) cycles interpreted.*/\1/p' "$dd/pass2.txt")
                    if [ -n "$v" ] && [ "$v" -gt 100000 ]; then echo "PASS stress/int-counted: $v interpreted cycles counted"
                    else echo "FAIL stress/int-counted: '$v' interpreted cycles counted in code loaded late"; fi ;;
                sprites)
                    if [ "$SDL_OK" = 1 ] && "$B/satview" --headless --mute --frames 20 --profile --prefs "$dd/prefs2" \
                           "$dd/disc.iso" >"$dd/prof.txt" 2>&1 && python3 -I - "$dd/prof.txt" <<'PY'
import re, sys
t = open(sys.argv[1]).read()
p = {m.group(1): float(m.group(2)) for m in re.finditer(r"^PROFILE (\S+)\s+([\d.]+) s\s+[\d.]+%", t, re.M)}
total, parts = map(float, re.search(r"^PROFILE total\s+([\d.]+) s, parts add up to\s+([\d.]+) s", t, re.M).groups())
assert len(p) == 13 and abs(sum(p.values()) - total) < 0.02 * total + 0.01 and abs(parts - total) < 0.02 * total + 0.01
assert p["vdp1"] > 0 and p["vdp2"] > 0 and p["master-interpreted"] > 0 and p["master-recompiled"] == 0
PY
                    then echo "PASS stress/profile: --profile's 13 parts add up to the run"
                    else echo "FAIL stress/profile: $(cat "$dd/prof.txt" 2>/dev/null | head -20)"; fi ;;
            esac ;;
        esac
    done
    # SYS_CHGSYSCK (plans/05): at the faster clock a 352-dot program makes
    # 1/60 s of sound a frame (6% more without the change), and the time
    # before the change is not played again (8% more)
    # (the program of disc/clock, going on instead of stopping at its end)
    s=$B/disc/clock_sound
    mkdir -p "$s"
    sed 's/^        sleep$/stay:   bra     stay\
        nop/' tests/disc/clock.s >"$s/clock.s"
    if [ "$SDL_OK" = 1 ] && "$B/sh2asm" "$s/clock.s" -o "$s/prog.bin" 2>"$s/err" && \
       args=$("$B/sh2test" --disc-args "$s/clock.s" "$s/prog.bin" 2>"$s/err") && \
       "$B/mkdisc" -o "$s/disc.iso" $args 2>"$s/err" && \
       "$B/satview" --headless --mute --frames 120 --prefs "$s/prefs" --wav "$s/clock.wav" "$s/disc.iso" >"$s/err" 2>&1; then
        n=$(( ($(stat -f %z "$s/clock.wav") - 44) / 4 ))
        if [ "$n" -gt 87500 ] && [ "$n" -lt 89500 ]; then echo "PASS disc/clock-sound: 120 frames across a clock change make $n sound samples"
        else echo "FAIL disc/clock-sound: 120 frames across a clock change make $n sound samples (want about 88400)"; fi
    else echo "FAIL disc/clock-sound: $(head -3 "$s/err" 2>/dev/null)"; fi
    if [ -e "$B/disc/disc_boot/pass2" ]; then
        run "$B/disc/disc_boot/pass2" --selftest tests/disc/boot.s "$B/disc/disc_boot/disc.iso" "$B/disc/disc_boot/disc.cue"
    else
        echo "FAIL harness/disc-selftest: tests/disc/boot.s did not build"
    fi

    run "$B/rc/sh2_add" --selftest tests/sh2/add.s
    if [ -e "$B/rc/saturn_memmap.sat" ]; then
        run "$B/rc/saturn_memmap.sat" --selftest tests/saturn/memmap.s
    else
        echo "FAIL harness/saturn-selftest: tests/saturn/memmap.s missing"
    fi
    if [ -e "$B/rc/twocpu_mailbox.dual" ]; then
        run "$B/rc/twocpu_mailbox.dual" --selftest tests/twocpu/mailbox.s
    else
        echo "FAIL harness/dual-selftest: tests/twocpu/mailbox.s missing"
    fi

    # ---- warnings anywhere, generated code included ----
    if [ -s "$WARN" ]; then
        echo "FAIL build: compiler warnings ($(grep -c 'warning:' "$WARN") in $WARN)"
    else
        echo "PASS build: no compiler warnings, generated code included"
    fi
}

run_checks 2>&1 | tee "$B/check.log"
pass=$(grep -c '^PASS' "$B/check.log")
fail=$(grep -c '^FAIL' "$B/check.log")
echo "TOTAL: $pass PASS, $fail FAIL"
[ "$fail" = 0 ]
