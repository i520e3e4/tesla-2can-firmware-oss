// ─────────────────────────────────────────────────────────────
// TLSSC 0x331 补发（no-reboot）—— t2can 移植版
//
// 解决的问题
// ----------
// TLSSC Restore（vehicle_logic.h 的 doInjectTlsscRestore）只做「车发一帧、
// 我们改一帧」的旁路改写：收到车自己发的 0x331 DAS_autopilotConfig，把
// byte0 低 6 位改成 0x1B（SELF_DRIVING）再补发一份改过的。
//
// 但车机（MCU）只在自己启动时读一次 DAS 配置并锁存：若那一刻总线上还没有
// 被改过的 0x331，车机就锁存「封禁」，必须人工重启车机让它重读 —— 这就是
// 每轮上电/休眠唤醒都要捅一次的根因。
//
// 本模块做的事（与 P4 版 feifan_eap_norestart.h 一致，去掉 P4 专有依赖）：
//   1) 把「上一次成功补丁过的 0x331 载荷」缓存到 NVS（每上电周期最多写一次）。
//   2) 每次上电（CAN B 就绪）后开 60 秒窗口，10 Hz 把缓存帧补发回总线——
//      不等车先发。车机启动读配置时总线上已经有 SELF_DRIVING 的 0x331。
//   3) 车自己开始发 0x331（2 秒内有新鲜帧）立刻停手，回到原厂跟随模式。
//   4) 车辆休眠唤醒（0x331 长时间消失后重现）重新开窗，覆盖车机重读场景。
//
// 安全边界
// --------
//   · 只在「被封车辆 bannedCar + TLSSC 恢复 tlsscRestoreEnabled」都开时动作。
//   · 只走 CAN B（chassis / VH），与 0x331 原生路由一致。
//   · 单次持锁完成「读 epoch → 判屏障 → 发送」，消除两次拿锁的 epoch 竞态
//     （rebootfix 核心）；设 TLS_NR_REBOOTFIX=false 恢复旧行为做 A/B。
//   · 屏障只要求 VH fresh：0x331 只在 CAN B 上发，冷启动 CAN A 晚到不会
//     再让整个窗口被拒。设 TLS_NR_VH_ONLY_BARRIER=false 恢复双新鲜。
//   · Model Y L 不缓存、不补发（该模型 0x331 路由未验证）。
//   · CAN 任务绝不写 flash：NVS 落盘只由 Web 任务在状态轮询时做。
//   · 无缓存帧（首次使用）什么都不发，不做无依据的合成帧。
//   · 所有发送失败只计数，不阻断 CAN 任务。
//
// 本 t2can 版相对 P4 版去掉：独立开关/NVS 开关 key（默认随 TLSSC restore
// 开启）、灯光优先级让路（t2can 无灯光功能）、p4CanSendB（改用持锁 twai）。
// ─────────────────────────────────────────────────────────────
#pragma once

#define TLS_NR_NS      "t2can"     // NVS 命名空间
#define TLS_NR_KEY_HEX "331replay" // 缓存的 0x331 载荷（8 字节 hex）

#define TLS_NR_WINDOW_MS      60000u  // 每次上电/唤醒的补发窗口
#define TLS_NR_PERIOD_MS        100u  // 补发周期 = 10 Hz
#define TLS_NR_MAX_FRAMES       600u  // 单次窗口最多补发帧数
#define TLS_NR_STOCK_FRESH_MS  2000u  // 车自己在发：2 秒内有帧就让位（不与原厂帧高频碰撞）
#define TLS_NR_WAKE_GAP_MS    15000u  // 0x331 消失超过此值视为休眠唤醒

// rebootfix 总开关（默认开）。false 恢复旧两次拿锁 + 双新鲜屏障，做 A/B 对比。
static constexpr bool TLS_NR_REBOOTFIX = true;
static constexpr bool TLS_NR_VH_ONLY_BARRIER = true;
static constexpr uint8_t TLS_NR_TX_MASK =
    TLS_NR_VH_ONLY_BARRIER ? CAN_TX_FRESH_VH : CAN_TX_FRESH_BOTH;

// CAN 任务写缓存、Web 任务读缓存并落盘；短临界区取快照避免半更新帧。
static portMUX_TYPE tlsNrMux = portMUX_INITIALIZER_UNLOCKED;

static uint8_t tlsNrFrame[8] = {};
static volatile uint8_t tlsNrFrameLen = 0;
static volatile bool tlsNrFrameValid = false;
static volatile bool tlsNrPersisted = false;
static volatile uint32_t tlsNrStockRx = 0;
static volatile uint32_t tlsNrStockMs = 0;
static volatile uint32_t tlsNrReplayOk = 0;
static volatile uint32_t tlsNrReplayFail = 0;
static volatile uint32_t tlsNrReplayBusy = 0;
static volatile uint32_t tlsNrReplaySkip = 0;
static volatile uint32_t tlsNrGateReject = 0;
static volatile uint32_t tlsNrQueueBusy = 0;
static volatile uint32_t tlsNrYielded = 0;
static volatile uint32_t tlsNrFirstReplayMs = 0;
static volatile uint32_t tlsNrLastReplayMs = 0;
static volatile int16_t tlsNrLastErr = 0;
static volatile uint32_t tlsNrArmedMs = 0;
static volatile uint16_t tlsNrBurst = 0;
static volatile uint32_t tlsNrWakeRearms = 0;

// 本模块是否处于工作状态：TLSSC 恢复 + 支持该特性 + CHASSIS 拓扑（去掉已废弃的 bannedCar 门控）。
static inline bool tlsNrActive() {
  return tlsscRestoreEnabled &&
         activeProfileTlsscRestoreSupported() && activeCanBIsChassis();
}

// ── NVS ───────────────────────────────────────────────────────
static void tlsNrLoad() {
  Preferences p;
  if (!p.begin(TLS_NR_NS, true)) return;
  String hex = p.getString(TLS_NR_KEY_HEX, "");
  p.end();

  const size_t hexLen = hex.length();
  if (hexLen >= 2u && hexLen <= 16u && (hexLen % 2u) == 0u) {
    const uint8_t byteLen = (uint8_t)(hexLen / 2u);
    bool ok = true;
    for (uint8_t i = 0; i < byteLen; i++) {
      const char hi = hex[i * 2], lo = hex[i * 2 + 1];
      auto nib = [](char c) -> int8_t {
        if (c >= '0' && c <= '9') return (int8_t)(c - '0');
        if (c >= 'a' && c <= 'f') return (int8_t)(c - 'a' + 10);
        if (c >= 'A' && c <= 'F') return (int8_t)(c - 'A' + 10);
        return -1;
      };
      const int8_t a = nib(hi), b = nib(lo);
      if (a < 0 || b < 0) { ok = false; break; }
      tlsNrFrame[i] = (uint8_t)((a << 4) | b);
    }
    // 只接受已打过 SELF_DRIVING 补丁的载荷（支持 1..8 字节，修复 DLC=6 无法加载的问题）。
    if (ok && (tlsNrFrame[0] & 0x3FU) == 0x1BU) {
      tlsNrFrameLen = byteLen;
      tlsNrFrameValid = true;
    }
  }
  tlsNrPersisted = tlsNrFrameValid;  // 已从 NVS 读回，本轮不必再写
}

// 每上电周期最多写一次；只允许 Web 任务调用，CAN 任务绝不写 flash。
static void tlsNrPersistFrame() {
  if (tlsNrPersisted || !tlsNrFrameValid) return;
  uint8_t frame[8] = {};
  uint8_t len = 0;
  portENTER_CRITICAL(&tlsNrMux);
  if (tlsNrPersisted || !tlsNrFrameValid) { portEXIT_CRITICAL(&tlsNrMux); return; }
  len = tlsNrFrameLen > 8 ? 8 : tlsNrFrameLen;
  memcpy(frame, tlsNrFrame, 8);
  portEXIT_CRITICAL(&tlsNrMux);
  char hex[17];
  for (uint8_t i = 0; i < len; i++)
    snprintf(hex + i * 2, 3, "%02X", frame[i]);
  hex[len * 2] = '\0';
  Preferences p;
  if (!p.begin(TLS_NR_NS, false)) return;
  const size_t n = p.putString(TLS_NR_KEY_HEX, hex);
  p.end();
  if (n > 0) tlsNrPersisted = true;
}

// ── 车端 0x331 观察：记录「车确实在自己发」+ 缓存补丁后载荷 ──
// 由 can_runtime.h 的 CAN B 分发在 doInjectTlsscRestore 之后调用。
// 开关关着也缓存（只写 RAM），用户开启 TLSSC restore 时不会白等一轮上电。
static void tlsNrObserve331(const twai_message_t &f) {
  if (f.extd || f.rtr || f.data_length_code < 1) return;
  if (TLS_NR_REBOOTFIX && activeProfileIsYl()) return;  // YL 路由未验证，不缓存
  const uint32_t now = (uint32_t)millis();
  tlsNrStockRx++;
  // 休眠唤醒：0x331 长时间消失后重现 → 车机 MCU 重启并重读 DAS 配置；
  // t2can 设备没断过电，上电窗口早已过期，这里重新开窗。
  if (tlsNrActive() && tlsNrFrameValid && tlsNrStockMs != 0 &&
      (uint32_t)(now - tlsNrStockMs) >= TLS_NR_WAKE_GAP_MS) {
    tlsNrArmedMs = now ? now : 1u;
    tlsNrBurst = 0;
    tlsNrLastReplayMs = 0;
    if (tlsNrWakeRearms != UINT32_MAX) tlsNrWakeRearms++;
  }
  tlsNrStockMs = now;
  // 只缓存要用的形状：byte0 高 2 位保留、低 6 位强制 SELF_DRIVING。
  uint8_t patched[8] = {};
  const uint8_t n = f.data_length_code > 8 ? 8 : f.data_length_code;
  for (uint8_t i = 0; i < n; i++) patched[i] = f.data[i];
  patched[0] = (uint8_t)((patched[0] & 0xC0U) | 0x1BU);
  bool changed = (tlsNrFrameLen != n) || !tlsNrFrameValid;
  for (uint8_t i = 0; i < n && !changed; i++)
    if (tlsNrFrame[i] != patched[i]) changed = true;
  if (changed) {
    portENTER_CRITICAL(&tlsNrMux);
    for (uint8_t i = 0; i < n; i++) tlsNrFrame[i] = patched[i];
    tlsNrFrameLen = n;
    tlsNrFrameValid = true;
    portEXIT_CRITICAL(&tlsNrMux);
    // RX 热路径绝不写 flash；落盘由 Web 任务 tlsNrStatusJson() 完成。
  }
}

// ── 持锁发送：一次拿锁完成「读 epoch → 判屏障 → twai_transmit」────
// 不复用 canTxTwaiTransmit（它内部会再拿一次锁，导致二次拿锁竞态）。
// 调用前必须已持有 canTxBarrierMutex。
static esp_err_t tlsNrTransmitLocked(const twai_message_t *msg) {
  const uint32_t epoch = canTxBarrierState.epoch;
  if (!twaiReady ||
      !canTxBarrierAllowsMaskedPure(canTxBarrierState, epoch, TLS_NR_TX_MASK))
    return ESP_ERR_INVALID_STATE;
  return twai_transmit(msg, 0);
}

// ── 超快路径：收到原厂 0x331 后 <0.1ms 立刻紧跟补发 0x1B（300.12 专用）──
static inline void tlsNrFastEcho331(const twai_message_t &src) {
  if (!tlsNrActive() || !twaiReady || canTxAdministrativeHold || canUsbPassive()) return;
  const uint8_t patched0 = (uint8_t)((src.data[0] & 0xC0U) | 0x1BU);
  if (patched0 == src.data[0]) return;
  twai_message_t out = src;
  out.flags = 0;
  out.data[0] = patched0;
  if (!canTxBarrierMutex || xSemaphoreTake(canTxBarrierMutex, 0) != pdTRUE) {
    tlsNrReplayBusy++;
    return;
  }
  const esp_err_t err = twai_transmit(&out, 0);
  xSemaphoreGive(canTxBarrierMutex);
  const uint32_t now = (uint32_t)millis();
  tlsNrLastErr = (int16_t)err;
  if (err == ESP_OK) {
    tlsNrReplayOk++;
    tlsNrLastReplayMs = now ? now : 1u;
    if (tlsNrFirstReplayMs == 0) tlsNrFirstReplayMs = tlsNrLastReplayMs;
  } else {
    tlsNrReplayFail++;
  }
}

// ── 周期性补发（温和版：10 Hz / 60s / 600 帧 / 见车端真帧即让位）──
// 仅在上电/唤醒车端尚未发 0x331 时以 10 Hz 抢发；一旦车端开始发 0x331，
// 立刻让位给顶部 <0.1ms 的 tlsNrFastEcho331() 精确 1:1 回发，避免高频碰撞导致弹窗或重启变慢。
static void tlsNrTick() {
  if (!tlsNrActive()) return;
  if (!twaiReady || canTxAdministrativeHold || canUsbPassive()) return;

  const uint32_t now = (uint32_t)millis();
  if (tlsNrArmedMs == 0) tlsNrArmedMs = now ? now : 1u;
  if ((uint32_t)(now - tlsNrArmedMs) > TLS_NR_WINDOW_MS) return;
  if (tlsNrBurst >= TLS_NR_MAX_FRAMES) return;
  if (!tlsNrFrameValid) { tlsNrReplaySkip++; return; }

  // 车自己在发 0x331 就让位：由 fast-path 零延迟回发覆盖，避免 20 Hz 碰撞弹窗。
  if (tlsNrStockMs && (uint32_t)(now - tlsNrStockMs) < TLS_NR_STOCK_FRESH_MS) {
    tlsNrYielded++;
    return;
  }
  if (tlsNrLastReplayMs && (uint32_t)(now - tlsNrLastReplayMs) < TLS_NR_PERIOD_MS)
    return;
  if (TLS_NR_REBOOTFIX && activeProfileIsYl()) { tlsNrReplaySkip++; return; }

  twai_message_t out = {};
  out.identifier = 0x331;
  out.extd = 0;
  out.rtr = 0;
  out.data_length_code = tlsNrFrameLen;
  for (uint8_t i = 0; i < tlsNrFrameLen; i++) out.data[i] = tlsNrFrame[i];

  esp_err_t err;
  if (TLS_NR_REBOOTFIX) {
    if (!canTxBarrierMutex || xSemaphoreTake(canTxBarrierMutex, 0) != pdTRUE) {
      tlsNrReplayBusy++;
      tlsNrLastErr = (int16_t)ESP_ERR_TIMEOUT;
      return;
    }
    const bool barrierFresh = canTxBarrierAllowsMaskedPure(
        canTxBarrierState, canTxBarrierState.epoch, TLS_NR_TX_MASK);
    if (!barrierFresh) {
      tlsNrGateReject++;
      err = ESP_ERR_INVALID_STATE;
    } else {
      err = tlsNrTransmitLocked(&out);
    }
    xSemaphoreGive(canTxBarrierMutex);
  } else {
    const uint32_t epoch = canTxEpochSnapshot();
    err = canTxTwaiTransmit(&out, epoch);
  }
  tlsNrLastErr = (int16_t)err;
  if (err == ESP_ERR_TIMEOUT) {
    tlsNrReplayBusy++;
    tlsNrQueueBusy++;
    return;
  }
  tlsNrLastReplayMs = now ? now : 1u;
  tlsNrBurst++;
  if (err == ESP_OK) {
    tlsNrReplayOk++;
    if (tlsNrFirstReplayMs == 0) tlsNrFirstReplayMs = tlsNrLastReplayMs;
  } else {
    tlsNrReplayFail++;
  }
}

// ── 状态 JSON（Web 任务调用；顺便完成 NVS 落盘）────────────────
static String tlsNrStatusJson() {
  tlsNrPersistFrame();  // 只在 Web 任务写 flash
  String j = "{";
  j += "\"active\":"; j += tlsNrActive() ? "true" : "false";
  j += ",\"banned\":"; j += bannedCar ? "true" : "false";
  j += ",\"restore\":"; j += tlsscRestoreEnabled ? "true" : "false";
  j += ",\"cacheValid\":"; j += tlsNrFrameValid ? "true" : "false";
  j += ",\"cacheLen\":"; j += String((unsigned)tlsNrFrameLen);
  j += ",\"stockRx\":"; j += String((unsigned long)tlsNrStockRx);
  j += ",\"replayOk\":"; j += String((unsigned long)tlsNrReplayOk);
  j += ",\"replayFail\":"; j += String((unsigned long)tlsNrReplayFail);
  j += ",\"replayBusy\":"; j += String((unsigned long)tlsNrReplayBusy);
  j += ",\"gateReject\":"; j += String((unsigned long)tlsNrGateReject);
  j += ",\"queueBusy\":"; j += String((unsigned long)tlsNrQueueBusy);
  j += ",\"yielded\":"; j += String((unsigned long)tlsNrYielded);
  j += ",\"firstReplayMs\":"; j += String((unsigned long)tlsNrFirstReplayMs);
  j += ",\"txMask\":"; j += String((unsigned)TLS_NR_TX_MASK);
  j += ",\"burst\":"; j += String((unsigned)tlsNrBurst);
  j += ",\"wakeRearms\":"; j += String((unsigned long)tlsNrWakeRearms);
  j += ",\"lastErr\":"; j += String((int)tlsNrLastErr);
  j += ",\"rebootfix\":"; j += TLS_NR_REBOOTFIX ? "true" : "false";
  j += "}";
  return j;
}
