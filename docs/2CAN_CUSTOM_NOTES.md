# Tesla-2CAN V2 定制固件说明

本仓库保存已在 **Tesla-2CAN V2 / LilyGO T-2CAN（ESP32-S3 双路 CAN）** 上实车验证稳定的定制固件源码，与三路 CAN + UPS 仓库 `tesla-3can-firmware` 独立维护。

## 1. 基线与定制特性

- **上游基线**：`baicyber/t2can-no-reboot`（`v3.30.3`，commit `689b80d`）
- **定制增强（2026-12-11 实车验证版）**：
  1. **免重启 `0x331` 补发优化（`tlssc_replay.h`）**：针对 300.12 固件增加 `<0.1 ms` 原厂 `0x331` 零延迟回发（`tlsNrFastEcho331`）与冷启动首帧抢发，保留 `canTxBarrierMutex` 单次持锁屏障与 NVS 载荷缓存。
  2. **电池健康体检（`bms_monitor.h` + `/bms` 页面）**：只读解码车端 BMS 满充/出厂容量、SOC、电芯压差、最高/最低单体电压与温度。
  3. **Wi-Fi / 纯蓝牙互斥省电模式（`ble_radio_mode.h` + [web/T2CAN-BLE-Bluefy.html](../web/T2CAN-BLE-Bluefy.html)）**：
     - 支持一键切入纯蓝牙控制模式（关闭 Wi-Fi 省电低发热），适配 iPhone Bluefy；
     - 复用 NVS 保存的 Wi-Fi 名称与密码，采用 128-bit 随机 Nonce + SHA-256 挑战鉴权（防明文传输，连续错 5 次锁定 60 秒，单连接独占）；
     - 硬件兜底：长按板载 `BOOT (GPIO0)` 2 秒强制切回 Wi-Fi 模式。
  4. **中文 Web 控制台（根目录 `dashboard_source.html` / `index_html.h`）**：包含上述 BMS 与纯蓝牙模式入口（**切勿用 `zh-CN/` 下的旧模板覆盖根目录 `dashboard_source.html`**）。

## 2. 硬件引脚（LilyGO T-2CAN / V2 共地版）

| 功能 | ESP32-S3 GPIO | 说明 |
|---|---|---|
| CAN-B (原生 TWAI) | `TX = GPIO7`, `RX = GPIO6` | 500 kbps，TJA1051T/3 |
| CAN-A (MCP2515 SPI2) | `SCK = 12`, `MOSI = 11`, `MISO = 13`, `CS = 10`, `RST = 9` | `16 MHz` 晶振（`MCP_16MHZ`） |
| BOOT 按键 | `GPIO0` | 长按 2 秒切回 Wi-Fi |
| USB-C | `D- = GPIO19`, `D+ = GPIO20` | Hardware CDC (`USBMode=hwcdc, CDCOnBoot=cdc`) |

## 3. 编译与获取固件包

- 从 [README 下载区](../README.md#固件下载) 选择对应的固件包。各版本的镜像、校验文件和对应源码见 [GitHub Releases](https://github.com/szkeyang/tesla-2can-firmware-oss/releases)。
- 新板或恢复使用 `tesla-2can-v2-fullflash-16MB.bin`。已有兼容分区的设备可在网页「固件更新」中上传 `tesla-2can-v2-ota.bin`。
- [GitHub Actions](../.github/workflows/build.yml) 运行宿主机测试并编译两种镜像，临时构建产物保留 14 天。
- 固定工具链：`esp32:esp32@3.3.12` + `autowp/arduino-mcp2515#v1.3.1`。
