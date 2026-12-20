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
//   - Volatile RAM-only target mode; defaults to SWHEAT_MODE_AUTO on boot.
//   - Never writes to NVS/flash.
//   - Never transmits in USB passive mode, OTA, administrative hold, or when
//     stock 0x294 has been silent for > 1500 ms.
//   - All physical CAN TX runs on the owning CAN task (canTaskMcp for CAN A,
//     canTaskTwai for CAN B); HTTP/BLE calls only latch the mode + a single-shot
//     immediate-send flag so Core 0 never contends with MCP2515 SPI.
// ─────────────────────────────────────────────────────────────

static portMUX_TYPE swHeatMux = portMUX_INITIALIZER_UNLOCKED;

struct SteeringWheelHeatState {
  uint8_t targetMode = SWHEAT_MODE_AUTO; // SteeringWheelHeatModePure (boot = AUTO)
  uint8_t prevModeForImmediate = SWHEAT_MODE_AUTO; // previous mode for one-shot immediate TX
  bool immediatePending;         // serviced on the owning CAN task

  bool stockValid;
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
  bool ctrl2Valid;
  uint32_t lastCtrl2Ms;
  uint8_t ctrl2Raw[8];
  uint32_t lastKeepaliveMs;
  uint32_t cfg7ffTxOk;
  uint32_t cfg7ffTxFail;
  uint32_t cfg3b3TxOk;
  uint32_t cfg3b3TxFail;
};

static SteeringWheelHeatState swHeatState = {};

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
  if (prev != mode || mode != SWHEAT_MODE_STOCK) {
    swHeatState.prevModeForImmediate = prev;
    swHeatState.immediatePending = true;
  }
  portEXIT_CRITICAL(&swHeatMux);
  return true;
}

// Internal TX helper on CAN A (MCP2515). Must only be called from canTaskMcp.
static inline void steeringWheelHeatTransmitCanA(
    const uint8_t payload[8], uint32_t txEpoch, bool isImmediate) {
  if (canUsbPassive() || canTxAdministrativeHold || otaInProgress) {
    portENTER_CRITICAL(&swHeatMux);
    swHeatState.blockedCount++;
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

  portENTER_CRITICAL(&swHeatMux);
  if (ok) {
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
    const uint8_t payload[8], uint32_t txEpoch, bool isImmediate) {
  if (canUsbPassive() || canTxAdministrativeHold || otaInProgress) {
    portENTER_CRITICAL(&swHeatMux);
    swHeatState.blockedCount++;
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

// Observe 0x294 / 0x3B3 / 0x343 / 0x243 on CAN A (Standard Body+Chassis). Runs on canTaskMcp.
static inline void steeringWheelHeatObserveCanA(const struct can_frame &src) {
  if (!activeProfileVehicleBusOnCanA()) return;
  if ((src.can_id & 0xC0000000UL) != 0u || src.can_dlc != STEERING_WHEEL_HEAT_DLC) return;
  const uint16_t id = (uint16_t)(src.can_id & 0x7FFu);

  if (id == VCRIGHT_STATUS_CAN_ID) {
    bool req = false;
    uint8_t dc = 127u;
    vcRightDecode343SteerHeatPure(src.data, req, dc);
    portENTER_CRITICAL(&swHeatMux);
    swHeatState.vc343Valid = true;
    swHeatState.vcIsReq = req;
    swHeatState.vcDcTgt = dc;
    portEXIT_CRITICAL(&swHeatMux);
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
  if (id == STEERING_WHEEL_HEAT_CTRL2_CAN_ID) {
    if ((src.data[0] & 0x03u) == 0u && (src.data[1] & 0x20u) == 0u) {
      const uint32_t c2Now = (uint32_t)millis();
      portENTER_CRITICAL(&swHeatMux);
      swHeatState.ctrl2Valid = true;
      swHeatState.lastCtrl2Ms = c2Now;
      memcpy(swHeatState.ctrl2Raw, src.data, 8u);
      portEXIT_CRITICAL(&swHeatMux);
    }
    if (canUsbPassive() || canTxAdministrativeHold || otaInProgress) return;
    const uint8_t mode = steeringWheelHeatGetMode();
    uint8_t outData[8] = {};
    if (!steeringWheelHeatPrepare3b3FollowPure(mode, src.data, src.can_dlc, outData)) return;
    struct can_frame out = {};
    out.can_id = STEERING_WHEEL_HEAT_CTRL2_CAN_ID;
    out.can_dlc = 8u;
    memcpy(out.data, outData, 8u);
    MCP2515::ERROR mcpErr = MCP2515::ERROR_FAIL;
    const bool attempted = canTxMcpSend(&out, canTxEpochSnapshot(), mcpErr, nullptr);
    const bool ok = attempted && (mcpErr == MCP2515::ERROR_OK);
    portENTER_CRITICAL(&swHeatMux);
    if (ok) { swHeatState.cfg3b3TxOk++; mcpTxOk++; mcpTxFailConsecutive = 0; }
    else { swHeatState.cfg3b3TxFail++; mcpTxFail++; if (mcpTxFailConsecutive < 255) mcpTxFailConsecutive++; }
    portEXIT_CRITICAL(&swHeatMux);
    return;
  }
  if (id != STEERING_WHEEL_HEAT_CAN_ID) return;

  const uint32_t now = (uint32_t)millis();
  uint8_t mode = SWHEAT_MODE_STOCK;
  portENTER_CRITICAL(&swHeatMux);
  swHeatState.stockValid = true;
  swHeatState.stockRxCount++;
  swHeatState.lastStockMs = now;
  memcpy(swHeatState.stockRaw, src.data, STEERING_WHEEL_HEAT_DLC);
  mode = swHeatState.targetMode;
  portEXIT_CRITICAL(&swHeatMux);

  if (canUsbPassive()) return;
  uint8_t outData[8] = {};
  if (!steeringWheelHeatPrepareFollowFramePure(mode, src.data, src.can_dlc, outData)) {
    return;
  }
  const uint32_t txEpoch = canTxEpochSnapshot();
  steeringWheelHeatTransmitCanA(outData, txEpoch, false);
}

// Observe 0x294 / 0x3B3 / 0x343 / 0x243 on CAN B (Model YL Party+VH). Runs on canTaskTwai.
static inline void steeringWheelHeatObserveCanB(const twai_message_t &src) {
  if (!activeProfileVehicleBusOnCanB()) return;
  if (src.extd || src.rtr || src.data_length_code != STEERING_WHEEL_HEAT_DLC) return;
  const uint16_t id = (uint16_t)(src.identifier & 0x7FFu);

  if (id == VCRIGHT_STATUS_CAN_ID) {
    bool req = false;
    uint8_t dc = 127u;
    vcRightDecode343SteerHeatPure(src.data, req, dc);
    portENTER_CRITICAL(&swHeatMux);
    swHeatState.vc343Valid = true;
    swHeatState.vcIsReq = req;
    swHeatState.vcDcTgt = dc;
    portEXIT_CRITICAL(&swHeatMux);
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
  if (id == STEERING_WHEEL_HEAT_CTRL2_CAN_ID) {
    if ((src.data[0] & 0x03u) == 0u && (src.data[1] & 0x20u) == 0u) {
      const uint32_t c2Now = (uint32_t)millis();
      portENTER_CRITICAL(&swHeatMux);
      swHeatState.ctrl2Valid = true;
      swHeatState.lastCtrl2Ms = c2Now;
      memcpy(swHeatState.ctrl2Raw, src.data, 8u);
      portEXIT_CRITICAL(&swHeatMux);
    }
    if (canUsbPassive() || canTxAdministrativeHold || otaInProgress) return;
    const uint8_t mode = steeringWheelHeatGetMode();
    uint8_t outData[8] = {};
    if (!steeringWheelHeatPrepare3b3FollowPure(mode, src.data, (uint8_t)src.data_length_code, outData)) return;
    twai_message_t out = {};
    out.identifier = STEERING_WHEEL_HEAT_CTRL2_CAN_ID;
    out.data_length_code = 8u;
    memcpy(out.data, outData, 8u);
    const esp_err_t err = canTxTwaiTransmitWithMask(&out, canTxEpochSnapshot(), CAN_TX_FRESH_VH);
    portENTER_CRITICAL(&swHeatMux);
    if (err == ESP_OK) swHeatState.cfg3b3TxOk++;
    else swHeatState.cfg3b3TxFail++;
    portEXIT_CRITICAL(&swHeatMux);
    return;
  }
  if (id != STEERING_WHEEL_HEAT_CAN_ID) return;

  const uint32_t now = (uint32_t)millis();
  uint8_t mode = SWHEAT_MODE_STOCK;
  portENTER_CRITICAL(&swHeatMux);
  swHeatState.stockValid = true;
  swHeatState.stockRxCount++;
  swHeatState.lastStockMs = now;
  memcpy(swHeatState.stockRaw, src.data, STEERING_WHEEL_HEAT_DLC);
  mode = swHeatState.targetMode;
  portEXIT_CRITICAL(&swHeatMux);

  if (canUsbPassive()) return;
  uint8_t outData[8] = {};
  if (!steeringWheelHeatPrepareFollowFramePure(
          mode, src.data, (uint8_t)src.data_length_code, outData)) {
    return;
  }
  const uint32_t txEpoch = canTxEpochSnapshot();
  steeringWheelHeatTransmitCanB(outData, txEpoch, false);
}

// On-demand 0x7FF mux2 heater enablement on CAN A & CAN B (never touches mux1/mux3).
static inline void cabinHeatObserve7ffCanA(const struct can_frame &src, bool needRearEnable) {
  if (!activeProfileSteeringHeatSupported()) return;
  if ((src.can_id & 0xC0000000UL) != 0u || src.can_dlc != 8u) return;
  if ((uint16_t)(src.can_id & 0x7FFu) != CABIN_HEAT_GTW_CONFIG_CAN_ID || src.data[0] != 0x02u) return;

  const uint32_t now = (uint32_t)millis();
  portENTER_CRITICAL(&swHeatMux);
  swHeatState.gtwMux2Valid = true;
  swHeatState.lastGtwMux2Ms = now;
  memcpy(swHeatState.gtwMux2Raw, src.data, 8u);
  swHeatState.gtwRearEn = (src.data[1] & 0x04u) != 0u;
  swHeatState.gtwSteerEn = (src.data[4] & 0x02u) != 0u;
  const bool needSteer = steeringWheelHeatModeDemandsPowerPure(swHeatState.targetMode);
  portEXIT_CRITICAL(&swHeatMux);

  if (canUsbPassive() || canTxAdministrativeHold || otaInProgress) return;
  uint8_t outData[8] = {};
  if (!cabinHeatPrepare7ffMux2Pure(needSteer, needRearEnable, src.data, 8u, outData)) return;
  struct can_frame out = {};
  out.can_id = CABIN_HEAT_GTW_CONFIG_CAN_ID;
  out.can_dlc = 8u;
  memcpy(out.data, outData, 8u);
  MCP2515::ERROR mcpErr = MCP2515::ERROR_FAIL;
  const bool attempted = canTxMcpSend(&out, canTxEpochSnapshot(), mcpErr, nullptr);
  const bool ok = attempted && (mcpErr == MCP2515::ERROR_OK);
  portENTER_CRITICAL(&swHeatMux);
  if (ok) { swHeatState.cfg7ffTxOk++; mcpTxOk++; mcpTxFailConsecutive = 0; }
  else { swHeatState.cfg7ffTxFail++; mcpTxFail++; if (mcpTxFailConsecutive < 255) mcpTxFailConsecutive++; }
  portEXIT_CRITICAL(&swHeatMux);
}

static inline void cabinHeatObserve7ffCanB(const twai_message_t &src, bool needRearEnable) {
  if (!activeProfileSteeringHeatSupported()) return;
  if (src.extd || src.rtr || src.data_length_code != 8u) return;
  if ((uint16_t)(src.identifier & 0x7FFu) != CABIN_HEAT_GTW_CONFIG_CAN_ID || src.data[0] != 0x02u) return;

  const uint32_t now = (uint32_t)millis();
  portENTER_CRITICAL(&swHeatMux);
  swHeatState.gtwMux2Valid = true;
  swHeatState.lastGtwMux2Ms = now;
  memcpy(swHeatState.gtwMux2Raw, src.data, 8u);
  swHeatState.gtwRearEn = (src.data[1] & 0x04u) != 0u;
  swHeatState.gtwSteerEn = (src.data[4] & 0x02u) != 0u;
  const bool needSteer = steeringWheelHeatModeDemandsPowerPure(swHeatState.targetMode);
  portEXIT_CRITICAL(&swHeatMux);

  if (canUsbPassive() || canTxAdministrativeHold || otaInProgress) return;
  uint8_t outData[8] = {};
  if (!cabinHeatPrepare7ffMux2Pure(needSteer, needRearEnable, src.data, 8u, outData)) return;
  twai_message_t out = {};
  out.identifier = CABIN_HEAT_GTW_CONFIG_CAN_ID;
  out.data_length_code = 8u;
  memcpy(out.data, outData, 8u);
  const esp_err_t err = canTxTwaiTransmitWithMask(&out, canTxEpochSnapshot(), CAN_TX_FRESH_VH);
  portENTER_CRITICAL(&swHeatMux);
  if (err == ESP_OK) swHeatState.cfg7ffTxOk++;
  else swHeatState.cfg7ffTxFail++;
  portEXIT_CRITICAL(&swHeatMux);
}

// Service pending one-shot immediate TX + 200 ms periodic keepalive on CAN A.
static inline void steeringWheelHeatServiceCanA(bool needRearEnable) {
  if (!activeProfileVehicleBusOnCanA()) return;
  const uint32_t now = (uint32_t)millis();
  bool pending = false;
  uint8_t prevMode = SWHEAT_MODE_STOCK;
  uint8_t mode = SWHEAT_MODE_STOCK;
  bool stockValid = false, gtwValid = false, ctrl2Valid = false;
  uint32_t lastStockMs = 0u, lastGtwMs = 0u, lastCtrl2Ms = 0u;
  uint8_t cachedStock[8] = {}, cachedGtw[8] = {}, cachedCtrl2[8] = {};
  bool doKeepalive = false;

  portENTER_CRITICAL(&swHeatMux);
  mode = swHeatState.targetMode;
  stockValid = swHeatState.stockValid;
  lastStockMs = swHeatState.lastStockMs;
  memcpy(cachedStock, swHeatState.stockRaw, STEERING_WHEEL_HEAT_DLC);
  gtwValid = swHeatState.gtwMux2Valid;
  lastGtwMs = swHeatState.lastGtwMux2Ms;
  memcpy(cachedGtw, swHeatState.gtwMux2Raw, 8u);
  ctrl2Valid = swHeatState.ctrl2Valid;
  lastCtrl2Ms = swHeatState.lastCtrl2Ms;
  memcpy(cachedCtrl2, swHeatState.ctrl2Raw, 8u);
  if (swHeatState.immediatePending) {
    pending = true;
    swHeatState.immediatePending = false;
    prevMode = swHeatState.prevModeForImmediate;
  }
  const bool needSteer = steeringWheelHeatModeDemandsPowerPure(mode);
  if ((mode != SWHEAT_MODE_STOCK || needRearEnable) &&
      (swHeatState.lastKeepaliveMs == 0u ||
       (uint32_t)(now - swHeatState.lastKeepaliveMs) >= CABIN_HEAT_KEEPALIVE_PERIOD_MS)) {
    swHeatState.lastKeepaliveMs = now ? now : 1u;
    doKeepalive = true;
  }
  portEXIT_CRITICAL(&swHeatMux);

  if (pending) {
    uint8_t outData[8] = {};
    if (steeringWheelHeatPrepareImmediateFramePure(
            prevMode, mode, stockValid, lastStockMs, now, cachedStock, outData)) {
      steeringWheelHeatTransmitCanA(outData, canTxEpochSnapshot(), true);
    } else if (mode != SWHEAT_MODE_STOCK &&
               !steeringWheelHeatStockFreshPure(stockValid, lastStockMs, now)) {
      portENTER_CRITICAL(&swHeatMux);
      swHeatState.staleSkipCount++;
      portEXIT_CRITICAL(&swHeatMux);
    }
  }

  if (!doKeepalive || canUsbPassive() || canTxAdministrativeHold || otaInProgress) return;
  const uint32_t txEpoch = canTxEpochSnapshot();

  // 1) Keep 0x7FF mux2 heater enablement fresh every 200 ms while stock is alive
  if ((needSteer || needRearEnable) && gtwValid &&
      (uint32_t)(now - lastGtwMs) <= CABIN_HEAT_GTW_TIMEOUT_MS) {
    uint8_t out7ff[8] = {};
    if (cabinHeatPrepare7ffMux2Pure(needSteer, needRearEnable, cachedGtw, 8u, out7ff)) {
      struct can_frame f = {};
      f.can_id = CABIN_HEAT_GTW_CONFIG_CAN_ID;
      f.can_dlc = 8u;
      memcpy(f.data, out7ff, 8u);
      MCP2515::ERROR mcpErr = MCP2515::ERROR_FAIL;
      const bool ok = canTxMcpSend(&f, txEpoch, mcpErr, nullptr) && mcpErr == MCP2515::ERROR_OK;
      portENTER_CRITICAL(&swHeatMux);
      if (ok) { swHeatState.cfg7ffTxOk++; mcpTxOk++; mcpTxFailConsecutive = 0; }
      else { swHeatState.cfg7ffTxFail++; mcpTxFail++; if (mcpTxFailConsecutive < 255) mcpTxFailConsecutive++; }
      portEXIT_CRITICAL(&swHeatMux);
    }
  }

  // 2) Keep 0x294 steering wheel heat level fresh every 200 ms while stock is alive
  if (mode != SWHEAT_MODE_STOCK &&
      steeringWheelHeatStockFreshPure(stockValid, lastStockMs, now)) {
    uint8_t out294[8] = {};
    if (steeringWheelHeatPrepareFollowFramePure(mode, cachedStock, 8u, out294)) {
      steeringWheelHeatTransmitCanA(out294, txEpoch, false);
    }
  }

  // 3) Keep 0x3B3 bit33 fresh every 200 ms while steering wheel heat demands power
  if (needSteer && ctrl2Valid &&
      (uint32_t)(now - lastCtrl2Ms) <= STEERING_WHEEL_HEAT_STOCK_TIMEOUT_MS) {
    uint8_t out3b3[8] = {};
    if (steeringWheelHeatPrepare3b3FollowPure(mode, cachedCtrl2, 8u, out3b3)) {
      struct can_frame f = {};
      f.can_id = STEERING_WHEEL_HEAT_CTRL2_CAN_ID;
      f.can_dlc = 8u;
      memcpy(f.data, out3b3, 8u);
      MCP2515::ERROR mcpErr = MCP2515::ERROR_FAIL;
      const bool ok = canTxMcpSend(&f, txEpoch, mcpErr, nullptr) && mcpErr == MCP2515::ERROR_OK;
      portENTER_CRITICAL(&swHeatMux);
      if (ok) { swHeatState.cfg3b3TxOk++; mcpTxOk++; mcpTxFailConsecutive = 0; }
      else { swHeatState.cfg3b3TxFail++; mcpTxFail++; if (mcpTxFailConsecutive < 255) mcpTxFailConsecutive++; }
      portEXIT_CRITICAL(&swHeatMux);
    }
  }
}

// Service pending one-shot immediate TX + 200 ms periodic keepalive on CAN B.
static inline void steeringWheelHeatServiceCanB(bool needRearEnable) {
  if (!activeProfileVehicleBusOnCanB()) return;
  const uint32_t now = (uint32_t)millis();
  bool pending = false;
  uint8_t prevMode = SWHEAT_MODE_STOCK;
  uint8_t mode = SWHEAT_MODE_STOCK;
  bool stockValid = false, gtwValid = false, ctrl2Valid = false;
  uint32_t lastStockMs = 0u, lastGtwMs = 0u, lastCtrl2Ms = 0u;
  uint8_t cachedStock[8] = {}, cachedGtw[8] = {}, cachedCtrl2[8] = {};
  bool doKeepalive = false;

  portENTER_CRITICAL(&swHeatMux);
  mode = swHeatState.targetMode;
  stockValid = swHeatState.stockValid;
  lastStockMs = swHeatState.lastStockMs;
  memcpy(cachedStock, swHeatState.stockRaw, STEERING_WHEEL_HEAT_DLC);
  gtwValid = swHeatState.gtwMux2Valid;
  lastGtwMs = swHeatState.lastGtwMux2Ms;
  memcpy(cachedGtw, swHeatState.gtwMux2Raw, 8u);
  ctrl2Valid = swHeatState.ctrl2Valid;
  lastCtrl2Ms = swHeatState.lastCtrl2Ms;
  memcpy(cachedCtrl2, swHeatState.ctrl2Raw, 8u);
  if (swHeatState.immediatePending) {
    pending = true;
    swHeatState.immediatePending = false;
    prevMode = swHeatState.prevModeForImmediate;
  }
  const bool needSteer = steeringWheelHeatModeDemandsPowerPure(mode);
  if ((mode != SWHEAT_MODE_STOCK || needRearEnable) &&
      (swHeatState.lastKeepaliveMs == 0u ||
       (uint32_t)(now - swHeatState.lastKeepaliveMs) >= CABIN_HEAT_KEEPALIVE_PERIOD_MS)) {
    swHeatState.lastKeepaliveMs = now ? now : 1u;
    doKeepalive = true;
  }
  portEXIT_CRITICAL(&swHeatMux);

  if (pending) {
    uint8_t outData[8] = {};
    if (steeringWheelHeatPrepareImmediateFramePure(
            prevMode, mode, stockValid, lastStockMs, now, cachedStock, outData)) {
      steeringWheelHeatTransmitCanB(outData, canTxEpochSnapshot(), true);
    } else if (mode != SWHEAT_MODE_STOCK &&
               !steeringWheelHeatStockFreshPure(stockValid, lastStockMs, now)) {
      portENTER_CRITICAL(&swHeatMux);
      swHeatState.staleSkipCount++;
      portEXIT_CRITICAL(&swHeatMux);
    }
  }

  if (!doKeepalive || canUsbPassive() || canTxAdministrativeHold || otaInProgress) return;
  const uint32_t txEpoch = canTxEpochSnapshot();

  if ((needSteer || needRearEnable) && gtwValid &&
      (uint32_t)(now - lastGtwMs) <= CABIN_HEAT_GTW_TIMEOUT_MS) {
    uint8_t out7ff[8] = {};
    if (cabinHeatPrepare7ffMux2Pure(needSteer, needRearEnable, cachedGtw, 8u, out7ff)) {
      twai_message_t f = {};
      f.identifier = CABIN_HEAT_GTW_CONFIG_CAN_ID;
      f.data_length_code = 8u;
      memcpy(f.data, out7ff, 8u);
      const esp_err_t err = canTxTwaiTransmitWithMask(&f, txEpoch, CAN_TX_FRESH_VH);
      portENTER_CRITICAL(&swHeatMux);
      if (err == ESP_OK) swHeatState.cfg7ffTxOk++;
      else swHeatState.cfg7ffTxFail++;
      portEXIT_CRITICAL(&swHeatMux);
    }
  }

  if (mode != SWHEAT_MODE_STOCK &&
      steeringWheelHeatStockFreshPure(stockValid, lastStockMs, now)) {
    uint8_t out294[8] = {};
    if (steeringWheelHeatPrepareFollowFramePure(mode, cachedStock, 8u, out294)) {
      steeringWheelHeatTransmitCanB(out294, txEpoch, false);
    }
  }

  if (needSteer && ctrl2Valid &&
      (uint32_t)(now - lastCtrl2Ms) <= STEERING_WHEEL_HEAT_STOCK_TIMEOUT_MS) {
    uint8_t out3b3[8] = {};
    if (steeringWheelHeatPrepare3b3FollowPure(mode, cachedCtrl2, 8u, out3b3)) {
      twai_message_t f = {};
      f.identifier = STEERING_WHEEL_HEAT_CTRL2_CAN_ID;
      f.data_length_code = 8u;
      memcpy(f.data, out3b3, 8u);
      const esp_err_t err = canTxTwaiTransmitWithMask(&f, txEpoch, CAN_TX_FRESH_VH);
      portENTER_CRITICAL(&swHeatMux);
      if (err == ESP_OK) swHeatState.cfg3b3TxOk++;
      else swHeatState.cfg3b3TxFail++;
      portEXIT_CRITICAL(&swHeatMux);
    }
  }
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
  const bool overrideActive = supported && (s.targetMode != SWHEAT_MODE_STOCK);
  const bool txActive = overrideActive && stockFresh && !canUsbPassive();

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
                                             : (stockFresh ? "ACTIVE" : "WAITING_0x294")));

  String j;
  j.reserve(560);
  JsonWriterArduino jw(j);
  jw.boolean("ok", true);
  jw.boolean("supported", supported);
  jw.string("bus", busName);
  jw.string("state", stateLabel);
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
