# tesla-2can-firmware

面向 **LilyGO T-2CAN / Tesla-2CAN V2（ESP32-S3 双路 CAN）** 的定制开源固件（GPL-3.0）。基于 [t2can-universal-unlock](https://github.com/06066060606060/t2can-universal-unlock)（v3.30.3）与 [baicyber/t2can-no-reboot](https://github.com/baicyber/t2can-no-reboot) 扩展，在原有免重启、BMS 只读监控、Wi-Fi/纯蓝牙互斥模式基础上，新增**方向盘加热（`0x294`）**与**后排三座加热（`0x273`）**控制及实车反馈。

> ⚠️ **安全与免责声明**
> 本项目仅用于台架测试、代码审阅与研究/教育用途。固件会直接向车辆 CAN 总线发送控制帧，**请勿在公共道路或任何可能造成人身/财产风险的场合使用**。测试、接线、配置、法规合规及一切后果由使用者自行承担。
>
> 🔐 **默认密码提醒**：设备默认 Wi-Fi 密码与纯蓝牙鉴权口令均为 `12345678`。**首次使用后请务必在网页端修改 Wi-Fi 密码**（修改后蓝牙鉴权口令会自动同步）。

## 固件下载与版本对比

以下两个正式版均适用于 **LilyGO T-2CAN 普通版 / Tesla-2CAN V2**（ESP32-S3、16 MB Flash、MCP2515），且均包含 R3 手套箱防连响与车身动作避让修复。T-2CAN-FD（MCP2518）和 3CAN 板不兼容。设备界面沿用上游版本号 `v3.30.3`。

### 两个版本的区别

| 版本 | 上电默认行为 | 断电/重启记忆 | 适用人群 |
|---|---|---|---|
| **[v1.0.2（最新推荐）](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/tag/v1.0.2)** | 首次上电默认 **「跟随原厂」** | **仅记忆方向盘「自动」档**；开启自动后重启保持自动，切回原厂 / 关 / 1 档 / 2 档则重启恢复原厂（后排始终重启回原厂） | 日常使用首选：不想刚装上就自动干预，需要时开一次「自动」即可长期保持，手动高档不怕忘关 |
| **[v1.0.1（默认自动版）](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/tag/v1.0.1)** | 每次上电固定默认 **「自动」** | **不写 NVS、不记忆**；无论之前切到什么档位，断电/重启后方向盘一律恢复「自动」（后排默认原厂） | 希望完全免配置、每次通电都固定自动开启方向盘加热的用户 |

### 直接下载

| 版本 | 完整线刷包（16 MiB，新板首次安装 / 恢复） | 网页 OTA 升级包（1.54 MiB，分区兼容升级） | SHA-256 校验 |
|---|---|---|---|
| **v1.0.2（最新）** | [v1.0.2 完整线刷包](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.2/tesla-2can-v2-fullflash-16MB.bin) | [v1.0.2 网页 OTA 包](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.2/tesla-2can-v2-ota.bin) | [v1.0.2 SHA256SUMS](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.2/SHA256SUMS.txt) |
| **v1.0.1** | [v1.0.1 完整线刷包](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.1/tesla-2can-v2-fullflash-16MB.bin) | [v1.0.1 网页 OTA 包](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.1/tesla-2can-v2-ota.bin) | [v1.0.1 SHA256SUMS](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.1/SHA256SUMS.txt) |

- **完整线刷包**：通过 USB 从地址 `0x0` 写入整片镜像，会覆盖原有设置和配对记录。
- **网页 OTA 包**：在设备网页的「固件更新」中上传，保留现有 Wi-Fi、车型和蓝牙配置（`v1.0.1` 与 `v1.0.2` 分区兼容，可互刷 OTA；请勿在网页上传 16 MiB 整片镜像）。
- 首次安装请先断开车辆 CAN，核对 SHA-256 并完成台架检查后再按[快速上手](#硬件与快速上手)配置设备。

## 主要功能

1. **免重启 `0x331` 补发（`tlssc_replay.h`）**
   - 缓存上次成功补丁的 `0x331` 载荷，上电/休眠唤醒后开窗 60 秒以 10 Hz 主动补发，并支持原厂 `0x331` 零延迟回发与冷启动首帧抢发。
   - 详细设计与边界见 [NO_REBOOT.md](NO_REBOOT.md)。
2. **只读 BMS 电池健康体检（`bms_monitor.h` + `/bms`）**
   - 仅监听解码 `0x132 / 0x292 / 0x332 / 0x352 / 0x392 / 0x3D2`，展示满充/出厂容量、SOC、电芯压差、最高/最低单体电压与温度。绝不向总线发帧、不写 Flash。
3. **Wi-Fi / 纯蓝牙互斥省电模式（`ble_radio_mode.h` + [web/T2CAN-BLE-Bluefy.html](web/T2CAN-BLE-Bluefy.html)）**
   - 一键切入纯蓝牙控制模式（关闭 Wi-Fi 省电低发热），适配 iPhone Bluefy 及小程序。
   - 采用 128-bit 随机 Nonce + SHA-256 动态挑战鉴权（空中不传明文密码、单连接独占、连错 5 次锁定 60 秒）。
   - **硬件兜底**：长按板载 `BOOT`（`GPIO0`）2 秒强制切回 Wi-Fi 模式。
4. **方向盘加热（`0x294`）与后排三座加热（`0x273`）**
   - 基于公开 DBC 信号独立实现（`steering_wheel_heat_*.h` / `rear_seat_heat_*.h`），支持网页与 BLE 双端控制：
     - **方向盘加热**：原厂 / 关 / 自动（`0xC3`，由车辆按需调节）/ 1 档（`0xC5`）/ 2 档（`0xCD`）；
     - **后排三座加热**：左 / 中 / 右独立 原厂 / 关 / 1 档 / 2 档 / 3 档，以及一键全开 3 档 / 全关 / 全原厂。
   - 方向盘加热档位（`0x294`）和加热使能（`0x7FF mux2`，方向盘 bit33、后排 bit10）按需每 `200 ms` 保活。
   - `0x3B3` 同时携带手套箱请求（bit0）和方向盘加热请求（bit33）。手动档仅跟发。自动档收到符合条件的原车帧会立即跟发。缓存未满 500 ms 时，在共同的 200 ms 定时周期内按需依次提交 `0x7FF mux2`、`0x294`、`0x3B3`。同一毫秒已经跟发的 `0x3B3` 不再重复提交。收到手套箱、尾门、警报请求、长度异常帧或原车已使能帧就立即停用旧模板，等待下一条符合条件的原车帧。切换模式也会取消旧模板。
   - `0x294` 遇到关尾门、车窗操作、闪灯或大灯脉冲请求时，`0x273` 遇到锁车、解锁、前备箱、尾门等瞬时动作时，加热逻辑跳过对应帧并立即停用旧模板。切换档位和切回原厂也要等到新的安全帧才能补发。
   - **反馈**：`0x343` 是车辆报告的加热目标占空比，`0x243 mux3` 是档位状态。两者均不能直接测量温度。网页模式下的 `/api/steering-heat/status` 提供本次启动自动档定时补发成功数 `auto3b3TxOk`、距上条反馈的毫秒数 `vc343AgeMs`，以及当前模式下有效和非零目标占空比样本数 `vc343Samples`、`vc343Nonzero`。真正换档才清空样本，原始值大于 100 不参与计数。
   - **上电与记忆行为（重要）**：首次上电（或恢复出厂/重置 NVS 后），方向盘与后排座椅加热均默认 **「跟随原厂」**。之后仅方向盘 **「自动」** 档会写入 NVS（`features/swHeatMode`）并在断电/重启后保持，切换为原厂 / 关 / 1 档 / 2 档时重启均恢复 **「跟随原厂」**（仅进出自动档时写一次 NVS）；后排座椅加热不写 NVS，重启后仍默认「跟随原厂」。根据[特斯拉 Model 3 手册](https://www.tesla.cn/ownersmanual/2017_2023_model3/zh_cn/GUID-4F3599A1-20D9-4A49-B4A0-5261F957C096.html)，原车自动加热取决于驾驶室温度。收不到原车更新时，`0x294` 和 `0x273` 的缓存有效期为 3 秒，`0x7FF mux2` 为 5 秒。

## 硬件与快速上手

- **硬件**：LilyGO T-2CAN / Tesla-2CAN V2（ESP32-S3，16 MB Flash）
  - CAN A（MCP2515 SPI2，16 MHz 晶振）：`SCK=12, MOSI=11, MISO=13, CS=10, RST=9`（标准 3/Y 为 Body 车身总线）
  - CAN B（原生 TWAI）：`TX=7, RX=6`（标准 3/Y 为 Chassis 底盘总线）
  - BOOT 按键：`GPIO0`（长按 2 秒切回 Wi-Fi）
- **使用步骤**：
  1. 上电后连接 Wi-Fi 热点 `T2CAN-****`（默认密码 `12345678`），打开 `http://192.168.4.1`；
  2. 首次使用先选择对应车型拓扑并**修改默认 Wi-Fi 密码**；
  3. 若接线不需要，请移除板载 `120 Ω` 终端电阻。

## 编译与 CI

发布版固件保存在 [GitHub Releases](https://github.com/szkeyang/tesla-2can-firmware-oss/releases)。[GitHub Actions](.github/workflows/build.yml) 在推送到 `main`、`feat/**`、`fix/**` 或向 `main` 提交 PR 时运行指定的 C++ 和 Python 宿主机测试，并编译两种镜像。Actions 临时构建产物保留 14 天。

固定工具链：`esp32:esp32@3.3.12` + `autowp/arduino-mcp2515#v1.3.1`（详见 [docs/2CAN_CUSTOM_NOTES.md](docs/2CAN_CUSTOM_NOTES.md)）。

## BLE 控制台协议概要

- Service UUID：`6e400001-b5a3-f393-e0a9-e50e24dcca9e`
- Write (RX)：`6e400002-b5a3-f393-e0a9-e50e24dcca9e`
- Notify (TX)：`6e400003-b5a3-f393-e0a9-e50e24dcca9e`（无 READ，需订阅 Notify 并按 `\n` 重组）
- 认证流程：发送 `HELLO` → 收到 `{"auth":0,"nonce":"..."}` → 发送 `AUTH=<sha256_hex(nonce + ":" + password)>`（Android 请先调用 `setBLEMTU(256)`）。
- 常用指令：`STATUS`、`SWHEAT=0..4`、`RSEAT=<L|C|R|ALL>:<S|0|1|2|3>`、`ALC=0|1`、`BLINK=0|1`、`TLSSC=0|1`、`HW3=0|1`、`RESTORE=0|1`、`WIFI_ONCE`、`WIFI`、`REBOOT`。

## 致谢与授权

固件遵循 **GNU General Public License v3.0**（见 [LICENSE.txt](LICENSE.txt)）。Geist 和 Geist Mono 字体采用 [SIL Open Font License 1.1](fonts/OFL.txt)。

- 上游固件基线：[06066060606060/t2can-universal-unlock](https://github.com/06066060606060/t2can-universal-unlock)
- 免重启 `0x331` 补发基线：[baicyber/t2can-no-reboot](https://github.com/baicyber/t2can-no-reboot)
- CAN 信号定义参考：[talas9/tesla-can-signal-db](https://github.com/talas9/tesla-can-signal-db)（MIT）
- `0x7FF mux2` 配置位参考：[fengbihe/P4-CAN-nowifi](https://github.com/fengbihe/P4-CAN-nowifi)（GPL-3.0）

## 赞赏支持

如果这个项目帮到了你，欢迎自愿赞赏支持后续维护。

- 🇨🇳 国内用户可以微信扫码赞赏。
- 🌍 海外用户可以通过 [Ko-fi](https://ko-fi.com/szkeyang) 一次性支持，也可以选择按月支持。

<img src="docs/support/wechat-reward-code.jpg" width="320" alt="微信赞赏码">

---

[English](README.en.md) · [Français](README.fr.md)
