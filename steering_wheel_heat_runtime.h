#pragma once
#include <Arduino.h>
#include <stdint.h>
#include <string.h>
#include "steering_wheel_heat_pure.h"
#include "json_writer_arduino.h"

// ─────────────────────────────────────────────────────────────
// Steering Wheel Heating Runtime (0x294 UI_vehicleControl3)
//
// Bus routing (reuses vehicle_profile.h Vehicle/Body bus resolver):
//   - STANDARD_BODY_CHASSIS -> CAN A (MCP2515)
//   - YL_PARTY_VH           -> CAN B (TWAI)
//   - PARTY_CHASSIS / Model S -> unsupported (never transmits)
//
// Safety invariants:
//   - Only SWHEAT_MODE_AUTO is persisted in NVS ("features" / "swHeatMode");
//     first boot and all non-AUTO modes boot to SWHEAT_MODE_STOCK.
//   - Cleared on factory reset and keep-BLE reset; only writes NVS when
//     entering or leaving SWHEAT_MODE_AUTO.
//   - Never transmits in USB passive mode, OTA, or administrative hold.
//   - Cached 0x294 and 0x7FF mux2 expire after 3 s and 5 s respectively.
//   - AUTO can refresh an idle 0x3B3 only within one nominal stock cycle.
//     Every new 0x3B3 supersedes it, including glovebox/trunk/alarm requests.
//   - All physical CAN TX runs on the owning CAN task (canTaskMcp for CAN A,
//     canTaskTwai for CAN B); HTTP/BLE calls only latch the mode + a single-shot
//     immediate-send flag so Core 0 never contends with MCP2515 SPI.
// ─────────────────────────────────────────────────────────────

static portMUX_TYPE swHeatMux = portMUX_INITIALIZER_UNLOCKED;

static constexpr const char *SWHEAT_NVS_NS = "features";
static constexpr const char *SWHEAT_NVS_KEY_MODE = "swHeatMode";

#ifndef CABIN_HEAT_CUSTOM_BUS_HEALTH_GATE
static inline CabinHeatBusHealthPure cabinHeatEvaluateBusHealth(bool /*busB*/, uint32_t /*now*/) {
  return CABIN_HEAT_BUS_HEALTHY;
}
#endif

struct SteeringHeatAutoRefresh {
  bool valid;
  bool busB;
  uint8_t lastStep;
  uint32_t epoch;
  uint32_t rxMs;
  uint8_t stock[8];
};

struct SteeringWheelHeatState {
  uint8_t targetMode = SWHEAT_MODE_STOCK; // SteeringWheelHeatModePure (first boot = STOCK)
  uint8_t prevModeForImmediate = SWHEAT_MODE_STOCK; // previous mode for one-shot immediate TX
  bool immediatePending;         // serviced on the owning CAN task

  bool stockValid;
  uint8_t stock294RefreshStep;
  uint32_t stockRxCount;
  uint32_t lastStockMs;
  uint8_t stockRaw[8];

  bool lastTxValid;
  uint32_t lastTxMs;
  uint8_t lastTxRaw[8];

  uint32_t txOk;
  uint32_t txFail;
  uint32_t followTxOk;
  uint32_t followTxFail;
  uint32_t immediateTxOk;
  uint32_t immediateTxFail;
  uint32_t blockedCount;
  uint32_t staleSkipCount;

  // Real-time VCRIGHT feedback (0x343 / 0x243 mux3) & 0x7FF/0x3B3 linkage telemetry
  bool vc343Valid;
  bool vcIsReq;
  uint8_t vcDcTgt; // 0..100 %, 127 = SNA
  bool vc243Valid;
  uint8_t vcStatus; // 0..3
  bool gtwMux2Valid;
  bool gtwSteerEn;
  bool gtwRearEn;
  uint32_t lastGtwMux2Ms;
  uint8_t gtwMux2Raw[8];
  bool any7ffValid;
  uint32_t lastAny7ffMs;
  bool last7ffTxValid;
  uint32_t last7ffTxMs;
  uint32_t lastKeepaliveMs;
  uint32_t cfg7ffTxOk;
  uint32_t cfg7ffTxFail;
  uint32_t cfg3b3TxOk;
  uint32_t cfg3b3TxFail;
  SteeringHeatAutoRefresh autoRefresh;
  uint32_t auto3b3TxOk;
  uint32_t vc343Ms;
  uint32_t vc343Samples;
  uint32_t vc343Nonzero;
  bool hwTxFailActive[2];
  uint32_t lastHwTxFailMs[2];
  uint8_t hwTxFailStreak[2];
  bool degradedProbeActive[2];
  uint32_t lastDegradedProbeMs[2];
  bool periodicPacingValid[2];
  uint32_t lastCabinTxMs[2];
};

static SteeringWheelHeatState swHeatState = {};

static inline bool cabinHeatCanTransmitNow(bool busB, bool isRxFollow, uint32_t now) {
  if (canUsbPassive() || canTxAdministrativeHold || otaInProgress) return false;
  const CabinHeatBusHealthPure health = cabinHeatEvaluateBusHealth(busB, now);
  if (health == CABIN_HEAT_BUS_BLOCKED) return false;

  const uint8_t idx = busB ? 1u : 0u;
  portENTER_CRITICAL(&swHeatMux);
  const bool hasFail = swHeatState.hwTxFailActive[idx];
  const uint32_t lastFailMs = swHeatState.lastHwTxFailMs[idx];
  const bool hasProbe = swHeatState.degradedProbeActive[idx];
  const uint32_t lastProbeMs = swHeatState.lastDegradedProbeMs[idx];
  portEXIT_CRITICAL(&swHeatMux);

  if (cabinHeatHwTxCooldownActivePure(hasFail, lastFailMs, now)) return false;
  if (health == CABIN_HEAT_BUS_DEGRADED) {
    if (!isRxFollow) return false;
    return cabinHeatDegradedProbeReadyPure(hasProbe, lastProbeMs, now);
  }
  return true;
}

static inline bool cabinHeatPeriodicPacingReady(bool busB, uint32_t now) {
  const uint8_t idx = busB ? 1u : 0u;
  portENTER_CRITICAL(&swHeatMux);
  const bool hasLast = swHeatState.periodicPacingValid[idx];
  const uint32_t lastMs = swHeatState.lastCabinTxMs[idx];
  portEXIT_CRITICAL(&swHeatMux);
  return cabinHeatPeriodicPacingReadyPure(hasLast, lastMs, now);
}

static inline void cabinHeatRecordHwTxResult(bool busB, bool ok, uint32_t now) {
  const uint8_t idx = busB ? 1u : 0u;
  portENTER_CRITICAL(&swHeatMux);
  swHeatState.degradedProbeActive[idx] = true;
  swHeatState.lastDegradedProbeMs[idx] = now;
  swHeatState.periodicPacingValid[idx] = true;
  swHeatState.lastCabinTxMs[idx] = now;
  if (ok) {
    swHeatState.hwTxFailStreak[idx] = 0u;
    swHeatState.hwTxFailActive[idx] = false;
  } else {
    if (swHeatState.hwTxFailStreak[idx] < 255u) {
      swHeatState.hwTxFailStreak[idx]++;
    }
    if (swHeatState.hwTxFailStreak[idx] >= CABIN_HEAT_HW_TX_FAIL_BACKOFF_THRESHOLD) {
      swHeatState.hwTxFailActive[idx] = true;
      swHeatState.lastHwTxFailMs[idx] = now;
      swHeatState.autoRefresh.valid = false;
    }
  }
  portEXIT_CRITICAL(&swHeatMux);
}

static inline void steeringWheelHeatFormatHex8(const uint8_t data[8], char out[24]) {
  snprintf(out, 24, "%02X %02X %02X %02X %02X %02X %02X %02X",
           (unsigned)data[0], (unsigned)data[1], (unsigned)data[2], (unsigned)data[3],
           (unsigned)data[4], (unsigned)data[5], (unsigned)data[6], (unsigned)data[7]);
}

static inline uint8_t steeringWheelHeatGetMode() {
  portENTER_CRITICAL(&swHeatMux);
  const uint8_t mode = swHeatState.targetMode;
  portEXIT_CRITICAL(&swHeatMux);
  return mode;
}

static inline bool steeringWheelHeatNvsLoadRaw(bool &hasSaved, uint8_t &savedMode) {
  hasSaved = false;
  savedMode = SWHEAT_MODE_STOCK;
#if defined(SWHEAT_NVS_HOST_MOCK)
  return steeringWheelHeatHostNvsLoad(hasSaved, savedMode);
#elif defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
  Preferences prefs;
  if (!prefs.begin(SWHEAT_NVS_NS, true)) return false;
  if (prefs.isKey(SWHEAT_NVS_KEY_MODE)) {
    savedMode = prefs.getUChar(SWHEAT_NVS_KEY_MODE, SWHEAT_MODE_STOCK);
    hasSaved = true;
  }
  prefs.end();
  return true;
#else
  return false;
#endif
}

static inline bool steeringWheelHeatNvsSaveRaw(uint8_t mode) {
#if defined(SWHEAT_NVS_HOST_MOCK)
  return steeringWheelHeatHostNvsSave(mode);
#elif defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
  Preferences prefs;
  if (!prefs.begin(SWHEAT_NVS_NS, false)) return false;
  bool ok = true;
  if (!prefs.isKey(SWHEAT_NVS_KEY_MODE) ||
      prefs.getUChar(SWHEAT_NVS_KEY_MODE, 0xFFu) != mode) {
    ok = prefs.putUChar(SWHEAT_NVS_KEY_MODE, mode) == sizeof(uint8_t);
  }
  prefs.end();
  return ok;
#else
  (void)mode;
  return false;
#endif
}

// Called once during setup() after vehicleProfileLoadFromNvs() and before CAN tasks start.
static inline void steeringWheelHeatLoadFromNvs() {
  bool hasSaved = false;
  uint8_t savedMode = SWHEAT_MODE_STOCK;
  (void)steeringWheelHeatNvsLoadRaw(hasSaved, savedMode);
  const uint8_t resolved = steeringWheelHeatResolveBootModePure(
      hasSaved, savedMode, activeProfileSteeringHeatSupported());
  portENTER_CRITICAL(&swHeatMux);
  swHeatState.targetMode = resolved;
  swHeatState.prevModeForImmediate = resolved;
  swHeatState.immediatePending = false;
  swHeatState.autoRefresh.valid = false;
  portEXIT_CRITICAL(&swHeatMux);
}

// Called from Web API or BLE task (Core 0). Never touches CAN hardware directly.
static inline bool steeringWheelHeatSetMode(uint8_t mode) {
  if (!steeringWheelHeatModeValidPure(mode)) return false;
  if (mode != SWHEAT_MODE_STOCK && !activeProfileSteeringHeatSupported()) {
    portENTER_CRITICAL(&swHeatMux);
    swHeatState.blockedCount++;
    portEXIT_CRITICAL(&swHeatMux);
    return false;
  }
  portENTER_CRITICAL(&swHeatMux);
  const uint8_t prev = swHeatState.targetMode;
  swHeatState.targetMode = mode;
  if (prev != mode) {
    swHeatState.autoRefresh.valid = false;
    swHeatState.vc343Samples = swHeatState.vc343Nonzero = 0;
    swHeatState.vc343Valid = swHeatState.vc243Valid = false;
    swHeatState.vcIsReq = false;
    swHeatState.vcStatus = 0;
  }
  if (prev != mode || mode != SWHEAT_MODE_STOCK) {
    swHeatState.prevModeForImmediate = prev;
    swHeatState.immediatePending = true;
  }
  portEXIT_CRITICAL(&swHeatMux);
  const uint8_t persistPrev = steeringWheelHeatPersistValuePure(prev);
  const uint8_t persistNext = steeringWheelHeatPersistValuePure(mode);
  if (persistPrev != persistNext && !otaInProgress) {
    (void)steeringWheelHeatNvsSaveRaw(persistNext);
  }
  return true;
}

// Internal TX helper on CAN A (MCP2515). Must only be called from canTaskMcp.
static inline void steeringWheelHeatTransmitCanA(
    const uint8_t payload[8], uint32_t txEpoch, bool isImmediate, bool isRxFollow) {
  const uint32_t nowGate = (uint32_t)millis();
  if (!cabinHeatCanTransmitNow(false, isRxFollow, nowGate)) {
    portENTER_CRITICAL(&swHeatMux);
    swHeatState.blockedCount++;
    swHeatState.autoRefresh.valid = false;
    portEXIT_CRITICAL(&swHeatMux);
    return;
  }
  struct can_frame out = {};
  out.can_id = STEERING_WHEEL_HEAT_CAN_ID;
  out.can_dlc = STEERING_WHEEL_HEAT_DLC;
  memcpy(out.data, payload, STEERING_WHEEL_HEAT_DLC);

  MCP2515::ERROR mcpErr = MCP2515::ERROR_FAIL;
  const bool attempted = canTxMcpSend(&out, txEpoch, mcpErr, nullptr);
  const bool ok = attempted && (mcpErr == MCP2515::ERROR_OK);
  const uint32_t now = (uint32_t)millis();

  if (attempted) cabinHeatRecordHwTxResult(false, ok, now);

  portENTER_CRITICAL(&swHeatMux);
  if (!attempted) {
    swHeatState.blockedCount++;
  } else if (ok) {
    swHeatState.txOk++;
    if (isImmediate) swHeatState.immediateTxOk++;
    else swHeatState.followTxOk++;
    memcpy(swHeatState.lastTxRaw, payload, STEERING_WHEEL_HEAT_DLC);
    swHeatState.lastTxMs = now;
    swHeatState.lastTxValid = true;
    mcpTxOk++;
    mcpTxFailConsecutive = 0;
  } else {
    swHeatState.txFail++;
    if (isImmediate) swHeatState.immediateTxFail++;
    else swHeatState.followTxFail++;
    mcpTxFail++;
    if (mcpTxFailConsecutive < 255) mcpTxFailConsecutive++;
  }
  portEXIT_CRITICAL(&swHeatMux);
}

// Internal TX helper on CAN B (TWAI). Must only be called from canTaskTwai.
static inline void steeringWheelHeatTransmitCanB(
    const uint8_t payload[8], uint32_t txEpoch, bool isImmediate, bool isRxFollow) {
  const uint32_t nowGate = (uint32_t)millis();
  if (!cabinHeatCanTransmitNow(true, isRxFollow, nowGate)) {
    portENTER_CRITICAL(&swHeatMux);
    swHeatState.blockedCount++;
    swHeatState.autoRefresh.valid = false;
    portEXIT_CRITICAL(&swHeatMux);
    return;
  }
  twai_message_t out = {};
  out.identifier = STEERING_WHEEL_HEAT_CAN_ID;
  out.data_length_code = STEERING_WHEEL_HEAT_DLC;
  out.flags = 0;
  memcpy(out.data, payload, STEERING_WHEEL_HEAT_DLC);

  const esp_err_t err = canTxTwaiTransmitWithMask(&out, txEpoch, CAN_TX_FRESH_VH);
  const bool ok = (err == ESP_OK);
  const uint32_t now = (uint32_t)millis();

  cabinHeatRecordHwTxResult(true, ok, now);

  portENTER_CRITICAL(&swHeatMux);
  if (ok) {
    swHeatState.txOk++;
    if (isImmediate) swHeatState.immediateTxOk++;
    else swHeatState.followTxOk++;
    memcpy(swHeatState.lastTxRaw, payload, STEERING_WHEEL_HEAT_DLC);
    swHeatState.lastTxMs = now;
    swHeatState.lastTxValid = true;
  } else {
    swHeatState.txFail++;
    if (isImmediate) swHeatState.immediateTxFail++;
    else swHeatState.followTxFail++;
  }
  portEXIT_CRITICAL(&swHeatMux);
}

// Both buses must invalidate the old idle frame on an action request, even
// in STOCK mode. A subsequent mode change must wait for a new safe frame.
static inline uint8_t steeringWheelHeatObserve294(const uint8_t data[8]) {
  const uint32_t now = (uint32_t)millis();
  const bool safe = steeringWheelHeatStockFrameSafePure(data);
  portENTER_CRITICAL(&swHeatMux);
  swHeatState.stockRxCount++;
  swHeatState.stockValid = safe;
  if (safe) {
    swHeatState.lastStockMs = now;
    swHeatState.stock294RefreshStep = 0u;
    memcpy(swHeatState.stockRaw, data, STEERING_WHEEL_HEAT_DLC);
  } else {
    swHeatState.stock294RefreshStep = CABIN_HEAT_ANCHORED_MAX_STEPS;
  }
  const uint8_t mode = swHeatState.targetMode;
  portEXIT_CRITICAL(&swHeatMux);
  return mode;
}

// Both the live follow-up and the anchored AUTO refresh use the same bus
// barrier and counters. Only the task owning the vehicle bus calls this.
static inline void steeringWheelHeatSend3b3(bool busB, const uint8_t data[8],
                                            uint32_t epoch, bool refresh) {
  const uint32_t nowGate = (uint32_t)millis();
  if (!cabinHeatCanTransmitNow(busB, !refresh, nowGate)) {
    portENTER_CRITICAL(&swHeatMux);
    swHeatState.blockedCount++;
    swHeatState.autoRefresh.valid = false;
    portEXIT_CRITICAL(&swHeatMux);
    return;
  }
  bool attempted = true;
  bool ok = false;
  if (busB) {
    twai_message_t out = {};
    out.identifier = STEERING_WHEEL_HEAT_CTRL2_CAN_ID;
    out.data_length_code = 8u;
    memcpy(out.data, data, 8u);
    ok = canTxTwaiTransmitWithMask(&out, epoch, CAN_TX_FRESH_VH) == ESP_OK;
  } else {
    struct can_frame out = {};
    out.can_id = STEERING_WHEEL_HEAT_CTRL2_CAN_ID;
    out.can_dlc = 8u;
    memcpy(out.data, data, 8u);
    MCP2515::ERROR err = MCP2515::ERROR_FAIL;
    attempted = canTxMcpSend(&out, epoch, err, nullptr);
    ok = attempted && err == MCP2515::ERROR_OK;
  }
  const uint32_t now = (uint32_t)millis();
  if (attempted) cabinHeatRecordHwTxResult(busB, ok, now);
  portENTER_CRITICAL(&swHeatMux);
  if (!attempted) {
    swHeatState.blockedCount++;
    swHeatState.autoRefresh.valid = false;
  } else if (ok) {
    swHeatState.cfg3b3TxOk++;
    if (refresh) swHeatState.auto3b3TxOk++;
    if (!busB) { mcpTxOk++; mcpTxFailConsecutive = 0; }
  } else {
    swHeatState.cfg3b3TxFail++;
    if (!busB) { mcpTxFail++; if (mcpTxFailConsecutive < 255) mcpTxFailConsecutive++; }
  }
  portEXIT_CRITICAL(&swHeatMux);
}

static inline void steeringWheelHeatObserve3b3(bool busB, const uint8_t *data, uint8_t dlc) {
  const uint32_t now = (uint32_t)millis();
  const uint32_t epoch = canTxEpochSnapshot();
  const bool allowed = epoch != 0u && cabinHeatCanTransmitNow(busB, true, now);
  const bool periodicHealthy =
      allowed && cabinHeatEvaluateBusHealth(busB, now) == CABIN_HEAT_BUS_HEALTHY;
  uint8_t out[8];
  portENTER_CRITICAL(&swHeatMux);
  const uint8_t mode = swHeatState.targetMode;
  const bool follow = allowed && steeringWheelHeatPrepare3b3FollowPure(mode, data, dlc, out);
  // An action, a short frame or an already enabled stock request must also
  // cancel the previous idle frame. Never fabricate a zero to end an action.
  SteeringHeatAutoRefresh &r = swHeatState.autoRefresh;
  r.valid = follow && periodicHealthy && mode == SWHEAT_MODE_AUTO;
  if (r.valid) {
    r.busB = busB;
    r.lastStep = 0u;
    r.epoch = epoch;
    r.rxMs = now;
    memcpy(r.stock, data, 8u);
  }
  portEXIT_CRITICAL(&swHeatMux);
  if (follow) steeringWheelHeatSend3b3(busB, out, epoch, false);
}

// Phase-anchored multi-cycle 0x3B3 refresh within CABIN_HEAT_3B3_AUTO_TIMEOUT_MS
// (3000 ms, bridging RX0OVR-dropped stock frames while still cancelling immediately
// on any glovebox/trunk/alarm frame, mode change, epoch bump, or bus hold).
// Respects 25 ms periodic TX pacing without advancing lastStep when deferred.
static inline void steeringWheelHeatService3b3(bool busB) {
  const uint32_t now = (uint32_t)millis();
  const bool periodicOk = cabinHeatCanTransmitNow(busB, false, now);
  const bool pacingReady = periodicOk && cabinHeatPeriodicPacingReady(busB, now);
  uint8_t out[8];
  uint32_t epoch = 0;
  portENTER_CRITICAL(&swHeatMux);
  SteeringHeatAutoRefresh &r = swHeatState.autoRefresh;
  if (r.valid) {
    if (!periodicOk || busB != r.busB || swHeatState.targetMode != SWHEAT_MODE_AUTO ||
        (uint32_t)(now - r.rxMs) >= CABIN_HEAT_3B3_AUTO_TIMEOUT_MS) {
      r.valid = false;
    } else if (pacingReady &&
               cabinHeatAnchoredRefreshDuePure(
                   true, r.rxMs, r.lastStep, now, CABIN_HEAT_3B3_AUTO_TIMEOUT_MS) &&
               steeringWheelHeatPrepare3b3FollowPure(swHeatState.targetMode, r.stock, 8u, out)) {
      epoch = r.epoch;
    }
  }
  portEXIT_CRITICAL(&swHeatMux);
  if (epoch && epoch == canTxEpochSnapshot() && steeringWheelHeatGetMode() == SWHEAT_MODE_AUTO) {
    steeringWheelHeatSend3b3(busB, out, epoch, true);
  }
}

static inline void steeringWheelHeatObserve343(const uint8_t data[8]) {
  bool req = false;
  uint8_t dc = 127u;
  vcRightDecode343SteerHeatPure(data, req, dc);
  const uint32_t now = (uint32_t)millis();
  portENTER_CRITICAL(&swHeatMux);
  swHeatState.vc343Valid = true;
  swHeatState.vc343Ms = now;
  swHeatState.vcIsReq = req;
  swHeatState.vcDcTgt = dc;
  if (dc <= 100u) {
    swHeatState.vc343Samples++;
    if (dc > 0u) swHeatState.vc343Nonzero++;
  }
  portEXIT_CRITICAL(&swHeatMux);
}

// Observe 0x294 / 0x3B3 / 0x343 / 0x243 on CAN A (Standard Body+Chassis). Runs on canTaskMcp.
static inline void steeringWheelHeatObserveCanA(const struct can_frame &src) {
  if (!activeProfileVehicleBusOnCanA()) return;
  if ((src.can_id & 0xC0000000UL) != 0u) return;
  const uint16_t id = (uint16_t)(src.can_id & 0x7FFu);
  if (id == STEERING_WHEEL_HEAT_CTRL2_CAN_ID) {
    steeringWheelHeatObserve3b3(false, src.data, src.can_dlc);
    return;
  }
  if (src.can_dlc != STEERING_WHEEL_HEAT_DLC) return;

  if (id == VCRIGHT_STATUS_CAN_ID) {
    steeringWheelHeatObserve343(src.data);
    return;
  }
  if (id == VCRIGHT_HVAC_STATUS_CAN_ID) {
    uint8_t st = 0u;
    if (vcRightDecode243SteerHeatPure(src.data, st)) {
      portENTER_CRITICAL(&swHeatMux);
      swHeatState.vc243Valid = true;
      swHeatState.vcStatus = st;
      portEXIT_CRITICAL(&swHeatMux);
    }
    return;
  }
  if (id != STEERING_WHEEL_HEAT_CAN_ID) return;

  const uint8_t mode = steeringWheelHeatObserve294(src.data);
  if (canUsbPassive()) return;
  uint8_t outData[8] = {};
  if (!steeringWheelHeatPrepareFollowFramePure(mode, src.data, src.can_dlc, outData)) {
    return;
  }
  const uint32_t txEpoch = canTxEpochSnapshot();
  steeringWheelHeatTransmitCanA(outData, txEpoch, false, true);
}

// Observe 0x294 / 0x3B3 / 0x343 / 0x243 on CAN B (Model YL Party+VH). Runs on canTaskTwai.
static inline void steeringWheelHeatObserveCanB(const twai_message_t &src) {
  if (!activeProfileVehicleBusOnCanB()) return;
  if (src.extd || src.rtr) return;
  const uint16_t id = (uint16_t)(src.identifier & 0x7FFu);
  if (id == STEERING_WHEEL_HEAT_CTRL2_CAN_ID) {
    steeringWheelHeatObserve3b3(true, src.data, src.data_length_code);
    return;
  }
  if (src.data_length_code != STEERING_WHEEL_HEAT_DLC) return;

  if (id == VCRIGHT_STATUS_CAN_ID) {
    steeringWheelHeatObserve343(src.data);
    return;
  }
  if (id == VCRIGHT_HVAC_STATUS_CAN_ID) {
    uint8_t st = 0u;
    if (vcRightDecode243SteerHeatPure(src.data, st)) {
      portENTER_CRITICAL(&swHeatMux);
      swHeatState.vc243Valid = true;
      swHeatState.vcStatus = st;
      portEXIT_CRITICAL(&swHeatMux);
    }
    return;
  }
  if (id != STEERING_WHEEL_HEAT_CAN_ID) return;

  const uint8_t mode = steeringWheelHeatObserve294(src.data);
  if (canUsbPassive()) return;
  uint8_t outData[8] = {};
  if (!steeringWheelHeatPrepareFollowFramePure(
          mode, src.data, (uint8_t)src.data_length_code, outData)) {
    return;
  }
  const uint32_t txEpoch = canTxEpochSnapshot();
  steeringWheelHeatTransmitCanB(outData, txEpoch, false, true);
}

// Unified 0x7FF mux2 transmitter on the Vehicle/Body bus (strictly called from
// the task owning the Vehicle/Body bus).
static inline void cabinHeatSend7ff(bool busB, const uint8_t payload[8],
                                    uint32_t txEpoch, bool isRxFollow) {
  const uint32_t nowGate = (uint32_t)millis();
  if (!cabinHeatCanTransmitNow(busB, isRxFollow, nowGate)) {
    portENTER_CRITICAL(&swHeatMux);
    swHeatState.blockedCount++;
    portEXIT_CRITICAL(&swHeatMux);
    return;
  }
  bool attempted = true;
  bool ok = false;
  if (busB) {
    twai_message_t out = {};
    out.identifier = CABIN_HEAT_GTW_CONFIG_CAN_ID;
    out.data_length_code = 8u;
    memcpy(out.data, payload, 8u);
    ok = canTxTwaiTransmitWithMask(&out, txEpoch, CAN_TX_FRESH_VH) == ESP_OK;
  } else {
    struct can_frame out = {};
    out.can_id = CABIN_HEAT_GTW_CONFIG_CAN_ID;
    out.can_dlc = 8u;
    memcpy(out.data, payload, 8u);
    MCP2515::ERROR mcpErr = MCP2515::ERROR_FAIL;
    attempted = canTxMcpSend(&out, txEpoch, mcpErr, nullptr);
    ok = attempted && (mcpErr == MCP2515::ERROR_OK);
  }
  const uint32_t txDoneMs = (uint32_t)millis();
  if (attempted) cabinHeatRecordHwTxResult(busB, ok, txDoneMs);
  portENTER_CRITICAL(&swHeatMux);
  if (!attempted) {
    swHeatState.blockedCount++;
  } else if (ok) {
    swHeatState.cfg7ffTxOk++;
    swHeatState.last7ffTxValid = true;
    swHeatState.last7ffTxMs = txDoneMs;
    if (!busB) { mcpTxOk++; mcpTxFailConsecutive = 0; }
  } else {
    swHeatState.cfg7ffTxFail++;
    if (!busB) { mcpTxFail++; if (mcpTxFailConsecutive < 255) mcpTxFailConsecutive++; }
  }
  portEXIT_CRITICAL(&swHeatMux);
}

// Observe ALL 0x7FF muxes on the Vehicle/Body bus (CAN A) to phase-lock periodic
// mux2 refreshes to GTW's 100 ms schedule; immediately RX-follow mux2 when needed.
// Strictly gated to activeProfileVehicleBusOnCanA() so Chassis CAN B is never polluted.
static inline void cabinHeatObserve7ffCanA(const struct can_frame &src, bool needRearEnable) {
  if (!activeProfileVehicleBusOnCanA()) return;
  if ((src.can_id & 0xC0000000UL) != 0u || src.can_dlc != 8u) return;
  if ((uint16_t)(src.can_id & 0x7FFu) != CABIN_HEAT_GTW_CONFIG_CAN_ID) return;

  const uint32_t now = (uint32_t)millis();
  portENTER_CRITICAL(&swHeatMux);
  swHeatState.any7ffValid = true;
  swHeatState.lastAny7ffMs = now;
  if (src.data[0] != 0x02u) {
    portEXIT_CRITICAL(&swHeatMux);
    return;
  }
  swHeatState.gtwMux2Valid = true;
  swHeatState.lastGtwMux2Ms = now;
  memcpy(swHeatState.gtwMux2Raw, src.data, 8u);
  swHeatState.gtwRearEn = (src.data[1] & 0x04u) != 0u;
  swHeatState.gtwSteerEn = (src.data[4] & 0x02u) != 0u;
  const bool needSteer = steeringWheelHeatModeDemandsPowerPure(swHeatState.targetMode);
  portEXIT_CRITICAL(&swHeatMux);

  uint8_t outData[8] = {};
  if (!cabinHeatPrepare7ffMux2Pure(needSteer, needRearEnable, src.data, 8u, outData)) return;
  cabinHeatSend7ff(false, outData, canTxEpochSnapshot(), true);
}

static inline void cabinHeatObserve7ffCanB(const twai_message_t &src, bool needRearEnable) {
  if (!activeProfileVehicleBusOnCanB()) return;
  if (src.extd || src.rtr || src.data_length_code != 8u) return;
  if ((uint16_t)(src.identifier & 0x7FFu) != CABIN_HEAT_GTW_CONFIG_CAN_ID) return;

  const uint32_t now = (uint32_t)millis();
  portENTER_CRITICAL(&swHeatMux);
  swHeatState.any7ffValid = true;
  swHeatState.lastAny7ffMs = now;
  if (src.data[0] != 0x02u) {
    portEXIT_CRITICAL(&swHeatMux);
    return;
  }
  swHeatState.gtwMux2Valid = true;
  swHeatState.lastGtwMux2Ms = now;
  memcpy(swHeatState.gtwMux2Raw, src.data, 8u);
  swHeatState.gtwRearEn = (src.data[1] & 0x04u) != 0u;
  swHeatState.gtwSteerEn = (src.data[4] & 0x02u) != 0u;
  const bool needSteer = steeringWheelHeatModeDemandsPowerPure(swHeatState.targetMode);
  portEXIT_CRITICAL(&swHeatMux);

  uint8_t outData[8] = {};
  if (!cabinHeatPrepare7ffMux2Pure(needSteer, needRearEnable, src.data, 8u, outData)) return;
  cabinHeatSend7ff(true, outData, canTxEpochSnapshot(), true);
}

// Service pending one-shot immediate TX + phase-anchored, 25 ms-paced refreshes
// for 0x7FF mux2 (+40..70 ms after any 0x7FF RX), 0x294, and 0x3B3 on CAN A.
static inline void steeringWheelHeatServiceCanA(bool needRearEnable) {
  if (!activeProfileVehicleBusOnCanA()) return;
  const uint32_t now = (uint32_t)millis();
  bool pending = false;
  uint8_t prevMode = SWHEAT_MODE_STOCK;
  uint8_t mode = SWHEAT_MODE_STOCK;
  bool stockValid = false;
  uint32_t lastStockMs = 0u;
  uint8_t cachedStock[8] = {};
  bool gtwMux2Valid = false;
  uint32_t lastGtwMux2Ms = 0u;
  uint8_t cachedGtwMux2[8] = {};
  bool any7ffValid = false;
  uint32_t lastAny7ffMs = 0u;
  bool last7ffTxValid = false;
  uint32_t last7ffTxMs = 0u;

  portENTER_CRITICAL(&swHeatMux);
  mode = swHeatState.targetMode;
  stockValid = swHeatState.stockValid;
  lastStockMs = swHeatState.lastStockMs;
  memcpy(cachedStock, swHeatState.stockRaw, STEERING_WHEEL_HEAT_DLC);
  gtwMux2Valid = swHeatState.gtwMux2Valid;
  lastGtwMux2Ms = swHeatState.lastGtwMux2Ms;
  memcpy(cachedGtwMux2, swHeatState.gtwMux2Raw, 8u);
  any7ffValid = swHeatState.any7ffValid;
  lastAny7ffMs = swHeatState.lastAny7ffMs;
  last7ffTxValid = swHeatState.last7ffTxValid;
  last7ffTxMs = swHeatState.last7ffTxMs;
  if (swHeatState.immediatePending) {
    pending = true;
    swHeatState.immediatePending = false;
    prevMode = swHeatState.prevModeForImmediate;
  }
  portEXIT_CRITICAL(&swHeatMux);

  if (pending) {
    uint8_t outData[8] = {};
    if (steeringWheelHeatPrepareImmediateFramePure(
            prevMode, mode, stockValid, lastStockMs, now, cachedStock, outData)) {
      portENTER_CRITICAL(&swHeatMux);
      swHeatState.stock294RefreshStep = cabinHeatAnchoredStepForAgePure(lastStockMs, now);
      portEXIT_CRITICAL(&swHeatMux);
      steeringWheelHeatTransmitCanA(outData, canTxEpochSnapshot(), true, false);
    } else if (mode != SWHEAT_MODE_STOCK &&
               !steeringWheelHeatStockFreshPure(stockValid, lastStockMs, now)) {
      portENTER_CRITICAL(&swHeatMux);
      swHeatState.staleSkipCount++;
      portEXIT_CRITICAL(&swHeatMux);
    }
  }

  const uint32_t now7ff = (uint32_t)millis();
  if (!cabinHeatCanTransmitNow(false, false, now7ff)) {
    portENTER_CRITICAL(&swHeatMux);
    swHeatState.autoRefresh.valid = false;
    portEXIT_CRITICAL(&swHeatMux);
    return;
  }

  // 1) Priority 1: phase-anchored 0x7FF mux2 refresh (+40..70 ms after any 0x7FF RX)
  const bool needSteer = steeringWheelHeatModeDemandsPowerPure(mode);
  if ((needSteer || needRearEnable) &&
      cabinHeatPeriodicPacingReady(false, now7ff) &&
      cabinHeat7ffRefreshDuePure(gtwMux2Valid, lastGtwMux2Ms, any7ffValid,
                                 lastAny7ffMs, last7ffTxValid, last7ffTxMs, now7ff)) {
    uint8_t out7ff[8] = {};
    if (cabinHeatPrepare7ffMux2Pure(needSteer, needRearEnable, cachedGtwMux2, 8u, out7ff)) {
      cabinHeatSend7ff(false, out7ff, canTxEpochSnapshot(), false);
    }
  }

  // 2) Priority 2: phase-anchored multi-cycle 0x294 refresh (paced >= 25 ms)
  const uint32_t now294 = (uint32_t)millis();
  if (mode != SWHEAT_MODE_STOCK &&
      cabinHeatCanTransmitNow(false, false, now294) &&
      cabinHeatPeriodicPacingReady(false, now294)) {
    bool refresh294 = false;
    portENTER_CRITICAL(&swHeatMux);
    if (swHeatState.stockValid) {
      refresh294 = cabinHeatAnchoredRefreshDuePure(
          swHeatState.stockValid, swHeatState.lastStockMs,
          swHeatState.stock294RefreshStep, now294);
    }
    portEXIT_CRITICAL(&swHeatMux);
    if (refresh294) {
      uint8_t out294[8] = {};
      if (steeringWheelHeatPrepareFollowFramePure(mode, cachedStock, 8u, out294)) {
        steeringWheelHeatTransmitCanA(out294, canTxEpochSnapshot(), false, false);
      }
    }
  }

  // 3) Priority 3: phase-anchored multi-cycle 0x3B3 AUTO refresh (paced >= 25 ms)
  if (mode == SWHEAT_MODE_AUTO) steeringWheelHeatService3b3(false);
}

// Service pending one-shot immediate TX + phase-anchored, 25 ms-paced refreshes
// for 0x7FF mux2 (+40..70 ms after any 0x7FF RX), 0x294, and 0x3B3 on CAN B.
static inline void steeringWheelHeatServiceCanB(bool needRearEnable) {
  if (!activeProfileVehicleBusOnCanB()) return;
  const uint32_t now = (uint32_t)millis();
  bool pending = false;
  uint8_t prevMode = SWHEAT_MODE_STOCK;
  uint8_t mode = SWHEAT_MODE_STOCK;
  bool stockValid = false;
  uint32_t lastStockMs = 0u;
  uint8_t cachedStock[8] = {};
  bool gtwMux2Valid = false;
  uint32_t lastGtwMux2Ms = 0u;
  uint8_t cachedGtwMux2[8] = {};
  bool any7ffValid = false;
  uint32_t lastAny7ffMs = 0u;
  bool last7ffTxValid = false;
  uint32_t last7ffTxMs = 0u;

  portENTER_CRITICAL(&swHeatMux);
  mode = swHeatState.targetMode;
  stockValid = swHeatState.stockValid;
  lastStockMs = swHeatState.lastStockMs;
  memcpy(cachedStock, swHeatState.stockRaw, STEERING_WHEEL_HEAT_DLC);
  gtwMux2Valid = swHeatState.gtwMux2Valid;
  lastGtwMux2Ms = swHeatState.lastGtwMux2Ms;
  memcpy(cachedGtwMux2, swHeatState.gtwMux2Raw, 8u);
  any7ffValid = swHeatState.any7ffValid;
  lastAny7ffMs = swHeatState.lastAny7ffMs;
  last7ffTxValid = swHeatState.last7ffTxValid;
  last7ffTxMs = swHeatState.last7ffTxMs;
  if (swHeatState.immediatePending) {
    pending = true;
    swHeatState.immediatePending = false;
    prevMode = swHeatState.prevModeForImmediate;
  }
  portEXIT_CRITICAL(&swHeatMux);

  if (pending) {
    uint8_t outData[8] = {};
    if (steeringWheelHeatPrepareImmediateFramePure(
            prevMode, mode, stockValid, lastStockMs, now, cachedStock, outData)) {
      portENTER_CRITICAL(&swHeatMux);
      swHeatState.stock294RefreshStep = cabinHeatAnchoredStepForAgePure(lastStockMs, now);
      portEXIT_CRITICAL(&swHeatMux);
      steeringWheelHeatTransmitCanB(outData, canTxEpochSnapshot(), true, false);
    } else if (mode != SWHEAT_MODE_STOCK &&
               !steeringWheelHeatStockFreshPure(stockValid, lastStockMs, now)) {
      portENTER_CRITICAL(&swHeatMux);
      swHeatState.staleSkipCount++;
      portEXIT_CRITICAL(&swHeatMux);
    }
  }

  const uint32_t now7ff = (uint32_t)millis();
  if (!cabinHeatCanTransmitNow(true, false, now7ff)) {
    portENTER_CRITICAL(&swHeatMux);
    swHeatState.autoRefresh.valid = false;
    portEXIT_CRITICAL(&swHeatMux);
    return;
  }

  // 1) Priority 1: phase-anchored 0x7FF mux2 refresh (+40..70 ms after any 0x7FF RX)
  const bool needSteer = steeringWheelHeatModeDemandsPowerPure(mode);
  if ((needSteer || needRearEnable) &&
      cabinHeatPeriodicPacingReady(true, now7ff) &&
      cabinHeat7ffRefreshDuePure(gtwMux2Valid, lastGtwMux2Ms, any7ffValid,
                                 lastAny7ffMs, last7ffTxValid, last7ffTxMs, now7ff)) {
    uint8_t out7ff[8] = {};
    if (cabinHeatPrepare7ffMux2Pure(needSteer, needRearEnable, cachedGtwMux2, 8u, out7ff)) {
      cabinHeatSend7ff(true, out7ff, canTxEpochSnapshot(), false);
    }
  }

  // 2) Priority 2: phase-anchored multi-cycle 0x294 refresh (paced >= 25 ms)
  const uint32_t now294 = (uint32_t)millis();
  if (mode != SWHEAT_MODE_STOCK &&
      cabinHeatCanTransmitNow(true, false, now294) &&
      cabinHeatPeriodicPacingReady(true, now294)) {
    bool refresh294 = false;
    portENTER_CRITICAL(&swHeatMux);
    if (swHeatState.stockValid) {
      refresh294 = cabinHeatAnchoredRefreshDuePure(
          swHeatState.stockValid, swHeatState.lastStockMs,
          swHeatState.stock294RefreshStep, now294);
    }
    portEXIT_CRITICAL(&swHeatMux);
    if (refresh294) {
      uint8_t out294[8] = {};
      if (steeringWheelHeatPrepareFollowFramePure(mode, cachedStock, 8u, out294)) {
        steeringWheelHeatTransmitCanB(out294, canTxEpochSnapshot(), false, false);
      }
    }
  }

  // 3) Priority 3: phase-anchored multi-cycle 0x3B3 AUTO refresh (paced >= 25 ms)
  if (mode == SWHEAT_MODE_AUTO) steeringWheelHeatService3b3(true);
}

static inline String steeringWheelHeatStatusJson() {
  SteeringWheelHeatState s = {};
  portENTER_CRITICAL(&swHeatMux);
  s = swHeatState;
  portEXIT_CRITICAL(&swHeatMux);

  const uint32_t now = (uint32_t)millis();
  const bool supported = activeProfileSteeringHeatSupported();
  const bool stockFresh = steeringWheelHeatStockFreshPure(s.stockValid, s.lastStockMs, now);
  const uint32_t stockAgeMs = s.stockValid ? (uint32_t)(now - s.lastStockMs) : 0xFFFFFFFFu;
  const uint32_t lastTxAgeMs = s.lastTxValid ? (uint32_t)(now - s.lastTxMs) : 0xFFFFFFFFu;
  const bool onCanB = activeProfileVehicleBusOnCanB();
  const CabinHeatBusHealthPure health =
      supported ? cabinHeatEvaluateBusHealth(onCanB, now) : CABIN_HEAT_BUS_BLOCKED;
  const uint8_t busIdx = onCanB ? 1u : 0u;
  const bool cooldown = cabinHeatHwTxCooldownActivePure(
      s.hwTxFailActive[busIdx], s.lastHwTxFailMs[busIdx], now);
  const bool busHealthy = supported && !canUsbPassive() && !canTxAdministrativeHold &&
                          !otaInProgress && !cooldown &&
                          (health == CABIN_HEAT_BUS_HEALTHY);
  const bool degradedSelfHeal = supported && !canUsbPassive() && !canTxAdministrativeHold &&
                                !otaInProgress && (health == CABIN_HEAT_BUS_DEGRADED);
  const bool overrideActive = supported && (s.targetMode != SWHEAT_MODE_STOCK);
  const bool txActive = overrideActive && stockFresh && (busHealthy || degradedSelfHeal);

  uint8_t stockAuto = 0u;
  uint8_t stockLevel = 0u;
  if (s.stockValid) {
    steeringWheelHeatDecodeByte1Pure(s.stockRaw[1], stockAuto, stockLevel);
  }

  char stockHex[24] = "";
  char lastTxHex[24] = "";
  if (s.stockValid) steeringWheelHeatFormatHex8(s.stockRaw, stockHex);
  if (s.lastTxValid) steeringWheelHeatFormatHex8(s.lastTxRaw, lastTxHex);

  const char *busName = activeProfileVehicleBusOnCanA()
                            ? "CAN A (BODY)"
                            : (activeProfileVehicleBusOnCanB() ? "CAN B (VH)" : "UNAVAILABLE");
  const char *stateLabel = !supported
                               ? "UNSUPPORTED"
                               : (canUsbPassive()
                                      ? "PASSIVE"
                                      : (!overrideActive
                                             ? "STOCK"
                                             : (!stockFresh
                                                    ? "WAITING_0x294"
                                                    : (busHealthy
                                                           ? "ACTIVE"
                                                           : (degradedSelfHeal
                                                                  ? "DEGRADED_SELF_HEAL"
                                                                  : "BUS_SETTLE_OR_BACKOFF")))));

  String j;
  j.reserve(600);
  JsonWriterArduino jw(j);
  jw.boolean("ok", true);
  jw.boolean("supported", supported);
  jw.string("bus", busName);
  jw.string("state", stateLabel);
  jw.boolean("busHealthy", busHealthy);
  jw.u32("mode", (uint32_t)s.targetMode);
  jw.string("modeName", steeringWheelHeatModeNamePure(s.targetMode));
  jw.boolean("overrideActive", overrideActive);
  jw.boolean("txActive", txActive);
  jw.boolean("passive", canUsbPassive());
  jw.u32("timeoutMs", STEERING_WHEEL_HEAT_STOCK_TIMEOUT_MS);
  jw.boolean("stockValid", s.stockValid);
  jw.boolean("stockFresh", stockFresh);
  jw.u32("stockRx", s.stockRxCount);
  jw.u32("stockAgeMs", stockAgeMs);
  jw.u32("stockByte1", s.stockValid ? (uint32_t)s.stockRaw[1] : 0u);
  jw.u32("stockAuto", (uint32_t)stockAuto);
  jw.u32("stockLevel", (uint32_t)stockLevel);
  jw.string("stockModeName", s.stockValid ? steeringWheelHeatDecodedNamePure(s.stockRaw[1]) : "NONE");
  jw.string("stockRaw", s.stockValid ? stockHex : "");
  jw.boolean("lastTxValid", s.lastTxValid);
  jw.u32("lastTxAgeMs", lastTxAgeMs);
  jw.string("lastTxRaw", s.lastTxValid ? lastTxHex : "");
  jw.u32("txOk", s.txOk);
  jw.u32("txFail", s.txFail);
  jw.u32("followTxOk", s.followTxOk);
  jw.u32("followTxFail", s.followTxFail);
  jw.u32("immediateTxOk", s.immediateTxOk);
  jw.u32("immediateTxFail", s.immediateTxFail);
  jw.u32("blocked", s.blockedCount);
  jw.u32("staleSkip", s.staleSkipCount);
  jw.boolean("vc343Valid", s.vc343Valid);
  jw.u32("vc343AgeMs", s.vc343Valid ? (uint32_t)(now - s.vc343Ms) : 0xFFFFFFFFu);
  jw.u32("vc343Samples", s.vc343Samples);
  jw.u32("vc343Nonzero", s.vc343Nonzero);
  jw.u32("auto3b3TxOk", s.auto3b3TxOk);
  jw.boolean("vcIsReq", s.vcIsReq);
  jw.u32("vcDcTgt", s.vc343Valid ? (uint32_t)s.vcDcTgt : 127u);
  jw.boolean("vc243Valid", s.vc243Valid);
  jw.u32("vcStatus", (uint32_t)s.vcStatus);
  jw.boolean("gtwMux2Valid", s.gtwMux2Valid);
  jw.boolean("gtwSteerEn", s.gtwSteerEn);
  jw.boolean("gtwRearEn", s.gtwRearEn);
  jw.u32("cfg7ffTxOk", s.cfg7ffTxOk);
  jw.u32("cfg7ffTxFail", s.cfg7ffTxFail);
  jw.u32("cfg3b3TxOk", s.cfg3b3TxOk);
  jw.u32("cfg3b3TxFail", s.cfg3b3TxFail);
  jw.finish();
  return j;
}
