import os
import re
import sys
from collections import Counter

DBC_PATH = os.environ.get("DBC_PATH", "ICAN.dbc")
LOG_PATH = sys.argv[1] if len(sys.argv) > 1 else os.environ.get("LOG_PATH", "psd_capture.log")

def load_dbc(path):
    text = open(path, "rb").read().decode("latin-1", "replace").replace("\r\n", "\n")
    msgs = {}
    for mid_s, name, body in re.findall(r"BO_ (\d+) (\w+): \d+ \S+\n((?: SG_ .*\n)+)", text):
        mid = int(mid_s)
        if mid not in (1122, 1123, 1124):
            continue
        sigs = []
        for line in body.splitlines():
            m = re.match(r"\s*SG_\s+(\w+)\s*(M|m\d+)?\s*:\s*(\d+)\|(\d+)@(\d+)([+-])\s*\(([^,]+),([^)]+)\)", line)
            if not m:
                continue
            sname, mux, start, length, order, sign, scale, offset = m.groups()
            sigs.append({
                "name": sname,
                "mux": mux or "",
                "start": int(start),
                "len": int(length),
                "order": int(order),
                "scale": float(scale),
                "offset": float(offset),
            })
        msgs[mid] = (name, sigs)
    return msgs

def get_bits_intel(data, start, length):
    val = int.from_bytes(data, "little")
    return (val >> start) & ((1 << length) - 1)

def decode_frame(msgs, mid, raw):
    name, sigs = msgs[mid]
    out = {}
    mux_val = None
    for s in sigs:
        if s["mux"] == "M":
            mux_val = get_bits_intel(raw, s["start"], s["len"])
            out[s["name"]] = mux_val
            break
    for s in sigs:
        if s["mux"] == "M":
            continue
        if s["mux"].startswith("m"):
            if int(s["mux"][1:]) != mux_val:
                continue
        v = get_bits_intel(raw, s["start"], s["len"])
        out[s["name"]] = v
    return name, mux_val, out

msgs = load_dbc(DBC_PATH)
rows = []
with open(LOG_PATH) as f:
    for line in f:
        m = re.match(r"(\d+\.\d+)\s+#(\d+)\s+id=0x([0-9a-f]+)\s+((?:[0-9a-f]{2}\s*){8})", line.strip())
        if not m:
            continue
        ts, seq, hid, hx = float(m.group(1)), int(m.group(2)), int(m.group(3), 16), bytes.fromhex(m.group(4))
        name, mux, dec = decode_frame(msgs, hid, hx)
        rows.append((ts, seq, hid, hx, name, mux, dec))

print(f"Decoded {len(rows)} frames")
mux_counts = Counter(r[5] for r in rows if r[2] == 0x464)
print("PSD_06 mux counts:", dict(sorted(mux_counts.items())))

# Check transition to active road (first PSD_04 with seg != 0)
first_active = next((r for r in rows if r[2] == 0x462 and r[6].get("PSD_Segment_ID", 0) >= 2), None)
print(f"\nFirst active PSD_04: seq=#{first_active[1]} t={first_active[0]:.3f}")
s0 = first_active[1]
print(f"\n=== Sequence around road entry (#{s0-6} .. #{s0+45}) ===")
for r in rows:
    ts, seq, hid, hx, name, mux, dec = r
    if s0 - 6 <= seq <= s0 + 45:
        if hid == 0x462:
            print(f"  {ts:8.3f} #{seq:4d} PSD_04 {hx.hex(' ')} | seg={dec['PSD_Segment_ID']:2d} prev={dec['PSD_Vorgaenger_Segment_ID']:2d} id={dec['PSD_Idenditaets_ID']:2d} cat={dec['PSD_Strassenkategorie']} komp={dec['PSD_Segment_Komplett']} adas={dec['PSD_ADAS_Qualitaet']} mpp={dec['PSD_wahrscheinlichster_Pfad']} str={dec['PSD_Geradester_Pfad']} lanes={dec['PSD_Fahrspuren_Anzahl']} beb={dec['PSD_Bebauung']} ramp={dec['PSD_Rampe']} ek={dec['PSD_Endkruemmung']} ak={dec['PSD_Anfangskruemmung']}")
        elif hid == 0x463:
            print(f"  {ts:8.3f} #{seq:4d} PSD_05 {hx.hex(' ')} | pos_seg={dec['PSD_Pos_Segment_ID']:2d} len={dec['PSD_Pos_Segmentlaenge']:3d} ein={dec['PSD_Pos_Standort_Eindeutig']} err={dec['PSD_Pos_Fehler_Laengsrichtung']} a_seg={dec['PSD_Attribut_Segment_ID_05']:2d} a1={dec['PSD_Attribut_1_ID']:2d} a2={dec['PSD_Attribut_2_ID']:2d} komp={dec['PSD_Attribute_Komplett_05']}")
        elif hid == 0x464:
            if mux == 0:
                print(f"  {ts:8.3f} #{seq:4d} PSD_06[m0] {hx.hex(' ')} | seg={dec['PSD_Sys_Segment_ID']:2d} ctry={dec['PSD_Sys_Laendercode']} unit={dec['PSD_Sys_Geschwindigkeit_Einheit']} geo={dec['PSD_Sys_Geometrieguete']} mm={dec['PSD_Sys_Mapmatchingguete']} age={dec['PSD_Sys_Alter_Karte']} qv={dec['PSD_Sys_Quali_verfuegbar']} qtl={dec['PSD_Sys_Quali_Tempolimits']} qsk={dec['PSD_Sys_Quali_Strassenkennz']} qgeo={dec['PSD_Sys_Quali_Geometrien']} qort={dec['PSD_Sys_Quali_Ortsinfo']} k06={dec.get('PSD_Attribute_Komplett_06')}")
            elif mux == 2:
                print(f"  {ts:8.3f} #{seq:4d} PSD_06[m2] {hx.hex(' ')} | seg={dec['PSD_Ges_Segment_ID']:2d} off={dec['PSD_Ges_Offset']:3d} spd={dec['PSD_Ges_Geschwindigkeit']:2d} typ={dec['PSD_Ges_Typ']} gkat={dec['PSD_Ges_Gesetzlich_Kategorie']} gzus={dec['PSD_Ges_Gesetzlich_Zusatz']} src={dec['PSD_Ges_Verkehrszeichen_Quelle']} an={dec['PSD_Ges_Geschwindigkeit_Std_Anf']:2d} en={dec['PSD_Ges_Geschwindigkeit_Std_Ende']:2d} t1={dec['PSD_Ges_Geschwindigkeit_Tag_Anf']} t2={dec['PSD_Ges_Geschwindigkeit_Tag_Ende']} komp={dec['PSD_Ges_Attribute_Komplett']}")
            else:
                print(f"  {ts:8.3f} #{seq:4d} PSD_06[m{mux}] {hx.hex(' ')} | {dec}")

print("\n=== ALL PSD_06 mux 1 frames ===")
for r in rows:
    if r[2] == 0x464 and r[5] == 1:
        print(f"  {r[0]:8.3f} #{r[1]:4d} {r[3].hex(' ')} | {r[6]}")

print("\n=== ALL unique PSD_06 mux 2 frames with spd != 0 ===")
seen_m2 = set()
for r in rows:
    if r[2] == 0x464 and r[5] == 2 and r[6].get("PSD_Ges_Geschwindigkeit", 0) != 0:
        hx = r[3].hex(" ")
        if hx in seen_m2:
            continue
        seen_m2.add(hx)
        d = r[6]
        print(f"  {r[0]:8.3f} #{r[1]:4d} {hx} | seg={d['PSD_Ges_Segment_ID']:2d} off={d['PSD_Ges_Offset']:3d} spd={d['PSD_Ges_Geschwindigkeit']:2d} typ={d['PSD_Ges_Typ']} gkat={d['PSD_Ges_Gesetzlich_Kategorie']} src={d['PSD_Ges_Verkehrszeichen_Quelle']} an={d['PSD_Ges_Geschwindigkeit_Std_Anf']:2d} en={d['PSD_Ges_Geschwindigkeit_Std_Ende']:2d} komp={d['PSD_Ges_Attribute_Komplett']} wit={d['PSD_Ges_Geschwindigkeit_Witter']} gesp={d['PSD_Ges_Geschwindigkeit_Gespann']}")

print("\n=== ALL PSD_06 mux 0 unique states ===")
seen_m0 = set()
for r in rows:
    if r[2] == 0x464 and r[5] == 0:
        hx = r[3].hex(" ")
        if hx in seen_m0: continue
        seen_m0.add(hx)
        d = r[6]
        print(f"  {r[0]:8.3f} #{r[1]:4d} {hx} | seg={d['PSD_Sys_Segment_ID']:2d} ctry={d['PSD_Sys_Laendercode']} geo={d['PSD_Sys_Geometrieguete']} mm={d['PSD_Sys_Mapmatchingguete']} age={d['PSD_Sys_Alter_Karte']} qv={d['PSD_Sys_Quali_verfuegbar']} qtl={d['PSD_Sys_Quali_Tempolimits']} qsk={d['PSD_Sys_Quali_Strassenkennz']} qgeo={d['PSD_Sys_Quali_Geometrien']} qort={d['PSD_Sys_Quali_Ortsinfo']} zf={d['PSD_Sys_Zielfuehrung']}")
print(f"  (total unique mux 0: {len(seen_m0)})")
print(f"  (total unique mux 2 with spd != 0: {len(seen_m2)})")

print("\n=== Summary of ALL PSD_06 mux 2 frames (spd == 0 vs != 0) ===")
m2_all = [r for r in rows if r[2] == 0x464 and r[5] == 2]
print(f"  total mux 2: {len(m2_all)}, spd>0: {sum(1 for r in m2_all if r[6]['PSD_Ges_Geschwindigkeit']>0)}")
print("  unique (typ, gkat, src, komp, an, en):", sorted(set((r[6]['PSD_Ges_Typ'], r[6]['PSD_Ges_Gesetzlich_Kategorie'], r[6]['PSD_Ges_Verkehrszeichen_Quelle'], r[6]['PSD_Ges_Attribute_Komplett'], r[6]['PSD_Ges_Geschwindigkeit_Std_Anf'], r[6]['PSD_Ges_Geschwindigkeit_Std_Ende']) for r in m2_all)))
