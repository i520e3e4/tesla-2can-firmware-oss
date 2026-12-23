# tesla-2can-firmware

Open-source custom firmware (GPL-3.0) for **LilyGO T-2CAN / Tesla-2CAN V2 (ESP32-S3 dual-CAN)**. Built on top of [t2can-universal-unlock](https://github.com/06066060606060/t2can-universal-unlock) (v3.30.3) and [baicyber/t2can-no-reboot](https://github.com/baicyber/t2can-no-reboot), adding **steering wheel heating (`0x294`)** and **rear seat heating (`0x273`)** with live controller feedback, read-only BMS diagnostics, and an exclusive Wi-Fi / BLE control mode.

> ⚠️ **Disclaimer**
> For bench testing, code review, and educational/research use only. This firmware transmits frames directly onto vehicle CAN buses. **Do not use on public roads or where personal injury or property damage could occur.** You are solely responsible for wiring, configuration, testing, and regulatory compliance.
>
> 🔐 **Default Password**: The default Wi-Fi password and BLE authentication passphrase is `12345678`. **Change the Wi-Fi password immediately after first setup** (BLE auth automatically syncs with it).

## Firmware downloads & version comparison

Both releases target **LilyGO T-2CAN (standard) / Tesla-2CAN V2** with an ESP32-S3, 16 MB flash and MCP2515, and include the R3 glovebox/body-action protection fix. T-2CAN-FD (MCP2518) and 3CAN boards are incompatible. The dashboard displays the upstream version `v3.30.3`.

### Differences between v1.0.2 and v1.0.1

| Release | First-boot default | Persistence across reboots | Recommended for |
|---|---|---|---|
| **[v1.0.2 (Latest / Recommended)](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/tag/v1.0.2)** | **STOCK** | **Persists steering wheel `AUTO` only** in NVS (`features/swHeatMode`); selecting `STOCK / OFF / LOW / HIGH` clears AUTO memory so reboots return to **STOCK** (rear seats always boot to **STOCK**) | Everyday use: starts passive until you enable `AUTO` once, remembers `AUTO` across power cycles, and never leaves manual `LOW / HIGH` stuck on |
| **[v1.0.1 (Always-AUTO on boot)](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/tag/v1.0.1)** | **AUTO** | **No NVS persistence**; every reboot resets steering wheel heating back to **AUTO** (rear seats boot to **STOCK**) | Users who want zero-config always-AUTO steering wheel heating on every power-up |

### Direct downloads

| Release | Full flash (16 MiB, first install / recovery) | Web OTA (1.54 MiB, compatible layout) | Checksums |
|---|---|---|---|
| **v1.0.2 (Latest)** | [v1.0.2 Full flash](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.2/tesla-2can-v2-fullflash-16MB.bin) | [v1.0.2 Web OTA](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.2/tesla-2can-v2-ota.bin) | [v1.0.2 SHA256SUMS](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.2/SHA256SUMS.txt) |
| **v1.0.1** | [v1.0.1 Full flash](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.1/tesla-2can-v2-fullflash-16MB.bin) | [v1.0.1 Web OTA](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.1/tesla-2can-v2-ota.bin) | [v1.0.1 SHA256SUMS](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.1/SHA256SUMS.txt) |

- **Full flash image**: Write over USB at `0x0`; overwrites existing settings and pairings.
- **Web OTA image**: Upload only the OTA file in the dashboard's firmware update panel (`v1.0.1` and `v1.0.2` share the same partition layout and can OTA-upgrade directly).
- Verify downloads with the SHA-256 checksum file. For first installation, disconnect the vehicle CAN buses and test on the bench.

## Features

1. **No-reboot `0x331` replay (`tlssc_replay.h`)** — Caches the last patched `0x331` payload and replays it on wake/boot (plus low-latency echo). See [NO_REBOOT.md](NO_REBOOT.md).
2. **Read-only BMS health monitor (`bms_monitor.h` + `/bms`)** — Passive decoding of `0x132 / 0x292 / 0x332 / 0x352 / 0x392 / 0x3D2` (full/BOL kWh, SOC, cell delta, min/max cell voltage & temps).
3. **Exclusive Wi-Fi / BLE mode (`ble_radio_mode.h` + [web/T2CAN-BLE-Bluefy.html](web/T2CAN-BLE-Bluefy.html))** — Low-power BLE-only mode with 128-bit random nonce + SHA-256 challenge-response authentication (no plaintext password over the air; hold `BOOT` / `GPIO0` for 2 s to force Wi-Fi recovery).
4. **Steering wheel (`0x294`) & rear seat (`0x273`) heating**
   - Steering wheel: `STOCK / OFF / AUTO (0xC3) / LOW (0xC5) / HIGH (0xCD)`.
   - Rear seats (L / C / R independently + All shortcuts): `STOCK / OFF / L1 / L2 / L3`.
   - The `200 ms` keepalive uses fresh stock frames for `0x294` (level, 3 s expiry) and `0x7FF mux2` (heater enable flags, 5 s expiry).
   - `0x3B3` carries both the glovebox request (bit 0) and steering wheel heat request (bit 33). Manual levels only follow live frames. AUTO follows a qualifying frame immediately. While it is less than 500 ms old, each shared 200 ms tick submits eligible frames in the order `0x7FF mux2`, `0x294`, `0x3B3`. A live follow in the same millisecond skips the duplicate `0x3B3` refresh. A glovebox, trunk or alarm request, wrong frame length, an already enabled request or a mode change invalidates the previous template.
   - Window, tailgate close and light flash requests on `0x294`, and momentary actions such as lock, unlock and trunk requests on `0x273`, invalidate the corresponding heater template. No follow-up, keepalive or mode change can reuse it before a fresh idle frame arrives.
   - `0x343 VCRIGHT_status` reports target duty cycle (`0–100%`) and `0x243 mux3` reports heater level. Neither measures wheel temperature.
   - On first boot (or after factory / NVS reset), both steering wheel and rear seat heating default to **STOCK**. Only steering wheel **AUTO** is persisted in NVS (`features/swHeatMode`, written only when entering or leaving AUTO) and restored after reboot; all other steering wheel modes (`STOCK / OFF / LOW / HIGH`) and rear seats revert to **STOCK** on reboot. The vehicle regulates automatic heat based on cabin temperature.

## Build & CI

Published binaries are available from [GitHub Releases](https://github.com/szkeyang/tesla-2can-firmware-oss/releases). [GitHub Actions](.github/workflows/build.yml) runs selected C++ and Python host tests and builds both images. Temporary Actions artifacts expire after 14 days.

Pinned toolchain: `esp32:esp32@3.3.12` + `autowp/arduino-mcp2515#v1.3.1`. See [docs/2CAN_CUSTOM_NOTES.md](docs/2CAN_CUSTOM_NOTES.md) for pinout details.

## Support

If this project has been useful to you, you can optionally support its maintenance through [Ko-fi](https://ko-fi.com/szkeyang). Ko-fi offers one-time and monthly support.

## License & Credits

The firmware is licensed under **GNU General Public License v3.0** ([LICENSE.txt](LICENSE.txt)). The Geist and Geist Mono fonts use the [SIL Open Font License 1.1](fonts/OFL.txt).

- Upstream base: [06066060606060/t2can-universal-unlock](https://github.com/06066060606060/t2can-universal-unlock)
- No-reboot `0x331` replay base: [baicyber/t2can-no-reboot](https://github.com/baicyber/t2can-no-reboot)
- CAN signal reference: [talas9/tesla-can-signal-db](https://github.com/talas9/tesla-can-signal-db) (MIT)
- `0x7FF mux2` config bit reference: [fengbihe/P4-CAN-nowifi](https://github.com/fengbihe/P4-CAN-nowifi) (GPL-3.0)

---

[中文](README.md) · [Français](README.fr.md)
