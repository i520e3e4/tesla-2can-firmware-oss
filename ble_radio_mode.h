// ─────────────────────────────────────────────────────────────
// Wi-Fi / BLE 互斥无线模式管理器 + 安全 BLE GATT 控制台（适配 iPhone Bluefy）
// - Wi-Fi 模式（radioMode=0）：完整 192.168.4.1 网页 + OTA，不开本 BLE 服务。
// - 纯 BLE 模式（radioMode=1）：完全不初始化 Wi-Fi，省电低发热且内存极宽裕。
// - 安全机制：
//   1. 自动复用 NVS(wifiap) 中保存的 Wi-Fi 名称作为蓝牙广播名、Wi-Fi 密码作为鉴权口令；
//   2. 每次连接生成 128-bit 随机 Nonce，客户端需回复 SHA-256(nonce + ":" + password) 才解锁；
//   3. 未解锁前不推送任何车辆/BMS 数据、拒绝一切控制指令，连续输错 5 次锁定 60 秒并断开；
//   4. 连接后停止广播（单连接独占），断开清空 TX 缓存并恢复广播；
//   5. 硬件兜底：长按板载 BOOT(GPIO0) 2 秒强制切回 Wi-Fi 模式。
// ─────────────────────────────────────────────────────────────
#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include <esp_random.h>
#include <mbedtls/sha256.h>

#define RADIO_NVS_NS        "radiomode"
#define RADIO_NVS_KEY_MODE  "mode"     // 0 = Wi-Fi, 1 = BLE
#define RADIO_NVS_KEY_ONCE  "wifiOnce" // 1 = 本次临时开 Wi-Fi，下次重启自动回 BLE

#define T2_BLE_SVC_UUID "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
#define T2_BLE_RX_UUID  "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
#define T2_BLE_TX_UUID  "6e400003-b5a3-f393-e0a9-e50e24dcca9e"

static uint8_t radioSavedMode = 0u;   // 持久化默认模式：0=Wi-Fi, 1=BLE
static bool radioBootInBle = false;   // 本次启动实际运行的无线模式
static bool radioTempWifiBoot = false;

static BLEServer *t2BleServer = nullptr;
static BLECharacteristic *t2BleTxChar = nullptr;
static volatile bool t2BleConnected = false;
static volatile bool t2BleAuthed = false;
static volatile uint16_t t2BleConnId = 0u;
static volatile bool t2BlePushNow = false;
static volatile bool t2BlePendingReboot = false;
static uint32_t t2BleRebootAtMs = 0u;

static String t2BleDevName = "T2-BLE";
static String t2BlePassword = "12345678";
static String t2BleNonce = "";
static uint8_t t2BleFailCount = 0u;
static uint32_t t2BleLockUntilMs = 0u;
static portMUX_TYPE t2BleReplyMux = portMUX_INITIALIZER_UNLOCKED;
static String t2BlePendingReply = "";
static volatile bool t2BleDisconnectSoon = false;

static void radioModeLoadOnBoot() {
  Preferences p;
  if (!p.begin(RADIO_NVS_NS, false)) {
    radioSavedMode = 0u;
    radioBootInBle = false;
    return;
  }
  radioSavedMode = p.getUChar(RADIO_NVS_KEY_MODE, 0u);
  const bool once = p.getBool(RADIO_NVS_KEY_ONCE, false);
  if (once) {
    p.putBool(RADIO_NVS_KEY_ONCE, false);
    radioTempWifiBoot = true;
    radioBootInBle = false;
  } else {
    radioTempWifiBoot = false;
    radioBootInBle = (radioSavedMode == 1u);
  }
  p.end();
}

static bool radioModeSave(uint8_t mode, bool wifiOnce = false) {
  Preferences p;
  if (!p.begin(RADIO_NVS_NS, false)) return false;
  p.putUChar(RADIO_NVS_KEY_MODE, mode);
  p.putBool(RADIO_NVS_KEY_ONCE, wifiOnce);
  p.end();
  radioSavedMode = mode;
  return true;
}

static void radioScheduleReboot(uint32_t delayMs = 350u) {
  t2BleRebootAtMs = (uint32_t)millis() + delayMs;
  t2BlePendingReboot = true;
}

static void t2BleLoadCredentials() {
  const uint64_t mac = ESP.getEfuseMac();
  char defName[24];
  snprintf(defName, sizeof(defName), "T2-%02X%02X",
           (unsigned)((mac >> 32) & 0xFFu), (unsigned)((mac >> 40) & 0xFFu));
  t2BleDevName = defName;
  t2BlePassword = "12345678";

  Preferences p;
  if (p.begin("wifiap", true)) {
    const String s = p.getString("ssid", "");
    const String pw = p.getString("pass", "");
    p.end();
    if (s.length() >= 1 && s.length() <= 29) t2BleDevName = s;
    if (pw.length() >= 8 && pw.length() <= 63) t2BlePassword = pw;
  }
}

static void t2BleGenNonce() {
  uint8_t rnd[16];
  esp_fill_random(rnd, sizeof(rnd));
  char hex[33];
  static const char kHex[] = "0123456789abcdef";
  for (size_t i = 0; i < sizeof(rnd); ++i) {
    hex[i * 2] = kHex[(rnd[i] >> 4) & 0x0Fu];
    hex[i * 2 + 1] = kHex[rnd[i] & 0x0Fu];
  }
  hex[32] = '\0';
  t2BleNonce = hex;
}

static bool t2BleVerifyAuthHex(const String &candidateHex) {
  if (candidateHex.length() != 64 || t2BleNonce.length() != 32) return false;
  String msg = t2BleNonce;
  msg += ':';
  msg += t2BlePassword;

  uint8_t digest[32];
  mbedtls_sha256((const unsigned char *)msg.c_str(), msg.length(), digest, 0);

  char expected[65];
  static const char kHex[] = "0123456789abcdef";
  for (size_t i = 0; i < 32; ++i) {
    expected[i * 2] = kHex[(digest[i] >> 4) & 0x0Fu];
    expected[i * 2 + 1] = kHex[digest[i] & 0x0Fu];
  }
  expected[64] = '\0';

  // 常量时间比较，防时序侧信道
  uint8_t diff = 0u;
  for (size_t i = 0; i < 64; ++i) {
    char c = candidateHex[i];
    if (c >= 'A' && c <= 'F') c = (char)(c - 'A' + 'a');
    diff |= (uint8_t)(c ^ expected[i]);
  }
  return diff == 0u;
}

static void t2BleQueueReply(const String &jsonLine) {
  portENTER_CRITICAL(&t2BleReplyMux);
  t2BlePendingReply = jsonLine;
  portEXIT_CRITICAL(&t2BleReplyMux);
}

static uint32_t t2BleLockRemainingSec() {
  const uint32_t now = (uint32_t)millis();
  if (t2BleLockUntilMs == 0u || (int32_t)(t2BleLockUntilMs - now) <= 0) {
    t2BleLockUntilMs = 0u;
    return 0u;
  }
  return ((uint32_t)(t2BleLockUntilMs - now) + 999u) / 1000u;
}

static void t2BleSendNotifyChunked(const String &jsonLine) {
  if (!t2BleConnected || !t2BleTxChar) return;
  String payload = jsonLine;
  if (!payload.endsWith("\n")) payload += '\n';

  const uint16_t peerMtu = t2BleServer ? t2BleServer->getPeerMTU(t2BleConnId) : 23u;
  size_t chunkSz = (peerMtu > 23u) ? (size_t)(peerMtu - 3u) : 20u;
  if (chunkSz < 20u) chunkSz = 20u;
  if (chunkSz > 160u) chunkSz = 160u;

  const uint8_t *raw = (const uint8_t *)payload.c_str();
  const size_t total = payload.length();
  for (size_t off = 0u; off < total && t2BleConnected; off += chunkSz) {
    const size_t n = (total - off > chunkSz) ? chunkSz : (total - off);
    t2BleTxChar->setValue((uint8_t *)(raw + off), n);
    t2BleTxChar->notify();
    if (off + n < total) vTaskDelay(pdMS_TO_TICKS(15));
  }
}

static String t2BleBuildStatusJson() {
  BmsSnapshot b = {};
  portENTER_CRITICAL(&bmsMonitorMux);
  b = bmsState;
  portEXIT_CRITICAL(&bmsMonitorMux);

  const uint32_t now = (uint32_t)millis();
  const bool canAOk = mcpReady && (lastCanAFrameMs != 0u) && ((uint32_t)(now - lastCanAFrameMs) < 2000u);
  const bool canBOk = twaiReady && (lastCanBFrameMs != 0u) && ((uint32_t)(now - lastCanBFrameMs) < 2000u);
  const float voltageV = b.voltRaw * 0.01f;
  const float currentA = -(b.currRaw * 0.1f);
  const float powerKw = (voltageV * currentA) * 0.001f;
  const int32_t deltaMv = (int32_t)b.cellMaxRaw * 2 - (int32_t)b.cellMinRaw * 2;

  SteeringWheelHeatState swh = {};
  portENTER_CRITICAL(&swHeatMux);
  swh = swHeatState;
  portEXIT_CRITICAL(&swHeatMux);
  const bool swhSup = activeProfileSteeringHeatSupported();
  const bool swhFresh = steeringWheelHeatStockFreshPure(swh.stockValid, swh.lastStockMs, now);
  const char *swhStkName = swh.stockValid ? steeringWheelHeatDecodedNamePure(swh.stockRaw[1]) : "NONE";

  RearSeatHeatState rsh = {};
  portENTER_CRITICAL(&rearSeatHeatMux);
  rsh = rearSeatHeatState;
  portEXIT_CRITICAL(&rearSeatHeatMux);
  const bool rshFresh = rearSeatHeatStockFreshPure(rsh.stockValid, rsh.lastStockMs, now);
  uint8_t rshSL = 0u, rshSC = 0u, rshSR = 0u;
  if (rsh.stockValid) rearSeatHeatDecodeStockPure(rsh.stockRaw, rshSL, rshSC, rshSR);

  PreheatRuntimeSnapshot ph = {};
  preheatRuntimeSnapshot(now, ph);
  const bool phSup = activeProfilePreheatSupported();

  char out[896];
  snprintf(out, sizeof(out),
    "{\"auth\":1,\"fw\":\"%s\",\"name\":\"%s\",\"heap\":%u,\"up\":%lu,\"canA\":%u,\"canB\":%u,"
    "\"tlssc\":%u,\"restore\":%u,\"alc\":%u,\"blink\":%u,\"hw3\":%u,"
    "\"swhSup\":%u,\"swh\":%u,\"swhRx\":%lu,\"swhTx\":%lu,\"swhFresh\":%u,\"swhStk\":\"%s\",\"swhDc\":%u,\"cfgTx\":%lu,"
    "\"rsh\":[%u,%u,%u],\"rshStk\":[%u,%u,%u],\"rshRx\":%lu,\"rshTx\":%lu,\"rshFresh\":%u,"
    "\"phSup\":%u,\"ph\":%u,\"phTgt\":%.1f,\"phTx\":%lu,\"phHot\":%u,"
    "\"r331Ok\":%lu,\"r331Rx\":%lu,"
    "\"bms\":%u,\"mux\":%u,\"full\":%.2f,\"bol\":%.1f,\"rem\":%.2f,\"buf\":%.2f,\"soc\":%.1f,"
    "\"dMv\":%ld,\"cMax\":%.3f,\"cMin\":%.3f,\"tMax\":%.1f,\"tMin\":%.1f,"
    "\"v\":%.1f,\"kw\":%.1f}",
    FW_VERSION, t2BleDevName.c_str(), (unsigned)ESP.getFreeHeap(), (unsigned long)(now / 1000u),
    canAOk ? 1u : 0u, canBOk ? 1u : 0u,
    tlsscEnabled ? 1u : 0u, tlsscRestoreEnabled ? 1u : 0u,
    (lab3f8AlcMode == LAB3F8_ALC_FORCE_ON) ? 1u : 0u,
    blinkAEnabled ? 1u : 0u, r79Hw3Enabled ? 1u : 0u,
    swhSup ? 1u : 0u, (unsigned)swh.targetMode, (unsigned long)swh.stockRxCount, (unsigned long)swh.txOk,
    swhFresh ? 1u : 0u, swhStkName, swh.vc343Valid ? (unsigned)swh.vcDcTgt : 127u,
    (unsigned long)(swh.cfg7ffTxOk + swh.cfg3b3TxOk),
    (unsigned)rsh.targets.left, (unsigned)rsh.targets.center, (unsigned)rsh.targets.right,
    (unsigned)rshSL, (unsigned)rshSC, (unsigned)rshSR,
    (unsigned long)rsh.stockRxCount, (unsigned long)rsh.txOk, rshFresh ? 1u : 0u,
    phSup ? 1u : 0u, ph.enabled ? 1u : 0u, ph.targetCx10 * 0.1f,
    (unsigned long)ph.txOk, ph.targetReached ? 1u : 0u,
    (unsigned long)tlsNrReplayOk, (unsigned long)tlsNrStockRx,
    (b.has352 || b.has132 || b.has292) ? 1u : 0u, b.is352Mux ? 1u : 0u,
    b.fullPackKwhX100 * 0.01f, b.bolEnergyRaw * 0.1f, b.remainKwhX100 * 0.01f,
    b.bufferKwhX100 * 0.01f, b.socUiRaw * 0.1f,
    (long)deltaMv, b.cellMaxRaw * 0.002f, b.cellMinRaw * 0.002f,
    b.has332T ? (b.tempMaxRaw * 0.5f - 40.0f) : 0.0f,
    b.has332T ? (b.tempMinRaw * 0.5f - 40.0f) : 0.0f,
    voltageV, powerKw
  );
  return String(out);
}

static void t2BleHandleCommand(String rawCmd) {
  rawCmd.trim();
  if (rawCmd.length() == 0) return;

  String upper = rawCmd;
  upper.toUpperCase();

  // 1) 未鉴权阶段仅允许 HELLO 与 AUTH=<sha256hex>
  if (upper == "HELLO") {
    if (t2BleAuthed) {
      t2BlePushNow = true;
      return;
    }
    const uint32_t lockSec = t2BleLockRemainingSec();
    if (lockSec > 0u) {
      char buf[96];
      snprintf(buf, sizeof(buf), "{\"auth\":0,\"err\":\"locked\",\"sec\":%lu}", (unsigned long)lockSec);
      t2BleQueueReply(buf);
      return;
    }
    t2BleGenNonce();
    char buf[112];
    snprintf(buf, sizeof(buf), "{\"auth\":0,\"nonce\":\"%s\",\"name\":\"%s\"}",
             t2BleNonce.c_str(), t2BleDevName.c_str());
    t2BleQueueReply(buf);
    return;
  }

  if (upper.startsWith("AUTH=")) {
    const uint32_t lockSec = t2BleLockRemainingSec();
    if (lockSec > 0u) {
      char buf[96];
      snprintf(buf, sizeof(buf), "{\"auth\":0,\"err\":\"locked\",\"sec\":%lu}", (unsigned long)lockSec);
      t2BleQueueReply(buf);
      t2BleDisconnectSoon = true;
      return;
    }
    const String hex = rawCmd.substring(5);
    if (t2BleVerifyAuthHex(hex)) {
      t2BleAuthed = true;
      t2BleFailCount = 0u;
      t2BleNonce = "";
      t2BlePushNow = true;
    } else {
      t2BleAuthed = false;
      t2BleFailCount++;
      if (t2BleFailCount >= 5u) {
        t2BleFailCount = 0u;
        t2BleLockUntilMs = (uint32_t)millis() + 60000u;
        t2BleQueueReply("{\"auth\":0,\"err\":\"locked\",\"sec\":60}");
        t2BleDisconnectSoon = true;
      } else {
        t2BleGenNonce();
        char buf[128];
        snprintf(buf, sizeof(buf),
                 "{\"auth\":0,\"err\":\"bad_pin\",\"left\":%u,\"nonce\":\"%s\"}",
                 (unsigned)(5u - t2BleFailCount), t2BleNonce.c_str());
        t2BleQueueReply(buf);
      }
    }
    return;
  }

  // 2) 未通过动态挑战鉴权，拒绝一切状态读取与控制命令
  if (!t2BleAuthed) {
    t2BleQueueReply("{\"auth\":0,\"err\":\"unauthed\"}");
    return;
  }

  // 3) 已鉴权命令
  if (upper == "STATUS") {
    t2BlePushNow = true;
    return;
  }
  if (upper == "WIFI") {
    radioModeSave(0u, false);
    t2BleQueueReply("{\"auth\":1,\"ok\":1,\"msg\":\"switching_wifi\"}");
    radioScheduleReboot(450u);
    return;
  }
  if (upper == "WIFI_ONCE") {
    radioModeSave(1u, true);
    t2BleQueueReply("{\"auth\":1,\"ok\":1,\"msg\":\"switching_wifi_once\"}");
    radioScheduleReboot(450u);
    return;
  }
  if (upper == "REBOOT") {
    t2BleQueueReply("{\"auth\":1,\"ok\":1,\"msg\":\"rebooting\"}");
    radioScheduleReboot(350u);
    return;
  }
  if (upper == "TLSSC=1" || upper == "TLSSC=0") {
    const bool en = upper.endsWith("1");
    portENTER_CRITICAL(&stateMux);
    tlsscEnabled = en;
    portEXIT_CRITICAL(&stateMux);
    summonCfgSave();
    t2BlePushNow = true;
    return;
  }
  if (upper == "RESTORE=1" || upper == "RESTORE=0") {
    const bool en = upper.endsWith("1");
    if (!en || activeProfileTlsscRestoreSupported()) {
      tlsscRestoreEnabled = en;
      featureCfgSave();
    }
    t2BlePushNow = true;
    return;
  }
  if (upper == "ALC=1" || upper == "ALC=0") {
    const bool en = upper.endsWith("1");
    portENTER_CRITICAL(&lab3f8Mux);
    lab3f8AlcMode = en ? LAB3F8_ALC_FORCE_ON : LAB3F8_ALC_STOCK;
    portEXIT_CRITICAL(&lab3f8Mux);
    ulcCfgSave();
    t2BlePushNow = true;
    return;
  }
  if (upper == "BLINK=1" || upper == "BLINK=0") {
    const bool en = upper.endsWith("1");
    portENTER_CRITICAL(&blinkAMux);
    blinkAEnabled = en;
    portEXIT_CRITICAL(&blinkAMux);
    summonCfgSave();
    t2BlePushNow = true;
    return;
  }
  if (upper == "HW3=1" || upper == "HW3=0") {
    const bool en = upper.endsWith("1");
    portENTER_CRITICAL(&r79LabMux);
    r79Hw3Enabled = en;
    portEXIT_CRITICAL(&r79LabMux);
    r79CfgSave();
    t2BlePushNow = true;
    return;
  }
  if (upper.startsWith("SWHEAT=")) {
    const String arg = rawCmd.substring(7);
    uint8_t mode = SWHEAT_MODE_STOCK;
    if (steeringWheelHeatParseModePure(arg.c_str(), mode)) {
      (void)steeringWheelHeatSetMode(mode);
    }
    t2BlePushNow = true;
    return;
  }
  if (upper.startsWith("RSEAT=")) {
    const int colon = rawCmd.indexOf(':', 6);
    if (colon > 6) {
      const String zoneStr = rawCmd.substring(6, colon);
      const String modeStr = rawCmd.substring(colon + 1);
      uint8_t zone = RSEAT_ZONE_ALL, mode = RSEAT_MODE_STOCK;
      if (rearSeatHeatParseZonePure(zoneStr.c_str(), zone) &&
          rearSeatHeatParseModePure(modeStr.c_str(), mode)) {
        (void)rearSeatHeatSetZoneMode(zone, mode);
      }
    }
    t2BlePushNow = true;
    return;
  }
  if (upper == "PREHEAT=1" || upper == "PREHEAT=0") {
    const bool en = upper.endsWith("1");
    if (!en || activeProfilePreheatSupported()) {
      (void)preheatSetEnabled(en);
    }
    t2BlePushNow = true;
    return;
  }
  if (upper.startsWith("PREHEAT_TGT=")) {
    if (activeProfilePreheatSupported()) {
      const float valC = rawCmd.substring(12).toFloat();
      const int32_t targetCx10 = (int32_t)(valC * 10.0f + (valC >= 0.0f ? 0.5f : -0.5f));
      if (targetCx10 >= PREHEAT_TARGET_MIN_CX10 && targetCx10 <= PREHEAT_TARGET_MAX_CX10) {
        (void)preheatSetTargetCx10(targetCx10);
      }
    }
    t2BlePushNow = true;
    return;
  }
}

class T2BleServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *pServer) override {
    t2BleConnId = pServer ? pServer->getConnId() : 0u;
    t2BleConnected = true;
    t2BleAuthed = false;
    t2BleDisconnectSoon = false;
    t2BleGenNonce();
    // 单连接独占：连上后停止广播，避免被旁人搜索
    BLEDevice::stopAdvertising();
  }
  void onDisconnect(BLEServer *pServer) override {
    t2BleConnected = false;
    t2BleAuthed = false;
    t2BleNonce = "";
    t2BleDisconnectSoon = false;
    portENTER_CRITICAL(&t2BleReplyMux);
    t2BlePendingReply = "";
    portEXIT_CRITICAL(&t2BleReplyMux);
    if (t2BleTxChar) t2BleTxChar->setValue((uint8_t *)"", 0);
    if (pServer) pServer->startAdvertising();
  }
};

class T2BleRxCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pChar) override {
    if (!pChar) return;
    String val = pChar->getValue();
    if (val.length() > 0) t2BleHandleCommand(val);
  }
};

static void t2BleControlTask(void *) {
  t2BleLoadCredentials();
  BLEDevice::init(t2BleDevName.c_str());
  BLEDevice::setMTU(512);
  BLEServer *srv = BLEDevice::createServer();
  t2BleServer = srv;
  srv->setCallbacks(new T2BleServerCallbacks());
  BLEService *svc = srv->createService(T2_BLE_SVC_UUID);

  // 仅保留 NOTIFY，移除 READ，防止未鉴权连接读取上次残留缓存
  t2BleTxChar = svc->createCharacteristic(
      T2_BLE_TX_UUID,
      BLECharacteristic::PROPERTY_NOTIFY);
  t2BleTxChar->addDescriptor(new BLE2902());

  BLECharacteristic *rxChar = svc->createCharacteristic(
      T2_BLE_RX_UUID,
      BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  rxChar->setCallbacks(new T2BleRxCallbacks());

  svc->start();
  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(T2_BLE_SVC_UUID);
  adv->setScanResponse(true);
  adv->setMinPreferred(0x06);
  adv->start();

  uint32_t lastPushMs = 0u;
  for (;;) {
    const uint32_t now = (uint32_t)millis();
    if (t2BlePendingReboot && (int32_t)(now - t2BleRebootAtMs) >= 0) {
      t2BlePendingReboot = false;
      restartT2CanSafely();
    }

    // 优先发送鉴权/控制应答
    String reply;
    portENTER_CRITICAL(&t2BleReplyMux);
    if (t2BlePendingReply.length() > 0) {
      reply = t2BlePendingReply;
      t2BlePendingReply = "";
    }
    portEXIT_CRITICAL(&t2BleReplyMux);

    if (reply.length() > 0 && t2BleConnected) {
      t2BleSendNotifyChunked(reply);
      if (t2BleDisconnectSoon && t2BleServer) {
        t2BleDisconnectSoon = false;
        vTaskDelay(pdMS_TO_TICKS(120));
        t2BleServer->disconnect(t2BleConnId);
      }
    }

    // 仅在鉴权通过后推送状态与 BMS 遥测
    if (t2BleConnected && t2BleAuthed && t2BleTxChar &&
        (t2BlePushNow || (uint32_t)(now - lastPushMs) >= 1000u)) {
      t2BlePushNow = false;
      lastPushMs = now;
      t2BleSendNotifyChunked(t2BleBuildStatusJson());
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

static void t2BleStartExclusiveTask() {
  xTaskCreatePinnedToCore(t2BleControlTask, "bleCtl", 6144, nullptr, 1, nullptr, 0);
}

// 硬件兜底：在纯蓝牙模式下，长按板载 BOOT 键 (GPIO0) 2 秒强制切回 Wi-Fi 模式
static void radioBootBtnFailsafeTick() {
  static uint32_t pressedSinceMs = 0u;
  static bool btnInit = false;
  if (!btnInit) {
    pinMode(0, INPUT_PULLUP);
    btnInit = true;
  }
  if (!radioBootInBle) return;
  if (digitalRead(0) == LOW) {
    const uint32_t now = (uint32_t)millis();
    if (pressedSinceMs == 0u) pressedSinceMs = now ? now : 1u;
    else if ((uint32_t)(now - pressedSinceMs) >= 2000u) {
      radioModeSave(0u, false);
      restartT2CanSafely();
    }
  } else {
    pressedSinceMs = 0u;
  }
}
