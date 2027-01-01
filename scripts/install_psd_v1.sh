#!/bin/sh
set -eu
SRC="${1:-/tmp/libPSDProbe_v1.so}"
DST="/mnt/app/navigation/libPSDProbe.so"
BAK="/mnt/app/navigation/libPSDProbe.so.stock"

if [ ! -f "$SRC" ]; then
    echo "missing $SRC" >&2
    exit 1
fi

mount -uw /mnt/app
if [ -f "$DST" ] && [ ! -f "$BAK" ]; then
    cp "$DST" "$BAK"
fi
rm -f "$DST"
cp "$SRC" "$DST"
chmod 755 "$DST"
sync
mount -ur /mnt/app

rm -f /tmp/psd_cmd
echo "installed $DST"
slay navStartup 2>/dev/null || true
