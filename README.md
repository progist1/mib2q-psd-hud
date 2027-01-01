# mib2q-psd-hud

Research into factory speed-limit indication on Audi MIB2+ Head-Up Display and Virtual Cockpit, including autonomous CarPlay speed-limit recognition on QNX.

| Factory HUD (`60 km/h`) | Virtual Cockpit (`60 km/h` + CarPlay map) |
| :---: | :---: |
| ![Factory HUD showing 60 km/h speed limit](docs/images/hud-60.jpg) | ![Virtual Cockpit showing 60 km/h speed limit and CarPlay map](docs/images/vc-60.jpg) |

> English summary: [docs/research-en.md](docs/research-en.md) · Full research log (Russian): [docs/research-ru.md](docs/research-ru.md) · Evidence index (Russian): [docs/evidence-ru.md](docs/evidence-ru.md)

## Scope

This repository separates two parts:

- **Research documentation (`docs/`):** protocol findings, `VZF_Params.bin` observations, road-test summaries, and negative results on an Audi Q5 FY testbed.
- **Experimental runtime components (`src/`, `scripts/`):** standalone proof-of-concept tools that synthesize `PSD_04/05/06` frames inside `navStartup` on head unit `5F`, recognize speed-limit badges from CarPlay video, and provide a local HTTP control panel. They modify live vehicle-facing navigation data on `5F` and are provided strictly for research and experimentation.

## Testbed

- **Vehicle:** Audi Q5 FY
- **Head unit (`5F`):** `MHI2Q_ER_AUG22_P5092` (`MU1329`, QNX 6.5 ARMv7)
- **Camera (`A5`):** `80A 907 217 A` (HW `H17`, SW `0050`, Fusion enabled)
- **HUD (`82`) / Cluster (`17`):** factory Audi HUD and Virtual Cockpit

## Experimental components

1. **`src/psd_probe/psd_probe_v2.c`** → `libPSDProbe.so` (loaded into `navStartup` on `5F`)
   - Hooks the outgoing PSD stream and synthesizes `PSD_04/05/06` frames matching `VZF_Params.bin` tuples for all 12 speeds `30..140 km/h` (step `10`).
   - Rotates `PSD_05` `pos_seg` (`g_seg_id = 2..14`) every `30 s` without `ST_RESET`. On the test vehicle this eliminated `navigationData=true` ("access restricted") during active sessions.
   - In road drives with `A5` Fusion enabled, real camera signs (`src=CAM`) overrode the injected `FUS` value whenever the camera reported a stricter (lower) limit. This is an observed behavior on `A5` SW `0050`, not a formal safety guarantee across all situations or software versions.
2. **`src/yandex_ocr/yandex_ocr.c`** → pure-C daemon on `5F`
   - Reads the top `1280×96` strip of display `0` every `0.7 s` via `screen_read_display()`.
   - Handles both normal white badges and inverted red overspeed badges (immune to R↔B channel swap).
   - Checks CarPlay Dashboard (`LEFT 262,51`) and full-screen Yandex Navigator (`RIGHT 1209,55`).
   - Writes `/tmp/psd_cmd` directly with `O_TRUNC` to avoid `rename()`/`unlink()` races on QNX `/tmp`.
   - Omits `ttl=10` and retains the last active limit during `IGNORED 10/20` or blank frames so `5F` stays in active mode instead of falling back to stock pass-through.
3. **`src/psd_web/psd_web.c`** → lightweight static-C HTTP control panel on port `6032`
   - Port `6032` is permitted by stock `/etc/pf.conf` on `uap0` (port `8080` is dropped).
   - Provides `30..140` + `OFF` controls, OCR toggle, feedback/error notes (`POST /api/note` → `/tmp/psd_notes.log`), display screenshots (`/api/shot`), sweep runner, and `GET /api/logs` (`hud_logs.txt`).
4. **`scripts/hud_sign_lab_boot.sh`** → boot autostart hook for `/mnt/app/root/rc.local`
   - Waits `10 s`, checks `pidin`, then starts `psd_web 6032` and `yandex_ocr`.
   - Create `/mnt/app/root/hud_sign_lab.off` to disable autostart.

## Verified speed presets (`30..140 km/h`)

Confirmed on-vehicle via `TSDSign1` (`sourceIsFusion=true`):

| Speed | `(ctry, cat, beb, spd)` |
| ---: | :--- |
| 30 | `(230, 2, 1, 7)` |
| 40 | `(2, 2, 1, 9)` |
| 50 | `(14, 2, 1, 11)` |
| 60 | `(27, 2, 1, 12)` |
| 70 | `(184, 5, 0, 13)` |
| 80 | `(99, 5, 0, 14)` |
| 90 | `(5, 5, 0, 15)` |
| 100 | `(14, 4, 0, 16)` |
| 110 | `(205, 5, 0, 17)` |
| 120 | `(21, 5, 0, 18)` |
| 130 | `(14, 5, 0, 19)` |
| 140 | `(172, 5, 0, 19)` |

## Key observations

- **`navigationData=true` ("access restricted"):** in the recorded drives (over 1 hour combined), `navigationData=true` appeared only when `pos_seg` stayed frozen or when OCR dropped back to stock pass-through after `ttl=10` expired. With `ADV seg = 30 s` and no `ttl=10`, it did not occur while `libPSDProbe_v2.so` was active.
- **`addSign=4` (clock / time-restricted icon):** reproduced with `ctry=172 cat=0 beb=0 spd=4 typ=0` (`TSDSign2=60 add=4`), and observed earlier in `TSDSign1=60 add=4`.
- **No-overtaking (`ovb=1`):** did not draw a no-overtaking icon on `A5` SW `0050` and disrupted simultaneous HUD+VC display (`HUD_ONLY` → `NO_SIGN`).
- **`20 km/h` and `5 km/h`:** across 3 sweeps (112 combinations covering `typ=0..2`, `segk=1`, `gzus=1..2`, `a1id=0..17`, `a1off=5`, `a2=0/0`, `attrs=0`, and country codes for `cidx=23`), `A5` SW `0050` never emitted `20` or `5` — only `30/40/50/60/70` (and `60 add=4`). This rules out those tested combinations on SW `0050`; it does not prove `20` or `5 km/h` is fundamentally impossible under other inputs or firmware versions.

## Known limitations

- **Stale OCR value retention:** because `yandex_ocr` omits `ttl=10` and retains the last detected value across blank frames and `IGNORED 10/20` pauses, an outdated speed limit can stay displayed after the badge disappears or when switching apps (for example, to full-screen Music).
- **UI-dependent OCR source:** recognition depends on badge coordinates and styling in Yandex Navigator on CarPlay (`LEFT 262,51` in Dashboard, `RIGHT 1209,55` full-screen). App updates or other navigation apps require template/coordinate updates.
- **Fallback digit glyphs:** `digit_templates.h` uses captured badge masks for `0, 1, 2, 4, 6, 9` and a bold sans-serif fallback for `3, 5, 7, 8`.
- **Unverified hardware/software matrix:** tested on a single vehicle (`MHI2Q_ER_AUG22_P5092`, `MU1329`, `A5` `80A 907 217 A` SW `0050`). Behavior on other `A5` revisions, firmware trains, or cluster variants is untested.
- **Log vs optical verification:** most speed-table confirmations come from MMI `TSDSign1` Java logs and visual driver observation rather than synchronized optical HUD video or instrumented end-to-end latency measurements. Original vehicle logs are omitted from this repository for privacy.
- **No `20` / `5 km/h` or `ovb=1` icon** on the tested `A5` SW `0050`.
- **No standalone OCR test suite** is bundled in this release yet.

## Repository layout

```text
docs/
  research-en.md                  # Concise English research summary
  research-ru.md                  # Full chronological research write-up (Russian)
  evidence-ru.md                  # Evidence and verification index (Russian)
  images/                         # Cropped reference images
src/
  psd_probe/psd_probe_v2.c        # QNX navStartup hook (PSD_04/05/06 synthesizer)
  yandex_ocr/yandex_ocr.c         # Autonomous C screen-strip OCR daemon
  yandex_ocr/digit_templates.h    # 12x18 binary digit masks (see Provenance below)
  yandex_ocr/gen_digit_templates.py
  psd_web/psd_web.c               # Lightweight HTTP control UI (:6032)
scripts/
  hud_sign_lab_boot.sh            # Boot autostart script (kill-switch aware)
  install_psd_v1.sh               # Reference install helper
  uninstall_psd_v1.sh             # Reference uninstall / rollback helper
  psd_sweep20*.sh                 # Living-street (20/5) sweep scripts
  decode_psd_log.py               # Offline PSD frame decoder (bring your own DBC)
```

## Building and safety notes

- Cross-compile C sources with a QNX 6.5 ARMv7 toolchain (`arm-unknown-nto-qnx6.5.0eabi-gcc`).
- On QNX, stop running processes (`slay`) and remove the target file (`rm -f`) before copying a replacement `.so` or executable to avoid `Resource busy` (`ETXTBSY`).
- This repository omits firmware dumps, stock binaries, DBC files, vehicle logs, and VINs.
- Experimental research code — use at your own risk. Synthesized navigation limits do not replace road signs or driver attention.

## Provenance and licensing

- All C, Python, and shell source files in `src/` and `scripts/` are original code written for this research and licensed under the [MIT License](LICENSE).
- `src/yandex_ocr/digit_templates.h` contains `12×18` binary masks derived from Yandex Navigator CarPlay badge captures (`0, 1, 2, 4, 6, 9`) and a macOS system bold sans-serif fallback (`3, 5, 7, 8`). Review rights or regenerate those masks with `src/yandex_ocr/gen_digit_templates.py` using your own captures or an open-licensed font before commercial redistribution.

## Acknowledgements and related work

- [luka-dev/mib2q-carplay-rgi](https://github.com/luka-dev/mib2q-carplay-rgi) — CarPlay RGI research, including [CARPLAY_SPEED_LIMIT.md](https://github.com/luka-dev/mib2q-carplay-rgi/blob/main/docs/cluster-and-rgi/CARPLAY_SPEED_LIMIT.md) documenting why iAP2 route guidance does not carry numeric speed limits.
- [kamgurgul/mib2q-carplay](https://github.com/kamgurgul/mib2q-carplay) — MHI2Q CarPlay/Android Auto integration platform used on the test vehicle.
- [MIBFlow thread on a4-klub.pl](https://a4-klub.pl/topic/508164-carplay-i-android-auto-w-virtual-cockpit-audi-mib2mhi2q-mibflow/) — independent observations on `DSITrafficRegulation` and speed-limit availability across navigation apps.

## Author

Research and implementation by **progist1** (2026).
