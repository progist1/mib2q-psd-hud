# MHI2Q Speed-Limit HUD Research (Summary)

[Back to README](../README.md) · [Full Russian write-up](research-ru.md) · [Evidence index (Russian)](evidence-ru.md)

## Goal and testbed

Display live speed-limit signs from **Yandex Navigator (CarPlay)** on the factory **Head-Up Display (`82`)** and **Virtual Cockpit (`17`)** of an Audi Q5 FY (`MHI2Q_ER_AUG22_P5092`, `MU1329`, camera `A5` `80A 907 217 A`, HW `H17`, SW `0050`, Fusion enabled) without external hardware or flashing `A5`/`82`.

## Final autonomous architecture (on `5F`)

```mermaid
flowchart LR
    Phone["Yandex Navigator (CarPlay)"] --> Disp0["MMI Display 0 (1280x480)"]
    Disp0 -->|"top strip 1280x96, 0.7s"| OCR["yandex_ocr (C, on 5F)"]
    Web["psd_web (:6032, HTTP)"] --> Cmd["/tmp/psd_cmd (O_TRUNC)"]
    OCR --> Cmd
    Cmd --> Probe["libPSDProbe.so (navStartup)"]
    Probe -->|"PSD_04/05/06, ADV seg 30s"| A5["Camera A5 (Fusion)"]
    Road["Road signs"] --> A5
    A5 --> Out["HUD (82) + Virtual Cockpit (17)"]
    A5 --> TSD["TSDSign1/2/3 on MMI"]
```

- **`libPSDProbe.so` (`src/psd_probe/psd_probe_v2.c`):** hooks outgoing `PSD_04/05/06` inside `navStartup`, reads `/tmp/psd_cmd`, maps `30..140 km/h` (step `10`) to valid `VZF_Params.bin` tuples, and rotates `PSD_05` `pos_seg` (`2..14`) every `30 s` without `ST_RESET`.
- **`yandex_ocr` (`src/yandex_ocr/yandex_ocr.c`):** polls the top `1280×96` strip of display `0` every `0.7 s` (`LEFT 262,51` in Dashboard, `RIGHT 1209,55` full-screen), handles R↔B swap for inverted red overspeed badges, writes directly with `O_TRUNC`, and retains the last active value across `IGNORED 10/20` and blank frames.
- **`psd_web` (`src/psd_web/psd_web.c`):** static-C HTTP control panel on port `6032` (allowed by stock `/etc/pf.conf`; `8080` is dropped) with `30..140`/`OFF`, OCR toggle, notes (`/api/note`), screenshots (`/api/shot`), sweep runner, and `GET /api/logs`.
- **`hud_sign_lab_boot.sh` (`scripts/hud_sign_lab_boot.sh`):** optional `/mnt/app/root/rc.local` autostart verified on reboot, controlled by `/mnt/app/root/hud_sign_lab.off`.

## Why standard metadata paths were not sufficient

- iAP2 Route Guidance (`0x5201` / `0x5202`) omits numeric speed limits. See [CARPLAY_SPEED_LIMIT.md](https://github.com/luka-dev/mib2q-carplay-rgi/blob/main/docs/cluster-and-rgi/CARPLAY_SPEED_LIMIT.md).
- `showSpeedLimit=yes` only asks the phone app to render a badge inside its video stream; Yandex draws it on the main screen, not on the cluster stream (`111`).
- `DSITrafficRegulation` returned empty values while displays showed `40`; `DSIDDP20` returned an empty frame list on the tested configuration.
- No raw `/dev/can*` interface was exposed on `5F` MMX/RCC; final published signs can be observed via `DSICarDriverAssistance` (`TSDSign1/2/3`).

## Key findings from `VZF_Params.bin` and road drives

- **Country code mix-up:** `PSD_Land = 14` is **Austria (`AT`)**, not Germany (`DE = 82`). Missing IDs (`11..13`, `15..17`) are silently dropped by `A5` because `VZF_Params.bin` defines 42 countries.
- **All 12 speeds `30..140 km/h` (step `10`):** published on-vehicle via `TSDSign1` (`sourceIsFusion=true`), including while parked (presets table in [README](../README.md#verified-speed-presets-30140-kmh)). Intermediate `5 km/h` steps (`35`, `45`, `55`) are not encoded by `AUDI_VZF` (indices `1..14` map to `10..140`).
- **`navigationData=true` ("access restricted"):** in 1h+ of driving, `navigationData=true` did not occur while `libPSDProbe_v2.so` (`ADV seg = 30 s`) was active. Single occurrences happened only in stock pass-through (before OCR started after reboot, or after `ttl=10` expired in an earlier `yandex_ocr` build).
- **`yandex_ocr` road check:** detected `40` (`LEFT×5`, `RIGHT×2`), `60` (`LEFT×15`, `RIGHT×2`), `90` (`LEFT×7`), and `110` (`LEFT`); filtered `10` (`172×`) and `20` (`337×`) with zero false positives.
- **Observed `A5` Fusion priority:** during highway roadworks (`90 FUS → 70 CAM → 50 CAM → 40 CAM → 90 FUS`), real camera signs (`src=CAM`) overrode injected `FUS` limits when lower. Observed behavior on SW `0050`, not a formal safety guarantee.
- **`addSign=4` (clock icon):** reproduced with `ctry=172 cat=0 beb=0 spd=4 typ=0` (`TSDSign2=60 add=4`).
- **No-overtaking (`ovb=1`):** did not display a no-overtaking icon on `A5` SW `0050` and disrupted simultaneous HUD+VC output (`HUD_ONLY` → `NO_SIGN`).
- **`20` and `5 km/h`:** 3 sweeps totaling 112 combinations (`typ=0..2`, `segk=1`, `gzus=1..2`, `a1id=0..17`, `a1off=5`, `a2=0/0`, `attrs=0`, and country codes for `cidx=23`) produced only `30/40/50/60/70` (and `60 add=4`). This rules out those tested combinations on SW `0050`, without proving `20` or `5 km/h` is impossible via other inputs or firmware versions.

## Earlier prototype (replaced)

An initial prototype (Dec 28) captured the CarPlay Dashboard on a Mac, ran Tesseract OCR, and rendered a custom badge over the Virtual Cockpit video plane (`AltScreen`). Moving from full frame to the top strip reduced median publish interval from `4.1 s` to `1.9 s`, but the ETA/telemetry card competed for the same graphic slot. That path was superseded by the autonomous `5F` stack above.

## Verification note and limitations

- Original vehicle logs are omitted for privacy, so independent reproduction of every drive observation is not possible from this repository alone.
- `TSDSign1` Java log entries, visual HUD observation, and instrumented end-to-end latency are distinct evidence levels; synchronized optical HUD video with timestamps is not included.
- Retaining the last OCR value across blank frames and `IGNORED 10/20` pauses can leave a **stale** speed limit displayed when the badge disappears or when switching to full-screen Music.
- `digit_templates.h` uses captured masks for `0, 1, 2, 4, 6, 9` and a macOS bold sans-serif fallback for `3, 5, 7, 8`.
- Tested on one vehicle (`P5092` / `MU1329` / `A5` SW `0050`). Standalone OCR tests are not yet bundled.
