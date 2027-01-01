#!/bin/sh
# Targeted on-5F sweep for liv=20 (ctry=172), liv=5 (ctry=14), and addSign variations.
# Pauses yandex_ocr during the run and restores it when finished.
LOG=/tmp/psd_sweep20.log
CMD=/tmp/psd_cmd
JLOG=/tmp/carplay_java.log

echo "=== psd_sweep20 START ===" > "$LOG"
slay yandex_ocr 2>/dev/null || true

run_case() {
    c="$1"
    echo "$c" > "$CMD"
    sleep 2
    t1=$(grep "TSDSign1" "$JLOG" | awk '{a[NR]=$0}END{if(NR>0)print a[NR]}')
    t2=$(grep "TSDSign2" "$JLOG" | awk '{a[NR]=$0}END{if(NR>0)print a[NR]}')
    s1=$(echo "$t1" | awk -F'TSDSignFct\\(|,addSignDynamicValue' '{print $2}')
    s2=$(echo "$t2" | awk -F'TSDSignFct\\(|,addSignDynamicValue' '{print $2}')
    mark=""
    echo "$s1 $s2" | grep -qE "signDynamicValue=(5|20)[,)]|addSign=[1-9]" && mark=" HIT!"
    echo "[$mark] $c | T1:$s1 | T2:$s2" >> "$LOG"
}

# 1. a1id=1..31 with beb=0 typ=1 a1val=1 on ctry=172 (liv=20)
i=1
while [ $i -le 31 ]; do
    run_case "ctry=172 cat=0 beb=0 spd=4 typ=1 a1id=$i a1val=1"
    i=$((i+1))
done

# 2. a1id=1..12 with beb=0 typ=0 a1val=2 on ctry=172
i=1
while [ $i -le 12 ]; do
    run_case "ctry=172 cat=0 beb=0 spd=4 typ=0 a1id=$i a1val=2"
    i=$((i+1))
done

# 3. liv=5 on ctry=14 (AT) across cat=0..1, beb=0, typ=0/1
for c in \
    "ctry=14 cat=0 beb=0 spd=1 typ=0" \
    "ctry=14 cat=0 beb=0 spd=1 typ=1" \
    "ctry=14 cat=1 beb=0 spd=1 typ=0" \
    "ctry=14 cat=1 beb=0 spd=1 typ=1"
do
    run_case "$c"
done

# 4. addSign / gkat variations on ctry=172
for g in 0 1 2 3; do
    run_case "ctry=172 cat=0 beb=1 spd=4 typ=0 gkat=$g"
done

echo "=== psd_sweep20 DONE ===" >> "$LOG"
if [ -x /mnt/app/root/hooks/yandex_ocr ]; then
    LD_LIBRARY_PATH=/mnt/app/eso/lib:/eso/lib:$LD_LIBRARY_PATH on -d /mnt/app/root/hooks/yandex_ocr
fi
