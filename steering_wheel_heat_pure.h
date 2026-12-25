#pragma once
#include <stdint.h>
#include <string.h>

// ─────────────────────────────────────────────────────────────
// Tesla Model 3/Y Steering Wheel Heating (0x294 UI_vehicleControl3)
// Pure host-testable protocol logic (no Arduino/ESP-IDF dependencies).
//
// Frame definition (Vehicle/Body CAN):
//   CAN ID : 0x294 (660), 11-bit standard data frame, DLC = 8
//   Checksum / counter: none
//   Byte 1 bit 1    (0x02): UI_steeringWheelHeatAutoReq  (0/1)
//   Byte 1 bit 2..3 (0x0C): UI_steeringWheelHeatLevelReq (0=OFF, 1=LOW, 3=HIGH)
//
// All other bits of byte 1 (mask 0xF1) and bytes 0, 2..7 are strictly
// preserved from the live stock 0x294 frame.
// Example stock frame: 14 C1 40 00 40 00 00 00 (d[1] = 0xC1)
//   OFF  -> d[1] = 0xC1 (auto=0, level=0)
//   AUTO -> d[1] = 0xC3 (auto=1, level=0)
//   LOW  -> d[1] = 0xC5 (auto=0, level=1)
//   HIGH -> d[1] = 0xCD (auto=0, level=3)
// ─────────────────────────────────────────────────────────────

static constexpr uint16_t STEERING_WHEEL_HEAT_CAN_ID = 0x294u;
static constexpr uint16_t STEERING_WHEEL_HEAT_CTRL2_CAN_ID = 0x3B3u;
static constexpr uint16_t CABIN_HEAT_GTW_CONFIG_CAN_ID = 0x7FFu;
static constexpr uint16_t VCRIGHT_HVAC_STATUS_CAN_ID = 0x243u;
static constexpr uint16_t VCRIGHT_STATUS_CAN_ID = 0x343u;
static constexpr uint8_t  STEERING_WHEEL_HEAT_DLC = 8u;
static constexpr uint32_t STEERING_WHEEL_HEAT_STOCK_TIMEOUT_MS = 3000u;
static constexpr uint32_t CABIN_HEAT_GTW_TIMEOUT_MS = 5000u;
static constexpr uint32_t CABIN_HEAT_KEEPALIVE_PERIOD_MS = 200u;
static constexpr uint32_t CABIN_HEAT_ANCHORED_CYCLE_MS = 1000u;
static constexpr uint32_t CABIN_HEAT_ANCHORED_WINDOW_MS = 880u;
static constexpr uint8_t  CABIN_HEAT_ANCHORED_STEPS_PER_CYCLE = 4u;
static constexpr uint8_t  CABIN_HEAT_ANCHORED_MAX_STEPS = 12u;
static constexpr uint32_t CABIN_HEAT_3B3_AUTO_TIMEOUT_MS = STEERING_WHEEL_HEAT_STOCK_TIMEOUT_MS;
static constexpr uint32_t CABIN_HEAT_7FF_GTW_PERIOD_MS = 100u;
static constexpr uint32_t CABIN_HEAT_7FF_REFRESH_PERIOD_MS = 200u;
static constexpr uint32_t CABIN_HEAT_7FF_PHASE_MIN_MS = 40u;
static constexpr uint32_t CABIN_HEAT_7FF_PHASE_MAX_MS = 70u;
static constexpr uint32_t CABIN_HEAT_TX_PACING_MS = 25u;
static constexpr uint32_t CABIN_HEAT_STARTUP_SETTLE_MS = 3000u;
static constexpr uint32_t CABIN_HEAT_TX_FAIL_BACKOFF_MS = 1500u;
static constexpr uint8_t  CABIN_HEAT_HW_TX_FAIL_BACKOFF_THRESHOLD = 3u;
static constexpr uint32_t CABIN_HEAT_DEGRADED_PROBE_MS = 1000u;
static constexpr uint8_t  CABIN_HEAT_MCP_ERR_BACKOFF_MASK = 0x3Fu; // EWARN|RXWAR|TXWAR|RXEP|TXEP|TXBO
static constexpr uint8_t  CABIN_HEAT_MCP_ERR_HARD_BLOCK_MASK = 0x2Au; // RXWAR|RXEP|TXBO
static constexpr uint8_t  CABIN_HEAT_MCP_ERR_TX_DEGRADED_MASK = 0x15u; // EWARN|TXWAR|TXEP

enum CabinHeatBusHealthPure : uint8_t {
  CABIN_HEAT_BUS_BLOCKED  = 0, // Settling (<3s), controller down, TXBO, or RX error warning/passive
  CABIN_HEAT_BUS_DEGRADED = 1, // TXWAR/TXEP only (TEC >= 96, RX clean): pause 200ms refresh, allow >=1s RX-follow self-heal
  CABIN_HEAT_BUS_HEALTHY  = 2  // Clean bus: full RX-follow + phase-anchored +200/+400/+600/+800ms refresh
};

static constexpr uint8_t STEERING_WHEEL_HEAT_BYTE1_MASK = 0x0Eu;
static constexpr uint8_t STEERING_WHEEL_HEAT_BYTE1_PRESERVE_MASK = 0xF1u;
static constexpr uint8_t STEERING_WHEEL_HEAT_AUTO_BIT = 0x02u;
static constexpr uint8_t STEERING_WHEEL_HEAT_LEVEL_SHIFT = 2u;
static constexpr uint8_t STEERING_WHEEL_HEAT_LEVEL_MASK = 0x0Cu;

static constexpr uint8_t STEERING_WHEEL_HEAT_LEVEL_OFF = 0u;
static constexpr uint8_t STEERING_WHEEL_HEAT_LEVEL_LOW = 1u;
static constexpr uint8_t STEERING_WHEEL_HEAT_LEVEL_HIGH = 3u;

enum SteeringWheelHeatModePure : uint8_t {
  SWHEAT_MODE_STOCK = 0, // Passthrough: follow stock 0x294, never transmit
  SWHEAT_MODE_OFF   = 1, // Force OFF  (auto=0, level=0 -> 0x00)
  SWHEAT_MODE_AUTO  = 2, // Force AUTO (auto=1, level=0 -> 0x02)
  SWHEAT_MODE_LOW   = 3, // Force LOW  (auto=0, level=1 -> 0x04, level 1)
  SWHEAT_MODE_HIGH  = 4  // Force HIGH (auto=0, level=3 -> 0x0C, level 2)
};

static inline bool steeringWheelHeatModeValidPure(uint8_t mode) {
  return mode <= (uint8_t)SWHEAT_MODE_HIGH;
}

// Only AUTO is remembered across reboots; all other modes revert to STOCK.
static inline uint8_t steeringWheelHeatPersistValuePure(uint8_t mode) {
  return (mode == SWHEAT_MODE_AUTO) ? (uint8_t)SWHEAT_MODE_AUTO
                                    : (uint8_t)SWHEAT_MODE_STOCK;
}

// Resolve boot target mode from persisted NVS state:
// - First boot (no saved key), non-AUTO value, or unsupported bus topology -> STOCK.
// - Saved AUTO on a supported topology -> restore AUTO.
static inline uint8_t steeringWheelHeatResolveBootModePure(
    bool hasSaved, uint8_t savedMode, bool supported) {
  if (!supported || !hasSaved || savedMode != SWHEAT_MODE_AUTO) {
    return SWHEAT_MODE_STOCK;
  }
  return SWHEAT_MODE_AUTO;
}

static inline const char *steeringWheelHeatModeNamePure(uint8_t mode) {
  switch (mode) {
    case SWHEAT_MODE_STOCK: return "STOCK";
    case SWHEAT_MODE_OFF:   return "OFF";
    case SWHEAT_MODE_AUTO:  return "AUTO";
    case SWHEAT_MODE_LOW:   return "LOW";
    case SWHEAT_MODE_HIGH:  return "HIGH";
    default:                return "UNKNOWN";
  }
}

// Returns the masked byte1 bits (within 0x0E) for override modes, or 0xFF for
// STOCK / invalid modes.
static inline uint8_t steeringWheelHeatTargetBitsPure(uint8_t mode) {
  switch (mode) {
    case SWHEAT_MODE_OFF:  return 0x00u;
    case SWHEAT_MODE_AUTO: return STEERING_WHEEL_HEAT_AUTO_BIT; // 0x02
    case SWHEAT_MODE_LOW:
      return (uint8_t)(STEERING_WHEEL_HEAT_LEVEL_LOW << STEERING_WHEEL_HEAT_LEVEL_SHIFT); // 0x04
    case SWHEAT_MODE_HIGH:
      return (uint8_t)(STEERING_WHEEL_HEAT_LEVEL_HIGH << STEERING_WHEEL_HEAT_LEVEL_SHIFT); // 0x0C
    default:
      return 0xFFu;
  }
}

static inline void steeringWheelHeatDecodeByte1Pure(
    uint8_t byte1, uint8_t &autoReqOut, uint8_t &levelReqOut) {
  autoReqOut = (uint8_t)((byte1 >> 1) & 0x01u);
  levelReqOut = (uint8_t)((byte1 >> STEERING_WHEEL_HEAT_LEVEL_SHIFT) & 0x03u);
}

static inline const char *steeringWheelHeatDecodedNamePure(uint8_t byte1) {
  uint8_t autoReq = 0u;
  uint8_t levelReq = 0u;
  steeringWheelHeatDecodeByte1Pure(byte1, autoReq, levelReq);
  if (autoReq != 0u && levelReq == 0u) return "AUTO";
  if (autoReq != 0u) return "AUTO+LVL";
  switch (levelReq) {
    case 0u: return "OFF";
    case 1u: return "LOW";
    case 2u: return "MED";
    case 3u: return "HIGH";
    default: return "UNKNOWN";
  }
}

static inline uint8_t steeringWheelHeatPatchByte1Pure(uint8_t stockByte1, uint8_t mode) {
  const uint8_t bits = steeringWheelHeatTargetBitsPure(mode);
  if (bits == 0xFFu) return stockByte1;
  return (uint8_t)((stockByte1 & STEERING_WHEEL_HEAT_BYTE1_PRESERVE_MASK) |
                   (bits & STEERING_WHEEL_HEAT_BYTE1_MASK));
}

// 0x294 also carries window and tailgate commands. Bits 0..1 are a flash
// request, distinct from the glovebox request on 0x3B3.
static inline bool steeringWheelHeatStockFrameSafePure(const uint8_t data[8]) {
  if (!data) return false;
  if (data[0] & 0x03u) return false; // UI_lightFlashRequest
  if (data[1] & 0x10u) return false; // UI_headlightPulseRequest
  if (data[6] & 0xF0u) return false; // UI_windowRequest / UI_closeTrunkRequest
  return true;
}

// Stop transmitting after the last safe stock 0x294 frame expires.
static inline bool steeringWheelHeatStockFreshPure(
    bool stockValid, uint32_t lastStockMs, uint32_t nowMs) {
  if (!stockValid) return false;
  return (uint32_t)(nowMs - lastStockMs) <= STEERING_WHEEL_HEAT_STOCK_TIMEOUT_MS;
}

// Follow-on-RX preparation: invoked immediately upon receiving a stock 0x294
// frame on the Vehicle/Body bus. Only follow safe frames with differing heat bits.
static inline bool steeringWheelHeatPrepareFollowFramePure(
    uint8_t targetMode, const uint8_t *stockData, uint8_t dlc, uint8_t outData[8]) {
  if (!stockData || !outData || dlc != STEERING_WHEEL_HEAT_DLC) return false;
  if (!steeringWheelHeatStockFrameSafePure(stockData)) return false;
  if (targetMode == SWHEAT_MODE_STOCK || !steeringWheelHeatModeValidPure(targetMode)) {
    return false;
  }
  const uint8_t patched = steeringWheelHeatPatchByte1Pure(stockData[1], targetMode);
  if (patched == stockData[1]) return false;
  memcpy(outData, stockData, STEERING_WHEEL_HEAT_DLC);
  outData[1] = patched;
  return true;
}

// Immediate single-shot preparation on user mode change: only allowed while a
// safe stock 0x294 frame is fresh. When transitioning from an active
// override back to STOCK, emits one restoration copy of the cached stock frame
// so the heater responds immediately rather than waiting for the next stock cycle.
static inline bool steeringWheelHeatPrepareImmediateFramePure(
    uint8_t previousMode, uint8_t targetMode, bool stockValid,
    uint32_t lastStockMs, uint32_t nowMs, const uint8_t *cachedStockData,
    uint8_t outData[8]) {
  if (!cachedStockData || !outData) return false;
  if (!steeringWheelHeatModeValidPure(targetMode)) return false;
  if (!steeringWheelHeatStockFreshPure(stockValid, lastStockMs, nowMs)) return false;
  if (!steeringWheelHeatStockFrameSafePure(cachedStockData)) return false;

  if (targetMode == SWHEAT_MODE_STOCK) {
    if (previousMode == SWHEAT_MODE_STOCK || !steeringWheelHeatModeValidPure(previousMode)) {
      return false;
    }
    memcpy(outData, cachedStockData, STEERING_WHEEL_HEAT_DLC);
    return true;
  }

  memcpy(outData, cachedStockData, STEERING_WHEEL_HEAT_DLC);
  outData[1] = steeringWheelHeatPatchByte1Pure(cachedStockData[1], targetMode);
  return true;
}

// Parses mode string (case-insensitive ASCII) into SteeringWheelHeatModePure.
static inline bool steeringWheelHeatParseModePure(const char *str, uint8_t &modeOut) {
  if (!str || !str[0]) return false;
  auto eqI = [](const char *a, const char *b) -> bool {
    while (*a && *b) {
      char ca = *a++;
      char cb = *b++;
      if (ca >= 'a' && ca <= 'z') ca = (char)(ca - 'a' + 'A');
      if (cb >= 'a' && cb <= 'z') cb = (char)(cb - 'a' + 'A');
      if (ca != cb) return false;
    }
    return *a == '\0' && *b == '\0';
  };
  if (eqI(str, "0") || eqI(str, "STOCK") || eqI(str, "PASSTHROUGH")) {
    modeOut = SWHEAT_MODE_STOCK;
    return true;
  }
  if (eqI(str, "1") || eqI(str, "OFF")) {
    modeOut = SWHEAT_MODE_OFF;
    return true;
  }
  if (eqI(str, "2") || eqI(str, "AUTO")) {
    modeOut = SWHEAT_MODE_AUTO;
    return true;
  }
  if (eqI(str, "3") || eqI(str, "LOW") || eqI(str, "L1")) {
    modeOut = SWHEAT_MODE_LOW;
    return true;
  }
  if (eqI(str, "4") || eqI(str, "HIGH") || eqI(str, "L2")) {
    modeOut = SWHEAT_MODE_HIGH;
    return true;
  }
  return false;
}

static inline bool steeringWheelHeatModeDemandsPowerPure(uint8_t mode) {
  return mode == SWHEAT_MODE_AUTO || mode == SWHEAT_MODE_LOW || mode == SWHEAT_MODE_HIGH;
}

// 0x7FF GTW_carConfig mux2 heater enable bits (only patched when user actively
// requests steering wheel or rear seat heating; never touches mux1/mux3):
//   GTW_rearSeatHeaters       : bit 10|1 -> d[1] bit 2 (0x04)
//   GTW_steeringHeaterEnabled : bit 33|1 -> d[4] bit 1 (0x02)
static inline bool cabinHeatPrepare7ffMux2Pure(
    bool needSteerEnable, bool needRearEnable,
    const uint8_t *stockData, uint8_t dlc, uint8_t outData[8]) {
  if (!stockData || !outData || dlc != 8u) return false;
  if (!needSteerEnable && !needRearEnable) return false;
  if (stockData[0] != 0x02u) return false;
  const bool patchRear = needRearEnable && ((stockData[1] & 0x04u) == 0u);
  const bool patchSteer = needSteerEnable && ((stockData[4] & 0x02u) == 0u);
  if (!patchRear && !patchSteer) return false;
  memcpy(outData, stockData, 8u);
  if (patchRear) outData[1] = (uint8_t)(outData[1] | 0x04u);
  if (patchSteer) outData[4] = (uint8_t)(outData[4] | 0x02u);
  return true;
}

// 0x3B3 UI_vehicleControl2: UI_steeringWheelHeatReq (bit 33|1 -> d[4] bit 1).
// Skips any frame carrying live glovebox (d[0] bit0), trunk (d[0] bit1), or
// alarm trigger (d[1] bit5) pulses.
static inline bool steeringWheelHeatPrepare3b3FollowPure(
    uint8_t targetMode, const uint8_t *stockData, uint8_t dlc, uint8_t outData[8]) {
  if (!stockData || !outData || dlc != 8u) return false;
  if (!steeringWheelHeatModeDemandsPowerPure(targetMode)) return false;
  if ((stockData[0] & 0x03u) != 0u || (stockData[1] & 0x20u) != 0u) return false;
  if ((stockData[4] & 0x02u) != 0u) return false;
  memcpy(outData, stockData, 8u);
  outData[4] = (uint8_t)(outData[4] | 0x02u);
  return true;
}

// Decode 0x343 VCRIGHT_status steering wheel heater real output feedback.
static inline void vcRightDecode343SteerHeatPure(
    const uint8_t data[8], bool &isReqOut, uint8_t &dcTgtPctOut) {
  isReqOut = ((data[6] >> 7) & 0x01u) != 0u;
  dcTgtPctOut = (uint8_t)(data[7] & 0x7Fu); // 0..100 %, 127 = SNA
}

// Decode 0x243 VCRIGHT_hvacStatus mux3 steering wheel heat status (0..3).
static inline bool vcRightDecode243SteerHeatPure(
    const uint8_t data[8], uint8_t &statusOut) {
  if ((data[0] & 0x0Fu) != 3u) return false;
  statusOut = (uint8_t)(data[3] & 0x03u);
  return true;
}

// Phase-anchored multi-cycle periodic refresh within the safe stock validity window:
// Within each 1000 ms stock cycle, fires at phase +200, +400, +600, +800 ms
// (window [200, 880) ms allows up to 75 ms of 25 ms TX pacing stagger while
// preserving a >=120 ms collision-free guard band before each 1000 ms stock frame).
// - On 500 ms cars: fires +200, +400 ms, then stock resets rxMs; if one 500 ms
//   frame is dropped by RX0OVR, +600/+800 ms bridges it cleanly.
// - On 1000 ms cars (Model 3 Legacy): fires +200/+400/+600/+800 ms, skips
//   [880..1199] ms around the next stock slot, and if RX0OVR drops stock frames
//   continues at +1200/+1400/+1600/+1800 and +2200/+2400/+2600/+2800 ms until
//   maxAgeMs (3000 ms) expires or an unsafe action frame invalidates the cache.
static inline bool cabinHeatAnchoredRefreshDuePure(
    bool valid, uint32_t rxMs, uint8_t &lastStepInOut, uint32_t nowMs,
    uint32_t maxAgeMs = STEERING_WHEEL_HEAT_STOCK_TIMEOUT_MS) {
  if (!valid) return false;
  const uint32_t age = (uint32_t)(nowMs - rxMs);
  if (age < CABIN_HEAT_KEEPALIVE_PERIOD_MS || age >= maxAgeMs) {
    return false;
  }
  const uint32_t cycle = age / CABIN_HEAT_ANCHORED_CYCLE_MS;
  const uint32_t phase = age % CABIN_HEAT_ANCHORED_CYCLE_MS;
  if (phase < CABIN_HEAT_KEEPALIVE_PERIOD_MS || phase >= CABIN_HEAT_ANCHORED_WINDOW_MS) {
    return false;
  }
  uint32_t stepInCycle = phase / CABIN_HEAT_KEEPALIVE_PERIOD_MS;
  if (stepInCycle > CABIN_HEAT_ANCHORED_STEPS_PER_CYCLE) {
    stepInCycle = CABIN_HEAT_ANCHORED_STEPS_PER_CYCLE;
  }
  uint32_t step = cycle * CABIN_HEAT_ANCHORED_STEPS_PER_CYCLE + stepInCycle;
  if (step > 255u) step = 255u;
  if ((uint8_t)step <= lastStepInOut) return false;
  lastStepInOut = (uint8_t)step;
  return true;
}

static inline uint8_t cabinHeatAnchoredStepForAgePure(uint32_t rxMs, uint32_t nowMs) {
  const uint32_t age = (uint32_t)(nowMs - rxMs);
  const uint32_t cycle = age / CABIN_HEAT_ANCHORED_CYCLE_MS;
  const uint32_t phase = age % CABIN_HEAT_ANCHORED_CYCLE_MS;
  uint32_t inCycle = phase / CABIN_HEAT_KEEPALIVE_PERIOD_MS;
  if (inCycle > CABIN_HEAT_ANCHORED_STEPS_PER_CYCLE) {
    inCycle = CABIN_HEAT_ANCHORED_STEPS_PER_CYCLE;
  }
  const uint32_t step = cycle * CABIN_HEAT_ANCHORED_STEPS_PER_CYCLE + inCycle;
  return (uint8_t)(step > 255u ? 255u : step);
}

// Phase-anchored 0x7FF mux2 periodic refresh:
// Anchors to ANY observed 0x7FF frame on the Vehicle/Body bus (GTW rotates
// 0x7FF muxes every 100 ms) and fires only inside [40..70] ms after a 100 ms
// GTW slot, at least 200 ms after the last 0x7FF TX, while cached mux2 is fresh
// (<= 5000 ms). Keeps heater enablement alive across MCP2515 RX0OVR drops of
// 0x7FF mux2 without ever colliding with GTW's 100 ms 0x7FF schedule.
static inline bool cabinHeat7ffRefreshDuePure(
    bool mux2Valid, uint32_t lastMux2Ms,
    bool any7ffValid, uint32_t lastAny7ffMs,
    bool hasLastTx, uint32_t lastTxMs, uint32_t nowMs) {
  if (!mux2Valid || !any7ffValid) return false;
  if ((uint32_t)(nowMs - lastMux2Ms) > CABIN_HEAT_GTW_TIMEOUT_MS) return false;
  const uint32_t anyAge = (uint32_t)(nowMs - lastAny7ffMs);
  if (anyAge > CABIN_HEAT_GTW_TIMEOUT_MS) return false;
  if (hasLastTx && (uint32_t)(nowMs - lastTxMs) < CABIN_HEAT_7FF_REFRESH_PERIOD_MS) {
    return false;
  }
  const uint32_t phase = anyAge % CABIN_HEAT_7FF_GTW_PERIOD_MS;
  return phase >= CABIN_HEAT_7FF_PHASE_MIN_MS && phase <= CABIN_HEAT_7FF_PHASE_MAX_MS;
}

// Minimum spacing between periodic cabin-heat refreshes on the same bus so
// 0x7FF, 0x294, 0x3B3, and 0x273 never pile into MCP2515's 3 TX buffers on the
// same millisecond and trigger ERROR_ALLTXBUSY.
static inline bool cabinHeatPeriodicPacingReadyPure(
    bool hasLastTx, uint32_t lastTxMs, uint32_t nowMs) {
  if (!hasLastTx) return true;
  return (uint32_t)(nowMs - lastTxMs) >= CABIN_HEAT_TX_PACING_MS;
}

// Hardware TX-failure backoff cooldown (> 1 Hz status poll) so transient bus
// disturbance pauses heater TX instead of hammering MCP2515/TWAI into Bus-Off,
// while automatically allowing a clean retry once the cooldown expires.
static inline bool cabinHeatHwTxCooldownActivePure(
    bool hasHwTxFail, uint32_t lastHwTxFailMs, uint32_t nowMs) {
  if (!hasHwTxFail) return false;
  return (uint32_t)(nowMs - lastHwTxFailMs) < CABIN_HEAT_TX_FAIL_BACKOFF_MS;
}

static inline bool cabinHeatDegradedProbeReadyPure(
    bool hasProbe, uint32_t lastProbeMs, uint32_t nowMs) {
  if (!hasProbe) return true;
  return (uint32_t)(nowMs - lastProbeMs) >= CABIN_HEAT_DEGRADED_PROBE_MS;
}

// 3-tier bus health evaluator:
// - BLOCKED (0): <3 s dual-bus settle, controller down/Bus-Off, or RXWAR/RXEP/TXBO.
// - DEGRADED (1): RX clean, not Bus-Off, but TXWAR/TXEP set (96 <= TEC < 256).
//   Because CAN 2.0B TEC only decrements on successful TX, allow >=1000 ms
//   RX-follow probes so clean frames self-heal TEC below 96 without deadlocking.
// - HEALTHY (2): full RX-follow + phase-anchored 200 ms refreshes.
static inline CabinHeatBusHealthPure cabinHeatEvaluateBusHealthPure(
    bool controllerReady, uint8_t freshMask, uint32_t bothActiveSinceMs,
    uint8_t controllerErrorFlags, bool controllerBusOff, uint32_t nowMs) {
  if (!controllerReady || controllerBusOff) return CABIN_HEAT_BUS_BLOCKED;
  if ((freshMask & 0x03u) != 0x03u || bothActiveSinceMs == 0u) {
    return CABIN_HEAT_BUS_BLOCKED;
  }
  if ((uint32_t)(nowMs - bothActiveSinceMs) < CABIN_HEAT_STARTUP_SETTLE_MS) {
    return CABIN_HEAT_BUS_BLOCKED;
  }
  if ((controllerErrorFlags & CABIN_HEAT_MCP_ERR_HARD_BLOCK_MASK) != 0u) {
    return CABIN_HEAT_BUS_BLOCKED;
  }
  if ((controllerErrorFlags & CABIN_HEAT_MCP_ERR_TX_DEGRADED_MASK) != 0u) {
    return CABIN_HEAT_BUS_DEGRADED;
  }
  return CABIN_HEAT_BUS_HEALTHY;
}

static inline bool cabinHeatBusTxHealthyPure(
    bool controllerReady, uint8_t freshMask, uint32_t bothActiveSinceMs,
    uint8_t controllerErrorFlags, bool controllerBusOffOrErrPassive,
    uint32_t nowMs) {
  return cabinHeatEvaluateBusHealthPure(
             controllerReady, freshMask, bothActiveSinceMs,
             controllerErrorFlags, controllerBusOffOrErrPassive, nowMs) ==
         CABIN_HEAT_BUS_HEALTHY;
}
