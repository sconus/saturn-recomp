#!/usr/bin/env bash
# Makes a double-clickable Mac app from a disc image. See plans/11-macos-app.md.
#
#   scripts/mkapp.sh [--frames N] [--keys LIST] [--out DIR] [--cover F.png] DISC NAME
#
# DISC is a .cue, .iso or .bin; NAME the app's name (letters, digits,
# spaces, - _ .). The disc's first-read file is recompiled to C in two
# passes: pass 1 runs headless for N frames (default 600, with the scripted
# keys of --keys if given) and logs what it had to interpret; pass 2 is
# recompiled with that log. The result is DIR/NAME.app (DIR defaults to
# build/app) with the disc, the icon and SDL3 inside, signed ad hoc.
# Prints "APP path" on success. --cover writes the picture at the end of
# pass 1's run (the game's title screen, for the launcher's shelf).
# Prints "STEP n/6 WHAT" as it goes (the launcher shows them; plans/13-gui.md).
set -u
cd "$(dirname "$0")/.."
ROOT=$(pwd)
FRAMES=600
KEYS=""
OUT=$ROOT/build/app
COVER=""
while [ $# -gt 0 ]; do
    case $1 in
        --frames) FRAMES=$2; shift 2 ;;
        --keys)   KEYS=$2; shift 2 ;;
        --out)    OUT=$2; shift 2 ;;
        --cover)  COVER=$2; shift 2 ;;
        -*)       echo "mkapp: unknown option $1" >&2; exit 2 ;;
        *)        break ;;
    esac
done
[ $# = 2 ] || { echo "usage: scripts/mkapp.sh [--frames N] [--keys LIST] [--out DIR] [--cover F.png] DISC NAME" >&2; exit 2; }
DISC=$1
NAME=$2
case $NAME in
    ""|*[!A-Za-z0-9\ ._-]*) echo "mkapp: the name may only have letters, digits, spaces and - _ ." >&2; exit 2 ;;
esac
[ -f "$DISC" ] || { echo "mkapp: no disc $DISC" >&2; exit 1; }
CC=${CC:-cc}
CFLAGS="-std=c11 -O2 -Wall -Wextra -mmacosx-version-min=15.0"
fail() { echo "mkapp: $*" >&2; exit 1; }

sdl=""
for sdl in ${SDL3_PREFIX:-} "$ROOT/sdl3" /opt/homebrew /usr/local; do
    [ -e "$sdl/include/SDL3/SDL.h" ] && break
    sdl=""
done
[ -n "$sdl" ] || fail "SDL3 not found in /opt/homebrew or /usr/local (brew install sdl3, or set SDL3_PREFIX)"

# ---- the runtime and the tools, once per output folder ----
echo "STEP 1/6 COMPILING THE RUNTIME"
O=$OUT/obj
mkdir -p "$O"
# another kit (a newer launcher): its files may carry older dates than what
# was compiled here before, so dates alone do not tell; start afresh
kit=$(find runtime app -type f \( -name '*.c' -o -name '*.h' -o -name '*.m' \) | LC_ALL=C sort | tr '\n' '\0' | xargs -0 cksum | cksum)
if [ "$(cat "$O/kit.sum" 2>/dev/null)" != "$kit" ]; then
    rm -f "$O"/*.o
    echo "$kit" >"$O/kit.sum"
fi
# the launcher's own SDL3 is used from a clean copy: a download's
# quarantine mark on the library could stop the game from loading it
if [ "$sdl" = "$ROOT/sdl3" ]; then
    rm -rf "$O/sdl3"
    ditto --noextattr --noqtn "$sdl" "$O/sdl3" || fail "cannot copy the kit's SDL3"
    sdl=$O/sdl3
fi
SDLLIB=$sdl/lib/libSDL3.0.dylib
objs=()
for src in runtime/sh2/*.c runtime/recomp/*.c runtime/saturn/*.c runtime/m68k/*.c runtime/disc/*.c \
           runtime/hle/*.c runtime/util/*.c runtime/frontend/frontend.c runtime/frontend/padmap.c \
           runtime/frontend/settings.c runtime/frontend/pads.c runtime/frontend/pause.c runtime/frontend/overlay.c runtime/frontend/video.c \
           runtime/frontend/font.c runtime/frontend/rewind.c runtime/frontend/menu_mac.m runtime/frontend/record_mac.m; do
    obj=$O/$(echo "$src" | tr '/' '_').o
    if [ ! -e "$obj" ] || [ "$src" -nt "$obj" ] || [ -n "$(find runtime -name '*.h' -newer "$obj" | head -1)" ]; then
        case $src in
            *.m) "$CC" -O2 -Wall -Wextra -fobjc-arc -mmacosx-version-min=15.0 -I"$sdl/include" -c "$src" -o "$obj" || fail "cannot compile $src" ;;
            *)   "$CC" $CFLAGS -I"$sdl/include" -c "$src" -o "$obj" || fail "cannot compile $src" ;;
        esac
    fi
    objs+=("$obj")
done
"$CC" $CFLAGS recomp/sh2recomp.c runtime/sh2/sh2_isa.c -o "$O/sh2recomp" || fail "cannot build sh2recomp"
"$CC" $CFLAGS tools/satdisc/satdisc.c runtime/disc/disc.c runtime/disc/cdsector.c runtime/disc/ip.c -o "$O/satdisc" || fail "cannot build satdisc"
"$CC" $CFLAGS tools/mkicon/mkicon.c runtime/util/png.c -lz -o "$O/mkicon" || fail "cannot build mkicon"

# ---- recompile in two passes ----
echo "STEP 2/6 READING THE DISC"
W=$OUT/work/$NAME
rm -rf "$W"
mkdir -p "$W"
ent=$("$O/satdisc" extract "$DISC" -o "$W/first.bin" 2>"$W/err") || fail "satdisc: $(cat "$W/err")"
link() {   # link C file $1 into program $2
    "$CC" $CFLAGS -I runtime/recomp -DAPP_NAME="\"$NAME\"" app/satapp.c "$1" "${objs[@]}" -lz \
        -L"$sdl/lib" -lSDL3 -framework Cocoa -framework AVFoundation -framework CoreMedia -framework CoreVideo \
        -Wl,-rpath,"$sdl/lib" -o "$2"
}
echo "STEP 3/6 RECOMPILING, PASS 1"
"$O/sh2recomp" -i "$W/first.bin" $ent -o "$W/pass1.c" 2>"$W/recomp1.log" || fail "sh2recomp pass 1: $(cat "$W/recomp1.log")"
link "$W/pass1.c" "$W/pass1" || fail "pass 1 does not link"
echo "STEP 4/6 RUNNING IT ONCE"
"$W/pass1" --headless --mute --frames "$FRAMES" ${KEYS:+--keys "$KEYS"} --prefs "$W/prefs" --log "$W/log1.txt" \
    ${COVER:+--screenshot "$COVER"} "$DISC" \
    >"$W/run1.log" 2>&1 || fail "pass 1 run failed: $(cat "$W/run1.log")"
echo "STEP 5/6 RECOMPILING, PASS 2"
"$O/sh2recomp" -i "$W/first.bin" $ent -E "$W/log1.txt" -o "$W/pass2.c" 2>"$W/recomp2.log" || fail "sh2recomp pass 2: $(cat "$W/recomp2.log")"
link "$W/pass2.c" "$W/pass2" || fail "pass 2 does not link"

# ---- the bundle ----
echo "STEP 6/6 MAKING THE APP"
APP=$OUT/$NAME.app
C=$APP/Contents
rm -rf "$APP"
mkdir -p "$C/MacOS" "$C/Resources/disc" "$C/Frameworks"
cp "$W/pass2" "$C/MacOS/$NAME"
# the disc: a .cue and every file it names, or the image itself
case $DISC in
    *.cue|*.CUE)
        cp "$DISC" "$C/Resources/disc/" || fail "cannot copy $DISC"
        ddir=$(dirname "$DISC")
        while IFS= read -r f; do
            [ -n "$f" ] || continue
            cp "$ddir/$f" "$C/Resources/disc/" || fail "cannot copy $ddir/$f (named in $DISC)"
        done < <(sed -n 's/^[[:space:]]*FILE[[:space:]]*"\([^"]*\)".*/\1/p' "$DISC" | tr -d '\r')
        ;;
    *) cp "$DISC" "$C/Resources/disc/" || fail "cannot copy $DISC" ;;
esac
rm -rf "$W/AppIcon.iconset"
"$O/mkicon" "$W/AppIcon.iconset" && iconutil -c icns "$W/AppIcon.iconset" -o "$C/Resources/AppIcon.icns" || fail "cannot make the icon"
id=$(echo "$NAME" | tr 'A-Z' 'a-z' | tr -c 'a-z0-9\n' '-')
cat > "$C/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key>                <string>$NAME</string>
    <key>CFBundleDisplayName</key>         <string>$NAME</string>
    <key>CFBundleExecutable</key>          <string>$NAME</string>
    <key>CFBundleIdentifier</key>          <string>org.saturn-recomp.$id</string>
    <key>CFBundlePackageType</key>         <string>APPL</string>
    <key>CFBundleVersion</key>             <string>1</string>
    <key>CFBundleShortVersionString</key>  <string>1.0</string>
    <key>CFBundleIconFile</key>            <string>AppIcon</string>
    <key>CFBundleInfoDictionaryVersion</key> <string>6.0</string>
    <key>LSMinimumSystemVersion</key>      <string>15.0</string>
    <key>LSApplicationCategoryType</key>   <string>public.app-category.games</string>
    <key>NSHighResolutionCapable</key>     <true/>
    <key>CFBundleDocumentTypes</key>
    <array>
        <dict>
            <key>CFBundleTypeName</key>        <string>Saturn disc image</string>
            <key>CFBundleTypeRole</key>        <string>Viewer</string>
            <key>LSHandlerRank</key>           <string>Alternate</string>
            <key>CFBundleTypeExtensions</key>
            <array><string>cue</string><string>iso</string><string>bin</string></array>
        </dict>
    </array>
</dict>
</plist>
EOF
# SDL3 inside the bundle, found through @rpath
cp -L "$SDLLIB" "$C/Frameworks/libSDL3.0.dylib" || fail "cannot copy $SDLLIB"
chmod u+w "$C/Frameworks/libSDL3.0.dylib"
install_name_tool -id @rpath/libSDL3.0.dylib "$C/Frameworks/libSDL3.0.dylib" 2>/dev/null || fail "install_name_tool on SDL3"
old=$(otool -L "$C/MacOS/$NAME" | awk '/libSDL3/ {print $1}')
install_name_tool -change "$old" @rpath/libSDL3.0.dylib -delete_rpath "$sdl/lib" \
    -add_rpath @executable_path/../Frameworks "$C/MacOS/$NAME" 2>/dev/null || fail "install_name_tool on the program"
codesign --force --deep -s - "$APP" 2>"$W/sign.log" || fail "codesign: $(cat "$W/sign.log")"
echo "APP $APP"
