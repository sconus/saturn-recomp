#!/usr/bin/env bash
# Makes the launcher app, "Saturn Recomp.app". See plans/13-gui.md.
#
#   scripts/mklauncher.sh [--out DIR]
#
# The bundle (DIR defaults to build/launcher-app; build/launcher is check.sh's
# launcher program):
#   Contents/MacOS/Saturn Recomp     the launcher
#   Contents/Resources/art/          the room and its sprites (launcher/art)
#   Contents/Resources/kit/          what scripts/mkapp.sh needs to build a
#                                    game: the runtime, the recompiler, the
#                                    tools' sources, app/ and the script
#   Contents/Resources/AppIcon.icns  the icon, Serge's logo (tools/art/logo_icon.m)
#   Contents/Frameworks/libSDL3.0.dylib
# signed ad hoc. The kit has SDL3 too (kit/sdl3), so building games needs
# only Apple's Command Line Tools on the Mac it runs on (the launcher says so
# if they are missing).
# Prints "APP path" on success.
set -u
cd "$(dirname "$0")/.."
ROOT=$(pwd)
OUT=$ROOT/build/launcher-app
while [ $# -gt 0 ]; do
    case $1 in
        --out) OUT=$2; shift 2 ;;
        *) echo "usage: scripts/mklauncher.sh [--out DIR]" >&2; exit 2 ;;
    esac
done
CC=${CC:-cc}
CFLAGS="-std=c11 -O2 -Wall -Wextra -mmacosx-version-min=15.0"
NAME="Saturn Recomp"
fail() { echo "mklauncher: $*" >&2; exit 1; }

sdl=""
for sdl in ${SDL3_PREFIX:-} /opt/homebrew /usr/local; do
    [ -e "$sdl/include/SDL3/SDL.h" ] && break
    sdl=""
done
[ -n "$sdl" ] || fail "SDL3 not found in /opt/homebrew or /usr/local (brew install sdl3, or set SDL3_PREFIX)"

W=$OUT/work
mkdir -p "$W"
"$CC" $CFLAGS -I"$sdl/include" launcher/launcher.c launcher/library.c launcher/build.c \
    runtime/frontend/pads.c runtime/frontend/padmap.c runtime/frontend/font.c runtime/util/png.c \
    runtime/disc/disc.c runtime/disc/cdsector.c runtime/disc/ip.c -lz -lm \
    -L"$sdl/lib" -lSDL3 -Wl,-rpath,"$sdl/lib" -o "$W/launcher" || fail "cannot build the launcher"

APP=$OUT/$NAME.app
C=$APP/Contents
rm -rf "$APP"
mkdir -p "$C/MacOS" "$C/Resources/art" "$C/Resources/kit/scripts" "$C/Frameworks"
cp "$W/launcher" "$C/MacOS/$NAME"
cp launcher/art/*.png "$C/Resources/art/" || fail "cannot copy the art"
# the kit: sources only (no build output, no tests)
for d in runtime recomp app tools; do
    mkdir -p "$C/Resources/kit/$d"
    (cd "$d" && find . -type f \( -name '*.c' -o -name '*.h' -o -name '*.m' \) -print0 | \
        while IFS= read -r -d '' f; do mkdir -p "$C/Resources/kit/$d/$(dirname "$f")"; cp "$f" "$C/Resources/kit/$d/$f"; done) \
        || fail "cannot copy $d into the kit"
done
cp scripts/mkapp.sh "$C/Resources/kit/scripts/" && chmod +x "$C/Resources/kit/scripts/mkapp.sh" || fail "cannot copy mkapp.sh"
cp LICENSE "$C/Resources/kit/" 2>/dev/null
cp launcher/AppIcon.icns "$C/Resources/" || fail "cannot copy the icon"
cat > "$C/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key>                <string>$NAME</string>
    <key>CFBundleDisplayName</key>         <string>$NAME</string>
    <key>CFBundleExecutable</key>          <string>$NAME</string>
    <key>CFBundleIdentifier</key>          <string>org.saturn-recomp.launcher</string>
    <key>CFBundlePackageType</key>         <string>APPL</string>
    <key>CFBundleVersion</key>             <string>14</string>
    <key>CFBundleShortVersionString</key>  <string>0.2</string>
    <key>CFBundleIconFile</key>            <string>AppIcon</string>
    <key>CFBundleInfoDictionaryVersion</key> <string>6.0</string>
    <key>LSMinimumSystemVersion</key>      <string>15.0</string>
    <key>LSApplicationCategoryType</key>   <string>public.app-category.games</string>
    <key>NSHighResolutionCapable</key>     <true/>
    <key>NSHumanReadableCopyright</key>    <string>For educational purposes. MIT License.</string>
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
cp -L "$sdl/lib/libSDL3.0.dylib" "$C/Frameworks/libSDL3.0.dylib" || fail "cannot copy SDL3"
chmod u+w "$C/Frameworks/libSDL3.0.dylib"
install_name_tool -id @rpath/libSDL3.0.dylib "$C/Frameworks/libSDL3.0.dylib" 2>/dev/null || fail "install_name_tool on SDL3"
old=$(otool -L "$C/MacOS/$NAME" | awk '/libSDL3/ {print $1}')
install_name_tool -change "$old" @rpath/libSDL3.0.dylib -delete_rpath "$sdl/lib" \
    -add_rpath @executable_path/../Frameworks "$C/MacOS/$NAME" 2>/dev/null || fail "install_name_tool on the launcher"
K=$C/Resources/kit/sdl3
mkdir -p "$K/include" "$K/lib"
cp -RL "$sdl/include/SDL3" "$K/include/" || fail "cannot copy SDL3's headers"
codesign --force -s - "$C/Frameworks/libSDL3.0.dylib" 2>"$W/sign.log" || fail "codesign SDL3: $(cat "$W/sign.log")"
cp "$C/Frameworks/libSDL3.0.dylib" "$K/lib/" && ln -s libSDL3.0.dylib "$K/lib/libSDL3.dylib" || fail "cannot copy SDL3 into the kit"
lic=""
for lic in "$sdl/opt/sdl3/LICENSE.txt" "$sdl/share/licenses/SDL3/LICENSE.txt"; do [ -s "$lic" ] && break; lic=""; done
[ -n "$lic" ] || fail "SDL3's licence was not found (it must go with the library)"
cp "$lic" "$K/LICENSE.txt" || fail "cannot copy SDL3's licence"
codesign --force --deep -s - "$APP" 2>"$W/sign.log" || fail "codesign: $(cat "$W/sign.log")"
echo "APP $APP"
