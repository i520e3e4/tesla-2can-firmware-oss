# TLSSC 0x331 补发（no-reboot）说明

本仓库基于上游 [06066060606060/t2can-universal-unlock](https://github.com/06066060606060/t2can-universal-unlock) v3.30.3（commit `7463e08`），**只加入「0x331 补发」这一项免重启功能**，没有加入任何其他功能（无灯光、无自动换挡、无 CAN 改针脚等）。

## 它解决什么

上游的 TLSSC Restore 是「车发一帧 0x331、我们改一帧」的旁路改写：收到车自己的 `0x331 DAS_autopilotConfig`，把 byte0 低 6 位改成 `0x1B`（SELF_DRIVING）再补发。但车机（MCU）只在自己启动时读一次 DAS 配置并锁存：**如果那一刻总线上还没有被改过的 0x331，车机就锁存「封禁」，必须人工重启车机重读** —— 这就是每轮上电 / 休眠唤醒都要捅一次的根因。

本版增加一个独立模块 `tlssc_replay.h`：把上次成功补丁过的 0x331 载荷缓存到 NVS，上电后开 60 秒窗口以 10 Hz 主动补发，**不等车先发**。车机启动读配置的任何时刻，总线上都已经有 SELF_DRIVING 的 0x331。车自己开始发 0x331（2 秒内有新鲜帧）就立即停手，回到原厂跟随模式。

## 加了什么（仅此一项）

新增文件 `tlssc_replay.h`，改动 3 处接线，核心安全设计：

1. **单次持锁发送**：一次拿 TX 屏障锁完成「读 epoch → 判屏障 → `twai_transmit`」，消除旧路径两次拿锁之间的 epoch 竞态（rebootfix）。
2. **屏障只要求 VH fresh**：0x331 只在 CAN B(VH) 上发；旧版要求 CAN A 也 fresh，冷启动 CAN A 晚到会让整个补发窗口被拒。
3. **休眠唤醒重新开窗**：0x331 消失超过 15 秒后重现，重新开窗补发，覆盖车机休眠唤醒后重读配置的场景。
4. **Model Y L 门控**：YL 车型不缓存、不补发（该模型路由未验证）。
5. **CAN 任务不写 flash**：NVS 落盘只由 Web 任务在状态轮询时做，避免关键窗口被擦写阻塞。
6. **有缓存才发**：首次使用（无缓存帧）什么都不发，不做无依据的合成帧。

所有行为由 `tlssc_replay.h` 顶部的编译开关控制，设 `TLS_NR_REBOOTFIX = false` / `TLS_NR_VH_ONLY_BARRIER = false` 可恢复旧行为做 A/B 对比。

模块默认随 `bannedCar + tlsscRestoreEnabled`（被封车辆 + TLSSC Restore）自动生效，无需额外开关。

## 诊断

`GET /api/tlssc-replay/status` 返回补发状态（是否激活、缓存是否有效、`replayOk/replayFail`、`gateReject` 屏障拒绝、`queueBusy` 队列满、`yielded` 车端让位、`wakeRearms` 唤醒重新开窗次数等）。

## 下载

`dist/` 下四个成品（英文 / 中文界面，OTA / 完整线刷）：

| 文件 | 用途 |
|---|---|
| `T2CAN-no-reboot-v3.30.3-{en,zh}-ota.bin` | 网页上传升级，只写 app 分区，失败可回滚 |
| `T2CAN-no-reboot-v3.30.3-{en,zh}-full.bin` | 完整线刷（16 MB 整片），首次烧录或救砖 |

SHA-256 见 `dist/manifest.json`。

> **16 MB Flash**：完整包适用于 16 MB Flash 的 Lilygo T2CAN；日常升级用 OTA 包。

## 编译

需要 Arduino CLI + esp32 core 3.3.12 + `autowp/arduino-mcp2515` 库（`mcp2515.h`）：

```bash
powershell -File Compile-T2CAN-Variants.ps1 -ArduinoCli <arduino-cli.exe> -Python <python.exe>
```

脚本会为英文 / 中文各生成一份 OTA + full，输出到 `Final-Build/`。

## 来源与授权

基于上游 [t2can-universal-unlock](https://github.com/06066060606060/t2can-universal-unlock)，保留其 LICENSE 与免责声明。本仓库仅分发成品与本次改动的源码，供研究 / 教育用途。
