#!/usr/bin/env bash
# Builds a .deb that installs on Ubuntu 22.04 and newer, Debian 12 and newer,
# Linux Mint, Pop!_OS ...:
#   build-linux/fetchly_<version>_amd64.deb
#
#   bash packaging/linux/make-deb.sh
#
# Why it works everywhere: Qt, libcurl, OpenSSL and SQLite are INSIDE the
# package (in /opt/fetchly), so it does not ask apt for
# Qt packages, whose names differ between Ubuntu versions (libqt6gui6 /
# libqt6gui6t64 ...). It only needs basic libraries every desktop has; for each
# one both the old and the new ("t64") package name is accepted.
#
# Install:  sudo apt install ./fetchly_1.2_amd64.deb
# Remove:   sudo apt remove fetchly
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$ROOT/build-linux"
VERSION="$(sed -n 's/^ *VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt" | head -1)"
PKG=fetchly
DEST=/opt/$PKG

[ "${SKIP_APPDIR:-0}" = 1 ] || bash "$ROOT/packaging/linux/make-appdir.sh"

STAGE="$OUT/deb"
rm -rf "$STAGE"
mkdir -p "$STAGE$DEST" "$STAGE/usr/bin" "$STAGE/usr/share/applications" \
         "$STAGE/usr/share/icons/hicolor/256x256/apps" "$STAGE/DEBIAN"
cp -a "$OUT/AppDir/usr/." "$STAGE$DEST/"

# Short commands in the PATH.
ln -s "$DEST/bin/fetchly" "$STAGE/usr/bin/fetchly"
ln -s "$DEST/bin/fetchly-cli" "$STAGE/usr/bin/fetchly-cli"

# Licence, as every package has it.
mkdir -p "$STAGE/usr/share/doc/$PKG"
cp "$ROOT/LICENSE" "$ROOT/NOTICE" "$STAGE/usr/share/doc/$PKG/"

# Menu entry and icon where the desktop looks for them.
sed "s|^Exec=.*|Exec=$DEST/bin/fetchly %U|" \
    "$OUT/AppDir/usr/share/applications/$PKG.desktop" > "$STAGE/usr/share/applications/$PKG.desktop"
cp "$OUT/AppDir/usr/share/icons/hicolor/256x256/apps/$PKG.png" "$STAGE/usr/share/icons/hicolor/256x256/apps/"

# Description for software centres, and the manual pages.
mkdir -p "$STAGE/usr/share/metainfo" "$STAGE/usr/share/man/man1"
cp "$ROOT/packaging/linux/io.github.tehsaad.fetchly.metainfo.xml" "$STAGE/usr/share/metainfo/"
for m in fetchly fetchly-cli fetchly-native-host; do
    gzip -9n < "$ROOT/packaging/linux/$m.1" > "$STAGE/usr/share/man/man1/$m.1.gz"
done

# Which system packages the libraries that are NOT inside come from, with the
# lowest versions that work (Debian's own tool; our bundled lib/ is private).
work=$(mktemp -d)
mkdir -p "$work/debian"
printf 'Source: %s\n\nPackage: %s\nArchitecture: amd64\n' "$PKG" "$PKG" > "$work/debian/control"
mapfile -t elfs < <(find "$STAGE$DEST" -type f \( -perm -u+x -o -name '*.so*' \) -exec sh -c 'file -b "$1" | grep -q ELF' _ {} \; -print)
depends=$(cd "$work" && dpkg-shlibdeps -O --ignore-missing-info --warnings=0 -l"$STAGE$DEST/lib" "${elfs[@]}" \
          | sed -n 's/^shlibs:Depends=//p')
rm -rf "$work"
[ -n "$depends" ] || { echo "could not work out the dependencies"; exit 1; }
# Ubuntu 24.04 renamed some packages ("t64"); accept the old name as well.
depends=$(echo "$depends" | tr ',' '\n' | sed 's/^ *//' | while read -r d; do
              name=${d%% *}; rest=${d#"$name"}
              case "$name" in *t64) echo "$d | ${name%t64}$rest" ;; *) echo "$d" ;; esac
          done | paste -sd, - | sed 's/,/, /g')
echo "Depends: $depends"

size=$(du -sk "$STAGE" --exclude=DEBIAN | cut -f1)
cat > "$STAGE/DEBIAN/control" <<CONTROL
Package: $PKG
Version: $VERSION
Section: net
Priority: optional
Architecture: amd64
Installed-Size: $size
Depends: $depends
Recommends: ffmpeg
Conflicts: parallel-segmented-downloader
Replaces: parallel-segmented-downloader
Maintainer: TehSaad <tehsaad13453310@gmail.com>
Homepage: https://github.com/tehsaad/Fetchly
Description: Download manager with parallel parts, pause and resume
 Fetchly splits a file into parts, downloads them over several
 connections at once and joins them. Downloads can be paused,
 resumed after a crash, retried automatically, limited in speed and
 scheduled. It also downloads HLS and DASH videos and works with a browser
 extension for Chrome, Edge, Brave, Vivaldi and Firefox.
CONTROL
cat > "$STAGE/DEBIAN/postinst" <<'POSTINST'
#!/bin/sh
set -e
command -v update-desktop-database >/dev/null && update-desktop-database -q /usr/share/applications || true
command -v gtk-update-icon-cache >/dev/null && gtk-update-icon-cache -q -t /usr/share/icons/hicolor || true
exit 0
POSTINST
cp "$STAGE/DEBIAN/postinst" "$STAGE/DEBIAN/postrm"
chmod 755 "$STAGE/DEBIAN/postinst" "$STAGE/DEBIAN/postrm"

rm -f "$OUT"/${PKG}_*_amd64.deb
dpkg-deb --root-owner-group -Zxz --build "$STAGE" "$OUT/${PKG}_${VERSION}_amd64.deb"
ls -la "$OUT/${PKG}_${VERSION}_amd64.deb"
