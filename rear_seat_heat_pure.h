#pragma once
#include <stdint.h>
#include <string.h>

// ─────────────────────────────────────────────────────────────
// Tesla Model 3/Y Rear Seat Heating (0x273 UI_vehicleControl)
// Pure host-testable protocol logic (no Arduino/ESP-IDF dependencies).
//
// Frame definition (Vehicle/Body CAN, talas9/tesla-can-signal-db validated):
//   CAN ID : 0x273 (627), 11-bit standard data frame, DLC = 8, cycle 500 ms
//   Checksum / counter: none
//   UI_rearLeftSeatHeatReq   : 46|2 -> d[5] bit 6..7 (mask 0xC0, shift 6)
//   UI_rearCenterSeatHeatReq : 48|2 -> d[6] bit 0..1 (mask 0x03, shift 0)
//   UI_rearRightSeatHeatReq  : 50|2 -> d[6] bit 2..3 (mask 0x0C, shift 2)
//   Values: 0 = OFF, 1 = LEVEL1, 2 = LEVEL2, 3 = LEVEL3
//
// Safety guard:
//   0x273 also carries momentary vehicle actions (frunk, lock, stop12v,
//   mirrorFold, remoteStart, powerOff, remoteClosure, honkHorn, driveState).
//   Frames with ANY momentary action active are NEVER patched, NEVER cached,
//   and NEVER re-transmitted.
// ─────────────────────────────────────────────────────────────

static constexpr uint16_t REAR_SEAT_HEAT_CAN_ID = 0x273u;
static constexpr uint8_t  REAR_SEAT_HEAT_DLC = 8u;
static constexpr uint32_t REAR_SEAT_HEAT_STOCK_TIMEOUT_MS = 3000u;
static constexpr uint32_t REAR_SEAT_HEAT_KEEPALIVE_PERIOD_MS = 200u;

enum RearSeatHeatModePure : uint8_t {
  RSEAT_MODE_STOCK = 0, // Passthrough: keep stock bits for this seat
  RSEAT_MODE_OFF   = 1, // Force OFF   (raw 0)
  RSEAT_MODE_L1    = 2, // Force LVL 1 (raw 1)
  RSEAT_MODE_L2    = 3, // Force LVL 2 (raw 2)
  RSEAT_MODE_L3    = 4  // Force LVL 3 (raw 3)
};

enum RearSeatZonePure : uint8_t {
  RSEAT_ZONE_LEFT   = 0,
  RSEAT_ZONE_CENTER = 1,
  RSEAT_ZONE_RIGHT  = 2,
  RSEAT_ZONE_ALL    = 3
};

struct RearSeatHeatTargetsPure {
  uint8_t left;
  uint8_t center;
  uint8_t right;
};

static inline bool rearSeatHeatModeValidPure(uint8_t mode) {
  return mode <= (uint8_t)RSEAT_MODE_L3;
}

static inline bool rearSeatHeatAnyOverridePure(const RearSeatHeatTargetsPure &t) {
  return t.left != RSEAT_MODE_STOCK ||
         t.center != RSEAT_MODE_STOCK ||
         t.right != RSEAT_MODE_STOCK;
}

static inline const char *rearSeatHeatModeNamePure(uint8_t mode) {
  switch (mode) {
    case RSEAT_MODE_STOCK: return "STOCK";
    case RSEAT_MODE_OFF:   return "OFF";
    case RSEAT_MODE_L1:    return "L1";
    case RSEAT_MODE_L2:    return "L2";
    case RSEAT_MODE_L3:    return "L3";
    default:               return "UNKNOWN";
  }
}

static inline const char *rearSeatHeatRawNamePure(uint8_t raw) {
  switch (raw & 0x03u) {
    case 0u: return "OFF";
    case 1u: return "L1";
    case 2u: return "L2";
    case 3u: return "L3";
    default: return "UNKNOWN";
  }
}

static inline void rearSeatHeatDecodeStockPure(
    const uint8_t data[8], uint8_t &leftRaw, uint8_t &centerRaw, uint8_t &rightRaw) {
  leftRaw   = (uint8_t)((data[5] >> 6) & 0x03u); // bit 46..47
  centerRaw = (uint8_t)(data[6] & 0x03u);        // bit 48..49
  rightRaw  = (uint8_t)((data[6] >> 2) & 0x03u); // bit 50..51
}

// Returns true ONLY if all momentary / safety-sensitive one-shot actions in
// 0x273 UI_vehicleControl are idle (or SNA). Never patch/cache/replay a frame
// carrying a live frunk, lock, powerOff, trunk, mirrorFold, remoteStart, or horn pulse.
static inline bool rearSeatHeatStockFrameSafePure(const uint8_t data[8]) {
  if (!data) return false;
  if ((data[0] & 0x20u) != 0u) return false; // UI_frunkRequest (bit 5)
  const uint8_t lockReq = (uint8_t)((data[2] >> 1) & 0x07u); // bit 17..19
  if (lockReq != 0u && lockReq != 7u) return false;
  if ((data[2] & 0x40u) != 0u) return false; // UI_stop12vSupport (bit 22)
  const uint8_t mirrorFold = (uint8_t)(data[3] & 0x03u); // bit 24..25
  if (mirrorFold != 0u && mirrorFold != 3u) return false;
  const uint8_t remoteStart = (uint8_t)((data[3] >> 3) & 0x07u); // bit 27..29
  if (remoteStart != 0u && remoteStart != 4u) return false;
  if ((data[3] & 0x80u) != 0u) return false; // UI_powerOff (bit 31)
  const uint8_t remoteClosure = (uint8_t)((data[6] >> 6) & 0x03u); // bit 54..55
  if (remoteClosure != 0u && remoteClosure != 3u) return false;
  if ((data[7] & 0x20u) != 0u) return false; // UI_honkHorn (bit 61)
  if ((data[7] & 0x40u) != 0u) return false; // UI_driveStateRequest (bit 62)
  return true;
}

static inline bool rearSeatHeatStockFreshPure(
    bool stockValid, uint32_t lastStockMs, uint32_t nowMs) {
  if (!stockValid) return false;
  return (uint32_t)(nowMs - lastStockMs) <= REAR_SEAT_HEAT_STOCK_TIMEOUT_MS;
}

static inline void rearSeatHeatApplyTargetsPure(
    const RearSeatHeatTargetsPure &targets, uint8_t data[8]) {
  if (targets.left >= RSEAT_MODE_OFF && targets.left <= RSEAT_MODE_L3) {
    const uint8_t raw = (uint8_t)(targets.left - 1u);
    data[5] = (uint8_t)((data[5] & 0x3Fu) | ((raw & 0x03u) << 6));
  }
  if (targets.center >= RSEAT_MODE_OFF && targets.center <= RSEAT_MODE_L3) {
    const uint8_t raw = (uint8_t)(targets.center - 1u);
    data[6] = (uint8_t)((data[6] & 0xFCu) | (raw & 0x03u));
  }
  if (targets.right >= RSEAT_MODE_OFF && targets.right <= RSEAT_MODE_L3) {
    const uint8_t raw = (uint8_t)(targets.right - 1u);
    data[6] = (uint8_t)((data[6] & 0xF3u) | ((raw & 0x03u) << 2));
  }
}

static inline bool rearSeatHeatPrepareFollowFramePure(
    const RearSeatHeatTargetsPure &targets, const uint8_t *stockData,
    uint8_t dlc, uint8_t outData[8], bool *unsafeSkippedOut = nullptr) {
  if (unsafeSkippedOut) *unsafeSkippedOut = false;
  if (!stockData || !outData || dlc != REAR_SEAT_HEAT_DLC) return false;
  if (!rearSeatHeatAnyOverridePure(targets)) return false;
  if (!rearSeatHeatStockFrameSafePure(stockData)) {
    if (unsafeSkippedOut) *unsafeSkippedOut = true;
    return false;
  }
  memcpy(outData, stockData, REAR_SEAT_HEAT_DLC);
  rearSeatHeatApplyTargetsPure(targets, outData);
  if (outData[5] == stockData[5] && outData[6] == stockData[6]) return false;
  return true;
}

static inline bool rearSeatHeatPrepareImmediateFramePure(
    const RearSeatHeatTargetsPure &prevTargets,
    const RearSeatHeatTargetsPure &targets,
    bool stockValid, uint32_t lastStockMs, uint32_t nowMs,
    const uint8_t *cachedStockData, uint8_t outData[8]) {
  if (!cachedStockData || !outData) return false;
  if (!rearSeatHeatStockFreshPure(stockValid, lastStockMs, nowMs)) return false;
  if (!rearSeatHeatStockFrameSafePure(cachedStockData)) return false;

  const bool anyNow = rearSeatHeatAnyOverridePure(targets);
  const bool anyPrev = rearSeatHeatAnyOverridePure(prevTargets);
  if (!anyNow && !anyPrev) return false;

  memcpy(outData, cachedStockData, REAR_SEAT_HEAT_DLC);
  rearSeatHeatApplyTargetsPure(targets, outData);
  return true;
}

static inline bool rearSeatHeatParseZonePure(const char *str, uint8_t &zoneOut) {
  if (!str || !str[0]) return false;
  auto eqI = [](const char *a, const char *b) -> bool {
    while (*a && *b) {
      char ca = *a++, cb = *b++;
      if (ca >= 'a' && ca <= 'z') ca = (char)(ca - 'a' + 'A');
      if (cb >= 'a' && cb <= 'z') cb = (char)(cb - 'a' + 'A');
      if (ca != cb) return false;
    }
    return *a == '\0' && *b == '\0';
  };
  if (eqI(str, "L") || eqI(str, "LEFT") || eqI(str, "0")) { zoneOut = RSEAT_ZONE_LEFT; return true; }
  if (eqI(str, "C") || eqI(str, "CENTER") || eqI(str, "MID") || eqI(str, "1")) { zoneOut = RSEAT_ZONE_CENTER; return true; }
  if (eqI(str, "R") || eqI(str, "RIGHT") || eqI(str, "2")) { zoneOut = RSEAT_ZONE_RIGHT; return true; }
  if (eqI(str, "A") || eqI(str, "ALL") || eqI(str, "3")) { zoneOut = RSEAT_ZONE_ALL; return true; }
  return false;
}

// Unambiguous mode parser for rear seats:
//   "stock"/"s" -> STOCK (0)
//   "off"/"0"   -> OFF   (1, raw 0)
//   "1"/"l1"    -> L1    (2, raw 1)
//   "2"/"l2"    -> L2    (3, raw 2)
//   "3"/"l3"    -> L3    (4, raw 3)
static inline bool rearSeatHeatParseModePure(const char *str, uint8_t &modeOut) {
  if (!str || !str[0]) return false;
  auto eqI = [](const char *a, const char *b) -> bool {
    while (*a && *b) {
      char ca = *a++, cb = *b++;
      if (ca >= 'a' && ca <= 'z') ca = (char)(ca - 'a' + 'A');
      if (cb >= 'a' && cb <= 'z') cb = (char)(cb - 'a' + 'A');
      if (ca != cb) return false;
    }
    return *a == '\0' && *b == '\0';
  };
  if (eqI(str, "S") || eqI(str, "STOCK") || eqI(str, "PASSTHROUGH")) { modeOut = RSEAT_MODE_STOCK; return true; }
  if (eqI(str, "0") || eqI(str, "OFF")) { modeOut = RSEAT_MODE_OFF; return true; }
  if (eqI(str, "1") || eqI(str, "L1") || eqI(str, "LOW")) { modeOut = RSEAT_MODE_L1; return true; }
  if (eqI(str, "2") || eqI(str, "L2") || eqI(str, "MED")) { modeOut = RSEAT_MODE_L2; return true; }
  if (eqI(str, "3") || eqI(str, "L3") || eqI(str, "HIGH")) { modeOut = RSEAT_MODE_L3; return true; }
  return false;
}
