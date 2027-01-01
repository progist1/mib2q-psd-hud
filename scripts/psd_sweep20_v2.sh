#!/bin/sh
# Clean on-5F sweep for liv=20 (ctry=172) / liv=5 (ctry=14) using the newly
# exposed PSD_04/05/06 fields: typ=2, segk=1, gzus=0..2, a1off, a2id/a2val.
# Uses sleep 3 (> 1.6s latency) and logs full T1/T2 including source (FUS/CAM/DB).
LOG=/tmp/psd_sweep20_v2.log
CMD=/tmp/psd_cmd
JLOG=/tmp/carplay_java.log

echo "=== psd_sweep20_v2 START ===" > "$LOG"
slay yandex_ocr 2>/dev/null || true

run_case() {
    c="$1"
    echo "$c" > "$CMD"
    sleep 3
    t1=$(grep "TSDSign1" "$JLOG" | awk '{a[NR]=$0}END{if(NR>0)print a[NR]}')
    t2=$(grep "TSDSign2" "$JLOG" | awk '{a[NR]=$0}END{if(NR>0)print a[NR]}')
    mark=""
    echo "$t1 $t2" | grep -qE "signDynamicValue=(5|20)[,)]" && mark=" HIT_SPD!"
    echo "[$mark] $c | T1:$t1 | T2:$t2" >> "$LOG"
}

# 1. typ=2 (general legal limit) & segk=1 (PSD_Segment_Komplett) on ctry=172 (liv=20) & ctry=14 (liv=5)
for c in \
    "ctry=172 cat=0 beb=0 spd=0 typ=2 segk=1" \
    "ctry=172 cat=0 beb=1 spd=0 typ=2 segk=1" \
    "ctry=172 cat=1 beb=1 spd=0 typ=2 segk=1" \
    "ctry=172 cat=0 beb=0 spd=4 typ=2 segk=1" \
    "ctry=172 cat=0 beb=0 spd=4 typ=2 segk=1 gkat=1" \
    "ctry=172 cat=0 beb=0 spd=4 typ=2 segk=1 gkat=2" \
    "ctry=172 cat=0 beb=0 spd=4 typ=2 segk=1 gkat=3" \
    "ctry=172 cat=0 beb=0 spd=4 typ=0 segk=1 gzus=1" \
    "ctry=172 cat=0 beb=0 spd=4 typ=0 segk=1 gzus=2" \
    "ctry=14 cat=0 beb=0 spd=0 typ=2 segk=1" \
    "ctry=14 cat=0 beb=1 spd=0 typ=2 segk=1" \
    "ctry=14 cat=1 beb=1 spd=0 typ=2 segk=1" \
    "ctry=14 cat=0 beb=0 spd=1 typ=2 segk=1"
do
    run_case "$c"
done

# 2. Clean a1id=0..16 with a1val=1, a1off=5, a2id=0, a2val=0, typ=2, segk=1 on ctry=172
i=0
while [ $i -le 16 ]; do
    run_case "ctry=172 cat=0 beb=1 spd=0 typ=2 segk=1 a1id=$i a1val=1 a1off=5 a2id=0 a2val=0"
    i=$((i+1))
done

# 3. Direct speed values spd=1 (5 km/h) and spd=4 (20 km/h) with typ=1, segk=1, attrs=0
for c in \
    "ctry=172 cat=1 beb=1 spd=4 typ=1 segk=1 attrs=0" \
    "ctry=172 cat=0 beb=0 spd=4 typ=1 segk=1 attrs=0" \
    "ctry=14 cat=1 beb=1 spd=1 typ=1 segk=1 attrs=0" \
    "ctry=14 cat=0 beb=0 spd=1 typ=1 segk=1 attrs=0" \
    "ctry=82 cat=1 beb=1 spd=4 typ=1 segk=1 attrs=0" \
    "ctry=82 cat=1 beb=1 spd=1 typ=1 segk=1 attrs=0"
do
    run_case "$c"
done

echo "=== psd_sweep20_v2 DONE ===" >> "$LOG"
if [ -x /mnt/app/root/hooks/yandex_ocr ]; then
    LD_LIBRARY_PATH=/mnt/app/eso/lib:/eso/lib:$LD_LIBRARY_PATH on -d /mnt/app/root/hooks/yandex_ocr
fi
