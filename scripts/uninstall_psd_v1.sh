#!/bin/sh
set -eu
DST="/mnt/app/navigation/libPSDProbe.so"
BAK="/mnt/app/navigation/libPSDProbe.so.stock"

rm -f /tmp/psd_cmd /tmp/psd_v1.log
mount -uw /mnt/app
rm -f "$DST"
if [ -f "$BAK" ]; then
    mv "$BAK" "$DST"
    chmod 755 "$DST"
fi
sync
mount -ur /mnt/app
echo "uninstalled $DST"
slay navStartup 2>/dev/null || true
