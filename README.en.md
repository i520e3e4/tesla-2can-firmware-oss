# tesla-2can-firmware

Open-source custom firmware (GPL-3.0) for **LilyGO T-2CAN / Tesla-2CAN V2 (ESP32-S3 dual-CAN)**. Built on top of [t2can-universal-unlock](https://github.com/06066060606060/t2can-universal-unlock) (v3.30.3) and [baicyber/t2can-no-reboot](https://github.com/baicyber/t2can-no-reboot), adding **steering wheel heating** and **rear seat heating**, read-only BMS diagnostics, and an exclusive Wi-Fi / BLE control mode.

> ⚠️ **Disclaimer**
> For bench testing, code review, and educational/research use only. This firmware transmits frames directly onto vehicle CAN buses. **Do not use on public roads or where personal injury or property damage could occur.** You are solely responsible for wiring, configuration, testing, and regulatory compliance.
>
> 🔐 **Default Password**: The default Wi-Fi password and BLE authentication passphrase is `12345678`. **Change the Wi-Fi password immediately after first setup** (BLE auth automatically syncs with it).

## 📱 Companion WeChat Mini Program

In BLE-only mode, scan the code below or search **`陈年老冰的车辆`** in WeChat to connect directly over BLE (no Wi-Fi switching or third-party BLE browser required — works on iOS & Android for steering wheel / rear seat heating, battery preheat, and one-tap Wi-Fi toggle).

<img src="docs/support/wechat-miniprogram-code.jpg" width="200" alt="WeChat Mini Program: 陈年老冰的车辆">

## Supported boards & firmware downloads

Check your board model before downloading. **Do not cross-flash firmware between boards — their pinouts are incompatible.**

| Board | MCU & CAN controller | Filename prefix | Status |
|---|---|---|---|
| **LilyGO T-2CAN (standard) / Tesla-2CAN V2** | ESP32-S3 + MCP2515 (16 MHz) | `LilyGO-T2CAN-V2-...` (legacy `v1.0.1`–`v1.0.3`: `tesla-2can-v2-...`) | **Released (recommended: `v1.0.4`)** |
| **Waveshare ESP32-S3-CAN-2CH** | ESP32-S3R8 + XL2515 (16 MHz) | `Waveshare-2CAN-...` | **Preview release in `v1.0.4`** (remove 120 Ω jumpers before connecting to car CAN) |

- **Incompatible boards**: T-2CAN-FD (MCP2518) and 3CAN boards are not supported. The dashboard displays the upstream version `v3.30.3`.
- **OTA wrong-board protection**: Starting with `v1.0.4`, builds include a built-in hardware marker check during Web OTA and automatically reject firmware built for another board before committing to flash. Always double-check the filename prefix when flashing a full 16 MB image over USB.

### Release differences

| Release | First-boot default | Persistence across reboots | Recommended for |
|---|---|---|---|
| **[v1.0.4 (Latest / Recommended)](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/tag/v1.0.4)** | **STOCK** | **Persists steering wheel `AUTO` only**; rear seats always boot to **STOCK** | Recommended: Waveshare 2CAN preview support, OTA board-type anti-brick guard, clear filenames & WeChat Mini Program hint |
| **[v1.0.3](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/tag/v1.0.3)** | **STOCK** | **Persists steering wheel `AUTO` only**; rear seats always boot to **STOCK** | Previous release (LilyGO T-2CAN V2 only; OTA upgrade to `v1.0.4` recommended) |
| **[v1.0.2](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/tag/v1.0.2)** | **STOCK** | **Persists steering wheel `AUTO` only**; rear seats always boot to **STOCK** | Legacy release (upgrade to `v1.0.4` recommended) |
| **[v1.0.1 (Always-AUTO on boot)](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/tag/v1.0.1)** | **AUTO** | **No NVS persistence**; every reboot resets steering wheel heating back to **AUTO** (rear seats boot to **STOCK**) | Users who want zero-config always-AUTO steering wheel heating on every power-up |

### Direct downloads

| Release / Board | Full flash (16 MiB, first install / recovery) | Web OTA (~1.55 MiB, compatible layout) | Checksums |
|---|---|---|---|
| **v1.0.4 · LilyGO T-2CAN V2 (Latest)** | [LilyGO v1.0.4 Full flash](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.4/LilyGO-T2CAN-V2-v1.0.4-FULL-16MB.bin) | [LilyGO v1.0.4 Web OTA](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.4/LilyGO-T2CAN-V2-v1.0.4-OTA.bin) | [v1.0.4 SHA256SUMS](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.4/SHA256SUMS.txt) |
| **v1.0.4 · Waveshare 2CAN (Preview)** | [Waveshare v1.0.4 Full flash](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.4/Waveshare-2CAN-v1.0.4-FULL-16MB.bin) | [Waveshare v1.0.4 Web OTA](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.4/Waveshare-2CAN-v1.0.4-OTA.bin) | [v1.0.4 SHA256SUMS](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.4/SHA256SUMS.txt) |
| **v1.0.3 · LilyGO T-2CAN V2** | [v1.0.3 Full flash](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.3/tesla-2can-v2-fullflash-16MB.bin) | [v1.0.3 Web OTA](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.3/tesla-2can-v2-ota.bin) | [v1.0.3 SHA256SUMS](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.3/SHA256SUMS.txt) |
| **v1.0.2 · LilyGO T-2CAN V2** | [v1.0.2 Full flash](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.2/tesla-2can-v2-fullflash-16MB.bin) | [v1.0.2 Web OTA](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.2/tesla-2can-v2-ota.bin) | [v1.0.2 SHA256SUMS](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.2/SHA256SUMS.txt) |
| **v1.0.1 · LilyGO T-2CAN V2** | [v1.0.1 Full flash](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.1/tesla-2can-v2-fullflash-16MB.bin) | [v1.0.1 Web OTA](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.1/tesla-2can-v2-ota.bin) | [v1.0.1 SHA256SUMS](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.1/SHA256SUMS.txt) |

- **Full flash image**: Write over USB at `0x0`; overwrites existing settings and pairings.
- **Web OTA image**: Upload only the OTA file in the dashboard's firmware update panel (LilyGO T-2CAN V2 `v1.0.1`–`v1.0.4` share the same partition layout and can OTA-upgrade directly).
- Verify downloads with the SHA-256 checksum file. For first installation, disconnect the vehicle CAN buses and test on the bench.

## Features

1. **No-reboot `0x331` replay (`tlssc_replay.h`)** — Caches the last patched `0x331` payload and replays it on wake/boot (plus low-latency echo). See [NO_REBOOT.md](NO_REBOOT.md).
2. **Read-only BMS health monitor (`bms_monitor.h` + `/bms`)** — Passive decoding of `0x132 / 0x292 / 0x332 / 0x352 / 0x392 / 0x3D2` (full/BOL kWh, SOC, cell delta, min/max cell voltage & temps).
3. **Exclusive Wi-Fi / BLE mode (`ble_radio_mode.h` + [web/T2CAN-BLE-Bluefy.html](web/T2CAN-BLE-Bluefy.html))** — Low-power BLE-only mode with 128-bit random nonce + SHA-256 challenge-response authentication (no plaintext password over the air; hold `BOOT` / `GPIO0` for 2 s to force Wi-Fi recovery).
4. **Steering wheel & rear seat heating**
   - Steering wheel: `STOCK / OFF / AUTO / LOW / HIGH` (Web & BLE control).
   - Rear seats (L / C / R independently + All shortcuts): `STOCK / OFF / L1 / L2 / L3`.
   - **Body-action protection**: Automatically yields to live vehicle actions such as glovebox, windows, trunks, door locks, and light commands.
   - **Power-on & memory**: On first boot (or after factory / NVS reset), both steering wheel and rear seat heating default to **STOCK**. Only steering wheel **AUTO** is persisted in NVS and restored after reboot; all other steering wheel modes (`STOCK / OFF / LOW / HIGH`) and rear seats revert to **STOCK** on reboot. The vehicle regulates automatic heat based on cabin temperature.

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
- Heating config reference: [fengbihe/P4-CAN-nowifi](https://github.com/fengbihe/P4-CAN-nowifi) (GPL-3.0)

---

[中文](README.md) · [Français](README.fr.md)
