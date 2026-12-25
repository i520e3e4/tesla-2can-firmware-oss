#pragma once
#include <Arduino.h>
#include <stdint.h>
#include <string.h>
#include "rear_seat_heat_pure.h"
#include "json_writer_arduino.h"

// ─────────────────────────────────────────────────────────────
// Rear Seat Heating Runtime (0x273 UI_vehicleControl)
//
// Bus routing (reuses vehicle_profile.h Vehicle/Body bus resolver):
//   - STANDARD_BODY_CHASSIS -> CAN A (MCP2515)
//   - YL_PARTY_VH           -> CAN B (TWAI)
//   - PARTY_CHASSIS / Model S -> unsupported (never transmits)
//
// Safety invariants:
//   - Volatile RAM-only target modes; all 3 seats boot to RSEAT_MODE_STOCK.
//   - Never writes to NVS/flash.
//   - A momentary command invalidates the previous TX template immediately.
//     Keep the latest received frame for diagnostics only until a safe RX.
//   - Never transmits in USB passive mode, OTA, administrative hold, or when
//     no safe stock 0x273 has been received within 3 s.
// ─────────────────────────────────────────────────────────────

static portMUX_TYPE rearSeatHeatMux = portMUX_INITIALIZER_UNLOCKED;

struct RearSeatHeatState {
  RearSeatHeatTargetsPure targets;
  RearSeatHeatTargetsPure prevTargetsForImmediate;
  bool immediatePending;

  bool stockValid;
  bool safeTemplateValid;
  uint8_t safeRefreshStep;
  uint32_t stockRxCount;
  uint32_t lastStockMs;
  uint32_t lastSafeTemplateMs;
  uint8_t stockRaw[8];
  uint8_t safeTemplateRaw[8];

  bool lastTxValid;
  uint32_t lastTxMs;
  uint8_t lastTxRaw[8];

  uint32_t txOk;
  uint32_t txFail;
  uint32_t followTxOk;
  uint32_t immediateTxOk;
  uint32_t blockedCount;
  uint32_t unsafeSkipCount;
  uint32_t staleSkipCount;
  uint32_t lastKeepaliveMs;
};

static RearSeatHeatState rearSeatHeatState = {};

static inline void rearSeatHeatFormatHex8(const uint8_t data[8], char out[24]) {
  snprintf(out, 24, "%02X %02X %02X %02X %02X %02X %02X %02X",
           (unsigned)data[0], (unsigned)data[1], (unsigned)data[2], (unsigned)data[3],
           (unsigned)data[4], (unsigned)data[5], (unsigned)data[6], (unsigned)data[7]);
}

static inline RearSeatHeatTargetsPure rearSeatHeatGetTargets() {
  portENTER_CRITICAL(&rearSeatHeatMux);
  const RearSeatHeatTargetsPure t = rearSeatHeatState.targets;
  portEXIT_CRITICAL(&rearSeatHeatMux);
  return t;
}

static inline bool rearSeatHeatDemandsPower() {
  const RearSeatHeatTargetsPure t = rearSeatHeatGetTargets();
  return t.left >= RSEAT_MODE_L1 || t.center >= RSEAT_MODE_L1 || t.right >= RSEAT_MODE_L1;
}

static inline bool rearSeatHeatSetZoneMode(uint8_t zone, uint8_t mode) {
  if (!rearSeatHeatModeValidPure(mode) || zone > (uint8_t)RSEAT_ZONE_ALL) return false;
  if (mode != RSEAT_MODE_STOCK && !activeProfileSteeringHeatSupported()) {
    portENTER_CRITICAL(&rearSeatHeatMux);
    rearSeatHeatState.blockedCount++;
    portEXIT_CRITICAL(&rearSeatHeatMux);
    return false;
  }
  portENTER_CRITICAL(&rearSeatHeatMux);
  const RearSeatHeatTargetsPure prev = rearSeatHeatState.targets;
  if (zone == RSEAT_ZONE_LEFT || zone == RSEAT_ZONE_ALL) rearSeatHeatState.targets.left = mode;
  if (zone == RSEAT_ZONE_CENTER || zone == RSEAT_ZONE_ALL) rearSeatHeatState.targets.center = mode;
  if (zone == RSEAT_ZONE_RIGHT || zone == RSEAT_ZONE_ALL) rearSeatHeatState.targets.right = mode;
  rearSeatHeatState.prevTargetsForImmediate = prev;
  rearSeatHeatState.immediatePending = true;
  portEXIT_CRITICAL(&rearSeatHeatMux);
  return true;
}

static inline void rearSeatHeatTransmitCanA(
    const uint8_t payload[8], uint32_t txEpoch, bool isImmediate, bool isRxFollow) {
  const uint32_t nowGate = (uint32_t)millis();
  if (!cabinHeatCanTransmitNow(false, isRxFollow, nowGate)) {
    portENTER_CRITICAL(&rearSeatHeatMux);
    rearSeatHeatState.blockedCount++;
    portEXIT_CRITICAL(&rearSeatHeatMux);
    return;
  }
  struct can_frame out = {};
  out.can_id = REAR_SEAT_HEAT_CAN_ID;
  out.can_dlc = REAR_SEAT_HEAT_DLC;
  memcpy(out.data, payload, REAR_SEAT_HEAT_DLC);

  MCP2515::ERROR mcpErr = MCP2515::ERROR_FAIL;
  const bool attempted = canTxMcpSend(&out, txEpoch, mcpErr, nullptr);
  const bool ok = attempted && (mcpErr == MCP2515::ERROR_OK);
  const uint32_t now = (uint32_t)millis();

  if (attempted) cabinHeatRecordHwTxResult(false, ok, now);

  portENTER_CRITICAL(&rearSeatHeatMux);
  if (!attempted) {
    rearSeatHeatState.blockedCount++;
  } else if (ok) {
    rearSeatHeatState.txOk++;
    if (isImmediate) rearSeatHeatState.immediateTxOk++;
    else rearSeatHeatState.followTxOk++;
    memcpy(rearSeatHeatState.lastTxRaw, payload, REAR_SEAT_HEAT_DLC);
    rearSeatHeatState.lastTxMs = now;
    rearSeatHeatState.lastTxValid = true;
    mcpTxOk++;
    mcpTxFailConsecutive = 0;
  } else {
    rearSeatHeatState.txFail++;
    mcpTxFail++;
    if (mcpTxFailConsecutive < 255) mcpTxFailConsecutive++;
  }
  portEXIT_CRITICAL(&rearSeatHeatMux);
}

static inline void rearSeatHeatTransmitCanB(
    const uint8_t payload[8], uint32_t txEpoch, bool isImmediate, bool isRxFollow) {
  const uint32_t nowGate = (uint32_t)millis();
  if (!cabinHeatCanTransmitNow(true, isRxFollow, nowGate)) {
    portENTER_CRITICAL(&rearSeatHeatMux);
    rearSeatHeatState.blockedCount++;
    portEXIT_CRITICAL(&rearSeatHeatMux);
    return;
  }
  twai_message_t out = {};
  out.identifier = REAR_SEAT_HEAT_CAN_ID;
  out.data_length_code = REAR_SEAT_HEAT_DLC;
  out.flags = 0;
  memcpy(out.data, payload, REAR_SEAT_HEAT_DLC);

  const esp_err_t err = canTxTwaiTransmitWithMask(&out, txEpoch, CAN_TX_FRESH_VH);
  const bool ok = (err == ESP_OK);
  const uint32_t now = (uint32_t)millis();

  cabinHeatRecordHwTxResult(true, ok, now);

  portENTER_CRITICAL(&rearSeatHeatMux);
  if (ok) {
    rearSeatHeatState.txOk++;
    if (isImmediate) rearSeatHeatState.immediateTxOk++;
    else rearSeatHeatState.followTxOk++;
    memcpy(rearSeatHeatState.lastTxRaw, payload, REAR_SEAT_HEAT_DLC);
    rearSeatHeatState.lastTxMs = now;
    rearSeatHeatState.lastTxValid = true;
  } else {
    rearSeatHeatState.txFail++;
  }
  portEXIT_CRITICAL(&rearSeatHeatMux);
}

static inline void rearSeatHeatObserveCanA(const struct can_frame &src) {
  if (!activeProfileVehicleBusOnCanA()) return;
  if ((src.can_id & 0xC0000000UL) != 0u) return;
  if ((uint16_t)(src.can_id & 0x7FFu) != REAR_SEAT_HEAT_CAN_ID) return;
  if (src.can_dlc != REAR_SEAT_HEAT_DLC) return;

  const uint32_t now = (uint32_t)millis();
  const bool isSafe = rearSeatHeatStockFrameSafePure(src.data);
  RearSeatHeatTargetsPure targets = {};

  portENTER_CRITICAL(&rearSeatHeatMux);
  rearSeatHeatState.stockValid = true;
  rearSeatHeatState.stockRxCount++;
  rearSeatHeatState.lastStockMs = now;
  memcpy(rearSeatHeatState.stockRaw, src.data, REAR_SEAT_HEAT_DLC);
  rearSeatHeatState.safeTemplateValid = isSafe;
  if (isSafe) {
    rearSeatHeatState.lastSafeTemplateMs = now;
    rearSeatHeatState.safeRefreshStep = 0u;
    memcpy(rearSeatHeatState.safeTemplateRaw, src.data, REAR_SEAT_HEAT_DLC);
  } else {
    rearSeatHeatState.safeRefreshStep = CABIN_HEAT_ANCHORED_MAX_STEPS;
  }
  targets = rearSeatHeatState.targets;
  portEXIT_CRITICAL(&rearSeatHeatMux);

  if (canUsbPassive()) return;
  uint8_t outData[8] = {};
  bool unsafeSkipped = false;
  if (!rearSeatHeatPrepareFollowFramePure(
          targets, src.data, src.can_dlc, outData, &unsafeSkipped)) {
    if (unsafeSkipped) {
      portENTER_CRITICAL(&rearSeatHeatMux);
      rearSeatHeatState.unsafeSkipCount++;
      portEXIT_CRITICAL(&rearSeatHeatMux);
    }
    return;
  }
  const uint32_t txEpoch = canTxEpochSnapshot();
  rearSeatHeatTransmitCanA(outData, txEpoch, false, true);
}

static inline void rearSeatHeatObserveCanB(const twai_message_t &src) {
  if (!activeProfileVehicleBusOnCanB()) return;
  if (src.extd || src.rtr) return;
  if ((uint16_t)(src.identifier & 0x7FFu) != REAR_SEAT_HEAT_CAN_ID) return;
  if (src.data_length_code != REAR_SEAT_HEAT_DLC) return;

  const uint32_t now = (uint32_t)millis();
  const bool isSafe = rearSeatHeatStockFrameSafePure(src.data);
  RearSeatHeatTargetsPure targets = {};

  portENTER_CRITICAL(&rearSeatHeatMux);
  rearSeatHeatState.stockValid = true;
  rearSeatHeatState.stockRxCount++;
  rearSeatHeatState.lastStockMs = now;
  memcpy(rearSeatHeatState.stockRaw, src.data, REAR_SEAT_HEAT_DLC);
  rearSeatHeatState.safeTemplateValid = isSafe;
  if (isSafe) {
    rearSeatHeatState.lastSafeTemplateMs = now;
    rearSeatHeatState.safeRefreshStep = 0u;
    memcpy(rearSeatHeatState.safeTemplateRaw, src.data, REAR_SEAT_HEAT_DLC);
  } else {
    rearSeatHeatState.safeRefreshStep = CABIN_HEAT_ANCHORED_MAX_STEPS;
  }
  targets = rearSeatHeatState.targets;
  portEXIT_CRITICAL(&rearSeatHeatMux);

  if (canUsbPassive()) return;
  uint8_t outData[8] = {};
  bool unsafeSkipped = false;
  if (!rearSeatHeatPrepareFollowFramePure(
          targets, src.data, (uint8_t)src.data_length_code, outData, &unsafeSkipped)) {
    if (unsafeSkipped) {
      portENTER_CRITICAL(&rearSeatHeatMux);
      rearSeatHeatState.unsafeSkipCount++;
      portEXIT_CRITICAL(&rearSeatHeatMux);
    }
    return;
  }
  const uint32_t txEpoch = canTxEpochSnapshot();
  rearSeatHeatTransmitCanB(outData, txEpoch, false, true);
}

static inline void rearSeatHeatServiceCanA() {
  if (!activeProfileVehicleBusOnCanA()) return;
  const uint32_t now = (uint32_t)millis();
  bool pending = false;
  RearSeatHeatTargetsPure prev = {}, cur = {};
  bool safeValid = false;
  uint32_t lastSafeMs = 0u;
  uint8_t cached[8] = {};

  portENTER_CRITICAL(&rearSeatHeatMux);
  cur = rearSeatHeatState.targets;
  safeValid = rearSeatHeatState.safeTemplateValid;
  lastSafeMs = rearSeatHeatState.lastSafeTemplateMs;
  memcpy(cached, rearSeatHeatState.safeTemplateRaw, REAR_SEAT_HEAT_DLC);
  if (rearSeatHeatState.immediatePending) {
    pending = true;
    rearSeatHeatState.immediatePending = false;
    prev = rearSeatHeatState.prevTargetsForImmediate;
  }
  portEXIT_CRITICAL(&rearSeatHeatMux);

  if (pending) {
    uint8_t outData[8] = {};
    if (rearSeatHeatPrepareImmediateFramePure(
            prev, cur, safeValid, lastSafeMs, now, cached, outData)) {
      portENTER_CRITICAL(&rearSeatHeatMux);
      rearSeatHeatState.safeRefreshStep = cabinHeatAnchoredStepForAgePure(lastSafeMs, now);
      portEXIT_CRITICAL(&rearSeatHeatMux);
      rearSeatHeatTransmitCanA(outData, canTxEpochSnapshot(), true, false);
    } else if (rearSeatHeatAnyOverridePure(cur) &&
               !rearSeatHeatStockFreshPure(safeValid, lastSafeMs, now)) {
      portENTER_CRITICAL(&rearSeatHeatMux);
      rearSeatHeatState.staleSkipCount++;
      portEXIT_CRITICAL(&rearSeatHeatMux);
    }
  }

  const uint32_t now273 = (uint32_t)millis();
  if (!rearSeatHeatAnyOverridePure(cur) ||
      !cabinHeatCanTransmitNow(false, false, now273) ||
      !cabinHeatPeriodicPacingReady(false, now273)) {
    return;
  }
  bool refresh273 = false;
  portENTER_CRITICAL(&rearSeatHeatMux);
  if (rearSeatHeatState.safeTemplateValid) {
    refresh273 = cabinHeatAnchoredRefreshDuePure(
        rearSeatHeatState.safeTemplateValid, rearSeatHeatState.lastSafeTemplateMs,
        rearSeatHeatState.safeRefreshStep, now273, REAR_SEAT_HEAT_STOCK_TIMEOUT_MS);
  }
  portEXIT_CRITICAL(&rearSeatHeatMux);

  if (refresh273) {
    uint8_t outData[8] = {};
    if (rearSeatHeatPrepareFollowFramePure(cur, cached, 8u, outData)) {
      rearSeatHeatTransmitCanA(outData, canTxEpochSnapshot(), false, false);
    }
  }
}

static inline void rearSeatHeatServiceCanB() {
  if (!activeProfileVehicleBusOnCanB()) return;
  const uint32_t now = (uint32_t)millis();
  bool pending = false;
  RearSeatHeatTargetsPure prev = {}, cur = {};
  bool safeValid = false;
  uint32_t lastSafeMs = 0u;
  uint8_t cached[8] = {};

  portENTER_CRITICAL(&rearSeatHeatMux);
  cur = rearSeatHeatState.targets;
  safeValid = rearSeatHeatState.safeTemplateValid;
  lastSafeMs = rearSeatHeatState.lastSafeTemplateMs;
  memcpy(cached, rearSeatHeatState.safeTemplateRaw, REAR_SEAT_HEAT_DLC);
  if (rearSeatHeatState.immediatePending) {
    pending = true;
    rearSeatHeatState.immediatePending = false;
    prev = rearSeatHeatState.prevTargetsForImmediate;
  }
  portEXIT_CRITICAL(&rearSeatHeatMux);

  if (pending) {
    uint8_t outData[8] = {};
    if (rearSeatHeatPrepareImmediateFramePure(
            prev, cur, safeValid, lastSafeMs, now, cached, outData)) {
      portENTER_CRITICAL(&rearSeatHeatMux);
      rearSeatHeatState.safeRefreshStep = cabinHeatAnchoredStepForAgePure(lastSafeMs, now);
      portEXIT_CRITICAL(&rearSeatHeatMux);
      rearSeatHeatTransmitCanB(outData, canTxEpochSnapshot(), true, false);
    } else if (rearSeatHeatAnyOverridePure(cur) &&
               !rearSeatHeatStockFreshPure(safeValid, lastSafeMs, now)) {
      portENTER_CRITICAL(&rearSeatHeatMux);
      rearSeatHeatState.staleSkipCount++;
      portEXIT_CRITICAL(&rearSeatHeatMux);
    }
  }

  const uint32_t now273 = (uint32_t)millis();
  if (!rearSeatHeatAnyOverridePure(cur) ||
      !cabinHeatCanTransmitNow(true, false, now273) ||
      !cabinHeatPeriodicPacingReady(true, now273)) {
    return;
  }
  bool refresh273 = false;
  portENTER_CRITICAL(&rearSeatHeatMux);
  if (rearSeatHeatState.safeTemplateValid) {
    refresh273 = cabinHeatAnchoredRefreshDuePure(
        rearSeatHeatState.safeTemplateValid, rearSeatHeatState.lastSafeTemplateMs,
        rearSeatHeatState.safeRefreshStep, now273, REAR_SEAT_HEAT_STOCK_TIMEOUT_MS);
  }
  portEXIT_CRITICAL(&rearSeatHeatMux);

  if (refresh273) {
    uint8_t outData[8] = {};
    if (rearSeatHeatPrepareFollowFramePure(cur, cached, 8u, outData)) {
      rearSeatHeatTransmitCanB(outData, canTxEpochSnapshot(), false, false);
    }
  }
}

static inline String rearSeatHeatStatusJson() {
  RearSeatHeatState s = {};
  portENTER_CRITICAL(&rearSeatHeatMux);
  s = rearSeatHeatState;
  portEXIT_CRITICAL(&rearSeatHeatMux);

  const uint32_t now = (uint32_t)millis();
  const bool supported = activeProfileSteeringHeatSupported();
  const bool stockFresh = rearSeatHeatStockFreshPure(s.stockValid, s.lastStockMs, now);
  const uint32_t stockAgeMs = s.stockValid ? (uint32_t)(now - s.lastStockMs) : 0xFFFFFFFFu;
  const uint32_t lastTxAgeMs = s.lastTxValid ? (uint32_t)(now - s.lastTxMs) : 0xFFFFFFFFu;
  const bool overrideActive = supported && rearSeatHeatAnyOverridePure(s.targets);

  uint8_t stockL = 0u, stockC = 0u, stockR = 0u;
  if (s.stockValid) {
    rearSeatHeatDecodeStockPure(s.stockRaw, stockL, stockC, stockR);
  }

  char stockHex[24] = "";
  char lastTxHex[24] = "";
  if (s.stockValid) rearSeatHeatFormatHex8(s.stockRaw, stockHex);
  if (s.lastTxValid) rearSeatHeatFormatHex8(s.lastTxRaw, lastTxHex);

  const char *busName = activeProfileVehicleBusOnCanA()
                            ? "CAN A (BODY)"
                            : (activeProfileVehicleBusOnCanB() ? "CAN B (VH)" : "UNAVAILABLE");
  const char *stateLabel = !supported
                               ? "UNSUPPORTED"
                               : (canUsbPassive()
                                      ? "PASSIVE"
                                      : (!overrideActive
                                             ? "STOCK"
                                             : (stockFresh && s.safeTemplateValid ? "ACTIVE" : "WAITING_0x273")));

  String j;
  j.reserve(600);
  JsonWriterArduino jw(j);
  jw.boolean("ok", true);
  jw.boolean("supported", supported);
  jw.string("bus", busName);
  jw.string("state", stateLabel);
  jw.u32("left", (uint32_t)s.targets.left);
  jw.u32("center", (uint32_t)s.targets.center);
  jw.u32("right", (uint32_t)s.targets.right);
  jw.string("leftName", rearSeatHeatModeNamePure(s.targets.left));
  jw.string("centerName", rearSeatHeatModeNamePure(s.targets.center));
  jw.string("rightName", rearSeatHeatModeNamePure(s.targets.right));
  jw.boolean("overrideActive", overrideActive);
  jw.boolean("stockValid", s.stockValid);
  jw.boolean("stockFresh", stockFresh);
  jw.u32("stockRx", s.stockRxCount);
  jw.u32("stockAgeMs", stockAgeMs);
  jw.u32("stockLeft", (uint32_t)stockL);
  jw.u32("stockCenter", (uint32_t)stockC);
  jw.u32("stockRight", (uint32_t)stockR);
  jw.string("stockRaw", s.stockValid ? stockHex : "");
  jw.boolean("lastTxValid", s.lastTxValid);
  jw.u32("lastTxAgeMs", lastTxAgeMs);
  jw.string("lastTxRaw", s.lastTxValid ? lastTxHex : "");
  jw.u32("txOk", s.txOk);
  jw.u32("txFail", s.txFail);
  jw.u32("followTxOk", s.followTxOk);
  jw.u32("immediateTxOk", s.immediateTxOk);
  jw.u32("blocked", s.blockedCount);
  jw.u32("unsafeSkip", s.unsafeSkipCount);
  jw.u32("staleSkip", s.staleSkipCount);
  jw.finish();
  return j;
}
