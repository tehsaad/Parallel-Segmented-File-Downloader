#!/usr/bin/env bash
# Builds ONE file that runs on any recent 64-bit Linux, with nothing to install:
#   build-linux/Parallel_Segmented_File_Downloader-<version>-x86_64.AppImage
# It carries its own Qt 6, libcurl, OpenSSL and SQLite inside.
#
#   bash packaging/linux/make-appimage.sh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$ROOT/build-linux"
VERSION="$(sed -n 's/^ *VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt" | head -1)"

bash "$ROOT/packaging/linux/make-appdir.sh"

export PATH="$OUT/tools:$PATH" APPIMAGE_EXTRACT_AND_RUN=1 NO_STRIP=1
export QMAKE="${QMAKE:-$(command -v qmake6 || command -v qmake || echo /usr/lib/qt6/bin/qmake6)}"
export ARCH=x86_64 LINUXDEPLOY_OUTPUT_VERSION="$VERSION"
cd "$OUT"
rm -f Parallel_Segmented_File_Downloader-*.AppImage
linuxdeploy-x86_64.AppImage --appdir AppDir --output appimage
ls -la "$OUT"/Parallel_Segmented_File_Downloader-*-x86_64.AppImage
