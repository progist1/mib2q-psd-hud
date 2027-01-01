#!/bin/sh
# Boot autostart helper for HUD Sign Lab (psd_web + yandex_ocr) on MHI2Q 5F.
# Create /mnt/app/root/hud_sign_lab.off to disable autostart without editing rc.local.

MARKER_OFF="/mnt/app/root/hud_sign_lab.off"
HOOK_DIR="/mnt/app/root/hooks"
LOG="/tmp/rc.local.log"

[ -f "$MARKER_OFF" ] && exit 0

sleep 10

if [ -x "$HOOK_DIR/psd_web" ]; then
    if ! pidin | grep -q "psd_web"; then
        on -d "$HOOK_DIR/psd_web" 6032 >>"$LOG" 2>&1
        echo "hud_sign_lab: started psd_web on 6032" >>"$LOG"
    fi
fi

if [ -x "$HOOK_DIR/yandex_ocr" ]; then
    if ! pidin | grep -q "yandex_ocr"; then
        on -d "$HOOK_DIR/yandex_ocr" >>"$LOG" 2>&1
        echo "hud_sign_lab: started yandex_ocr" >>"$LOG"
    fi
fi
