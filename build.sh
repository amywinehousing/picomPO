#!/bin/sh
set -eu
cd "$(dirname "$0")"
work=$(mktemp -d "${TMPDIR:-/tmp}/picomPO.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
trap 'exit 1' INT TERM HUP
cp -R source "$work/source"
meson setup "$work/build" "$work/source" --prefix=/usr --buildtype=release \
    --wrap-mode=nodownload -Dcompton=false -Dunittest=false -Dstrip=true
meson compile -C "$work/build" -j "${JOBS:-4}"
meson install -C "$work/build" --destdir "$work/stage" --no-rebuild
mkdir -p bin
install -m 755 "$work/stage/usr/bin/picom" bin/picom.new
mv -f bin/picom.new bin/picom
bin/picom --version
