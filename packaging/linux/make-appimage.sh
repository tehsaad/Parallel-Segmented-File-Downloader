#!/usr/bin/env bash
# Builds ONE file that runs on any recent 64-bit Linux, with nothing to install:
#   Parallel_Segmented_File_Downloader-1.0-x86_64.AppImage
# It carries its own Qt 6, libcurl, OpenSSL and SQLite inside.
#
# Run from the project folder:   bash packaging/linux/make-appimage.sh
# Needs (only on the machine that BUILDS it):
#   sudo apt install build-essential cmake libcurl4-openssl-dev libsqlite3-dev qt6-base-dev
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$ROOT/build-appimage"
TOOLS="$OUT/tools"
mkdir -p "$TOOLS"

# 1. Build the app in Release mode and "install" it into a folder (AppDir)
#    instead of into the system.
cmake -S "$ROOT" -B "$OUT/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build "$OUT/build" -j
rm -rf "$OUT/AppDir"
DESTDIR="$OUT/AppDir" cmake --install "$OUT/build"

# 2. Get linuxdeploy and its Qt plugin (free tools that copy every library
#    the program needs into the AppDir). Downloaded once.
BASE=https://github.com/linuxdeploy
for t in linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage \
         linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage; do
    f="$TOOLS/$(basename "$t")"
    [ -x "$f" ] || { curl -fL -o "$f" "$BASE/$t"; chmod +x "$f"; }
done

# 3. Copy the libraries in and pack the AppDir into one .AppImage file.
export PATH="$TOOLS:$PATH"
export QMAKE="${QMAKE:-$(command -v qmake6 || echo /usr/lib/qt6/bin/qmake6)}"
export ARCH=x86_64 LINUXDEPLOY_OUTPUT_VERSION=1.0
export APPIMAGE_EXTRACT_AND_RUN=1   # works even without FUSE
cd "$OUT"
APPS="$OUT/AppDir/usr/share"
linuxdeploy-x86_64.AppImage --appdir AppDir \
    -d "$APPS/applications/parallel-segmented-downloader.desktop" \
    -i "$APPS/icons/hicolor/256x256/apps/parallel-segmented-downloader.png" \
    --plugin qt --output appimage

echo
echo "Done: $OUT/Parallel_Segmented_File_Downloader-1.0-x86_64.AppImage"
