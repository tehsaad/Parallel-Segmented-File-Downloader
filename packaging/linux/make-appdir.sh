#!/usr/bin/env bash
# Step 1 of the Linux packages (used by make-appimage.sh and make-deb.sh).
# Builds the app and copies Qt, libcurl, OpenSSL and SQLite next to it, into
#   build-linux/AppDir/usr/{bin,lib,plugins,share}
# so the program runs without any Qt installed on the user's PC.
#
# Needs (only on the machine that BUILDS it):
#   sudo apt install build-essential cmake libcurl4-openssl-dev libsqlite3-dev qt6-base-dev
#   (or a Qt from the Qt installer: set QMAKE=/path/to/Qt/6.x/gcc_64/bin/qmake)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$ROOT/build-linux"
TOOLS="$OUT/tools"
mkdir -p "$TOOLS"

# 1. Build in Release mode and "install" into a folder instead of the system.
cmake -S "$ROOT" -B "$OUT/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
      ${CMAKE_PREFIX_PATH:+-DCMAKE_PREFIX_PATH="$CMAKE_PREFIX_PATH"}
cmake --build "$OUT/build" -j"$(nproc)"
rm -rf "$OUT/AppDir"
DESTDIR="$OUT/AppDir" cmake --install "$OUT/build"

# 2. linuxdeploy and its Qt plugin: free tools that copy every library the
#    program needs into the AppDir. Downloaded once.
BASE=https://github.com/linuxdeploy
for t in linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage \
         linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage; do
    f="$TOOLS/$(basename "$t")"
    [ -x "$f" ] || { curl -fsSL --retry 3 -o "$f" "$BASE/$t"; chmod +x "$f"; }
done

# 3. Copy the libraries in.
export PATH="$TOOLS:$PATH"
export QMAKE="${QMAKE:-$(command -v qmake6 || command -v qmake || echo /usr/lib/qt6/bin/qmake6)}"
export APPIMAGE_EXTRACT_AND_RUN=1                       # works without FUSE
export EXTRA_PLATFORM_PLUGINS="libqoffscreen.so"        # for running without a screen (tests, CI)
export NO_STRIP=1                                        # some distros' strip breaks newer libraries
APPS="$OUT/AppDir/usr/share"
linuxdeploy-x86_64.AppImage --appdir "$OUT/AppDir" \
    -e "$OUT/AppDir/usr/bin/PersonalDownloadManagerGUI" \
    -e "$OUT/AppDir/usr/bin/psfd-native-host" \
    -e "$OUT/AppDir/usr/bin/PersonalDownloadManager" \
    -d "$APPS/applications/parallel-segmented-downloader.desktop" \
    -i "$APPS/icons/hicolor/256x256/apps/parallel-segmented-downloader.png" \
    --plugin qt

# Nothing may still point at a library that is not there.
missing=$(for f in "$OUT"/AppDir/usr/bin/* "$OUT"/AppDir/usr/lib/*.so* ; do
              [ -f "$f" ] && ldd "$f" 2>/dev/null | grep 'not found' || true; done | sort -u)
if [ -n "$missing" ]; then echo "Missing libraries:"; echo "$missing"; exit 1; fi
echo "AppDir ready: $OUT/AppDir"
