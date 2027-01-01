#!/bin/sh
# Targeted on-5F sweep v3:
#   1. PSD_05 Attr ID 17 (0x11) across a1val=1/2, a1off=0/5, beb=0/1, cat=0/1, typ=0/1
#      on ctry=172 (liv=20) and ctry=14 (AT, liv=5).
#   2. Probe cls3=20 (cidx=23) candidates without a1id.
# Writes to /tmp/psd_sweep20_v3.log (and copies tail to /tmp/psd_sweep20.log for web UI).
LOG=/tmp/psd_sweep20_v3.log
UILOG=/tmp/psd_sweep20.log
CMD=/tmp/psd_cmd
JLOG=/tmp/carplay_java.log

echo "=== psd_sweep20_v3 START ===" > "$LOG"
cp "$LOG" "$UILOG" 2>/dev/null || true
slay yandex_ocr 2>/dev/null || true

run_case() {
    c="$1"
    echo "$c" > "$CMD"
    sleep 3
    t1=$(grep "TSDSign1" "$JLOG" | awk '{a[NR]=$0}END{if(NR>0)print a[NR]}')
    t2=$(grep "TSDSign2" "$JLOG" | awk '{a[NR]=$0}END{if(NR>0)print a[NR]}')
    mark=""
    echo "$t1 $t2" | grep -qE "signDynamicValue=(5|20)[,)]|startTrafficCalmedArea=true" && mark=" HIT!"
    echo "[$mark] $c | T1:$t1 | T2:$t2" >> "$LOG"
    cp "$LOG" "$UILOG" 2>/dev/null || true
}

# 1. PSD_05 Attr ID 17 (0x11) on ctry=172 (liv=20) and ctry=14 (liv=5)
for c in \
    "ctry=172 cat=0 beb=1 spd=0 typ=1 segk=1 a1id=17 a1val=1 a1off=0 a2id=0 a2val=0" \
    "ctry=172 cat=0 beb=1 spd=0 typ=1 segk=1 a1id=17 a1val=1 a1off=5 a2id=0 a2val=0" \
    "ctry=172 cat=0 beb=1 spd=0 typ=1 segk=1 a1id=17 a1val=2 a1off=0 a2id=0 a2val=0" \
    "ctry=172 cat=0 beb=1 spd=0 typ=0 segk=1 a1id=17 a1val=1 a1off=0 a2id=0 a2val=0" \
    "ctry=172 cat=0 beb=1 spd=0 typ=0 segk=1 a1id=17 a1val=2 a1off=0 a2id=0 a2val=0" \
    "ctry=172 cat=1 beb=1 spd=4 typ=1 segk=1 a1id=17 a1val=1 a1off=0 a2id=0 a2val=0" \
    "ctry=172 cat=1 beb=1 spd=4 typ=1 segk=1 a1id=17 a1val=2 a1off=0 a2id=0 a2val=0" \
    "ctry=172 cat=0 beb=0 spd=4 typ=0 segk=1 a1id=17 a1val=1 a1off=0 a2id=0 a2val=0" \
    "ctry=14 cat=0 beb=1 spd=0 typ=1 segk=1 a1id=17 a1val=1 a1off=0 a2id=0 a2val=0" \
    "ctry=14 cat=0 beb=1 spd=0 typ=1 segk=1 a1id=17 a1val=2 a1off=0 a2id=0 a2val=0" \
    "ctry=14 cat=0 beb=1 spd=0 typ=0 segk=1 a1id=17 a1val=1 a1off=0 a2id=0 a2val=0" \
    "ctry=14 cat=0 beb=1 spd=0 typ=0 segk=1 a1id=17 a1val=2 a1off=0 a2id=0 a2val=0" \
    "ctry=14 cat=1 beb=1 spd=1 typ=1 segk=1 a1id=17 a1val=1 a1off=0 a2id=0 a2val=0" \
    "ctry=14 cat=1 beb=1 spd=1 typ=1 segk=1 a1id=17 a1val=2 a1off=0 a2id=0 a2val=0"
do
    run_case "$c"
done

# 2. Check cls3=20 candidate country codes without a1id
for cc in 230 2 14 27 184 99 5 205 21 172 82; do
    run_case "ctry=$cc cat=1 beb=1 spd=4 typ=1 segk=1 attrs=0"
done

echo "=== psd_sweep20_v3 DONE ===" >> "$LOG"
cp "$LOG" "$UILOG" 2>/dev/null || true
if [ -x /mnt/app/root/hooks/yandex_ocr ]; then
    LD_LIBRARY_PATH=/mnt/app/eso/lib:/eso/lib:$LD_LIBRARY_PATH on -d /mnt/app/root/hooks/yandex_ocr
fi
