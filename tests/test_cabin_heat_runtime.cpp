// Build with -I. -Itests/host_generated_header for the Arduino.h stub.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include "steering_wheel_heat_pure.h"
#include "rear_seat_heat_pure.h"

using String = std::string;
using portMUX_TYPE = int;
constexpr int portMUX_INITIALIZER_UNLOCKED = 0;
void portENTER_CRITICAL(portMUX_TYPE *) {}
void portEXIT_CRITICAL(portMUX_TYPE *) {}
static uint32_t nowMs;
uint32_t millis() { return nowMs; }
static bool busB;
static bool heatSupported = true;
bool activeProfileVehicleBusOnCanA() { return !busB; }
bool activeProfileVehicleBusOnCanB() { return busB; }
bool activeProfileSteeringHeatSupported() { return heatSupported; }

#define SWHEAT_NVS_HOST_MOCK 1
static bool mockNvsHasSaved = false;
static uint8_t mockNvsSavedMode = SWHEAT_MODE_STOCK;
static unsigned mockNvsWriteCount = 0;
static bool steeringWheelHeatHostNvsLoad(bool &hasSaved, uint8_t &savedMode) {
  hasSaved = mockNvsHasSaved;
  savedMode = mockNvsSavedMode;
  return true;
}
static bool steeringWheelHeatHostNvsSave(uint8_t mode) {
  if (!mockNvsHasSaved || mockNvsSavedMode != mode) {
    mockNvsHasSaved = true;
    mockNvsSavedMode = mode;
    ++mockNvsWriteCount;
  }
  return true;
}
static bool passive;
bool canUsbPassive() { return passive; }
bool canTxAdministrativeHold = false, otaInProgress = false;
static uint32_t epoch = 1;
uint32_t canTxEpochSnapshot() { return epoch; }
uint32_t mcpTxOk, mcpTxFail, mcpTxFailConsecutive;
struct can_frame {
  uint32_t can_id;
  uint8_t can_dlc, data[8];
};
struct twai_message_t {
  uint32_t identifier, flags;
  bool extd, rtr;
  uint8_t data_length_code, data[8];
};
namespace MCP2515 { enum ERROR { ERROR_OK, ERROR_FAIL }; }
using esp_err_t = int;
constexpr int ESP_OK = 0, ESP_FAIL = -1, CAN_TX_FRESH_VH = 1;

static CabinHeatBusHealthPure mockBusHealth = CABIN_HEAT_BUS_HEALTHY;
static bool mockMcpBarrierAllows = true;
static bool mockHwSendOk = true;
#define CABIN_HEAT_CUSTOM_BUS_HEALTH_GATE 1
static inline CabinHeatBusHealthPure cabinHeatEvaluateBusHealth(bool /*busB*/, uint32_t /*now*/) {
  return mockBusHealth;
}

static unsigned ctrl2Tx, levelTx, configTx, rearTx;
static uint8_t lastCtrl2[8], lastLevel;
static uint32_t lastIds[3], levelDelay;
static void recordTx(uint32_t id, const uint8_t *data) {
  lastIds[0] = lastIds[1];
  lastIds[1] = lastIds[2];
  lastIds[2] = id;
  if (id == STEERING_WHEEL_HEAT_CTRL2_CAN_ID) {
    assert((data[0] & 0x03) == 0 && (data[1] & 0x20) == 0);
    assert((data[4] & 0x02) != 0);
    memcpy(lastCtrl2, data, 8);
    ++ctrl2Tx;
  } else if (id == STEERING_WHEEL_HEAT_CAN_ID) {
    lastLevel = data[1];
    ++levelTx;
    nowMs += levelDelay;
  } else if (id == REAR_SEAT_HEAT_CAN_ID) {
    assert(rearSeatHeatStockFrameSafePure(data));
    ++rearTx;
  } else {
    assert(id == CABIN_HEAT_GTW_CONFIG_CAN_ID);
    ++configTx;
  }
}
bool canTxMcpSend(can_frame *f, uint32_t, MCP2515::ERROR &err, void *) {
  assert(!busB && f->can_dlc == 8);
  if (!mockMcpBarrierAllows) {
    err = MCP2515::ERROR_FAIL;
    return false; // software barrier rejection (e.g. FRESH_MASK / EPOCH_MISMATCH)
  }
  if (!mockHwSendOk) {
    err = MCP2515::ERROR_FAIL;
    return true; // attempted on SPI hardware, failed on bus
  }
  recordTx(f->can_id, f->data);
  err = MCP2515::ERROR_OK;
  return true;
}
esp_err_t canTxTwaiTransmitWithMask(twai_message_t *f, uint32_t, int) {
  assert(busB && f->data_length_code == 8);
  if (!mockHwSendOk) return ESP_FAIL;
  recordTx(f->identifier, f->data);
  return ESP_OK;
}

#include "steering_wheel_heat_runtime.h"
#include "rear_seat_heat_runtime.h"

static void receive(const can_frame &f) {
  if (busB) {
    twai_message_t msg = {};
    msg.identifier = f.can_id;
    msg.data_length_code = f.can_dlc;
    memcpy(msg.data, f.data, 8);
    steeringWheelHeatObserveCanB(msg);
    rearSeatHeatObserveCanB(msg);
    cabinHeatObserve7ffCanB(msg, rearSeatHeatDemandsPower());
  } else {
    steeringWheelHeatObserveCanA(f);
    rearSeatHeatObserveCanA(f);
    cabinHeatObserve7ffCanA(f, rearSeatHeatDemandsPower());
  }
}

static void service(uint32_t ms) {
  nowMs = ms;
  if (busB) {
    steeringWheelHeatServiceCanB(rearSeatHeatDemandsPower());
    rearSeatHeatServiceCanB();
  } else {
    steeringWheelHeatServiceCanA(rearSeatHeatDemandsPower());
    rearSeatHeatServiceCanA();
  }
}

static void resetHeaters(uint8_t initialSteerMode = SWHEAT_MODE_AUTO) {
  heatSupported = true;
  mockBusHealth = CABIN_HEAT_BUS_HEALTHY;
  mockMcpBarrierAllows = true;
  mockHwSendOk = true;
  mcpTxOk = mcpTxFail = mcpTxFailConsecutive = 0;
  mockNvsHasSaved = false;
  mockNvsSavedMode = SWHEAT_MODE_STOCK;
  mockNvsWriteCount = 0;
  swHeatState = {};
  rearSeatHeatState = {};
  ctrl2Tx = levelTx = configTx = rearTx = 0;
  passive = canTxAdministrativeHold = otaInProgress = false;
  epoch = 1;
  levelDelay = 0;
  if (initialSteerMode != SWHEAT_MODE_STOCK) {
    assert(steeringWheelHeatSetMode(initialSteerMode));
    swHeatState.immediatePending = false;
    swHeatState.prevModeForImmediate = initialSteerMode;
  }
}

static void exerciseBootAndPersistence() {
  // 1. Fresh boot (empty NVS): defaults to STOCK and never transmits on stock frames.
  resetHeaters(SWHEAT_MODE_STOCK);
  steeringWheelHeatLoadFromNvs();
  assert(steeringWheelHeatGetMode() == SWHEAT_MODE_STOCK);
  assert(mockNvsWriteCount == 0);
  service(1000);
  receive({0x3B3, 8, {0x80, 0x80, 0x05, 0x30, 0x80, 0, 0xA8, 0x81}});
  receive({0x294, 8, {0x14, 0xC1, 0x40, 0, 0x40}});
  receive({0x7FF, 8, {0x02, 0x53, 0x16, 0x2C, 0x8C, 0x4D, 0xA0, 0x90}});
  service(1200);
  assert(ctrl2Tx == 0 && levelTx == 0 && configTx == 0 && rearTx == 0);

  // 2. Non-AUTO switches from STOCK do not write NVS and always reboot to STOCK.
  for (uint8_t m : {SWHEAT_MODE_LOW, SWHEAT_MODE_HIGH, SWHEAT_MODE_OFF, SWHEAT_MODE_STOCK}) {
    assert(steeringWheelHeatSetMode(m));
    assert(steeringWheelHeatGetMode() == m);
    assert(mockNvsWriteCount == 0);
    swHeatState = {};
    steeringWheelHeatLoadFromNvs();
    assert(steeringWheelHeatGetMode() == SWHEAT_MODE_STOCK);
  }

  // 3. Entering AUTO writes NVS once; repeating AUTO does not rewrite; reboot restores AUTO.
  assert(steeringWheelHeatSetMode(SWHEAT_MODE_AUTO));
  assert(mockNvsWriteCount == 1u && mockNvsHasSaved && mockNvsSavedMode == SWHEAT_MODE_AUTO);
  assert(steeringWheelHeatSetMode(SWHEAT_MODE_AUTO));
  assert(mockNvsWriteCount == 1u);
  swHeatState = {};
  steeringWheelHeatLoadFromNvs();
  assert(steeringWheelHeatGetMode() == SWHEAT_MODE_AUTO);

  // 4. Leaving AUTO to ANY non-AUTO mode (OFF/LOW/HIGH/STOCK) clears AUTO memory to STOCK.
  for (uint8_t leaveMode : {SWHEAT_MODE_OFF, SWHEAT_MODE_LOW, SWHEAT_MODE_HIGH, SWHEAT_MODE_STOCK}) {
    assert(steeringWheelHeatSetMode(SWHEAT_MODE_AUTO));
    const unsigned writesInAuto = mockNvsWriteCount;
    assert(steeringWheelHeatSetMode(leaveMode));
    assert(steeringWheelHeatGetMode() == leaveMode);
    assert(mockNvsWriteCount == writesInAuto + 1u);
    assert(mockNvsSavedMode == SWHEAT_MODE_STOCK);
    // Simulate power cycle / reboot -> returns to STOCK (not AUTO, not manual level).
    swHeatState = {};
    steeringWheelHeatLoadFromNvs();
    assert(steeringWheelHeatGetMode() == SWHEAT_MODE_STOCK);
  }

  // 5. Rear seat heating does NOT persist across reboot.
  assert(rearSeatHeatSetZoneMode(RSEAT_ZONE_LEFT, RSEAT_MODE_L3));
  rearSeatHeatState = {};
  assert(rearSeatHeatGetTargets().left == RSEAT_MODE_STOCK);
  assert(rearSeatHeatGetTargets().center == RSEAT_MODE_STOCK);
  assert(rearSeatHeatGetTargets().right == RSEAT_MODE_STOCK);

  // 6. Reboot restores AUTO and resumes transmitting without extra user input.
  assert(steeringWheelHeatSetMode(SWHEAT_MODE_AUTO));
  swHeatState = {};
  ctrl2Tx = levelTx = configTx = 0;
  steeringWheelHeatLoadFromNvs();
  assert(steeringWheelHeatGetMode() == SWHEAT_MODE_AUTO);
  service(2000);
  receive({0x3B3, 8, {0x80, 0x80, 0x05, 0x30, 0x80, 0, 0xA8, 0x81}});
  receive({0x294, 8, {0x14, 0xC1, 0x40, 0, 0x40}});
  receive({0x7FF, 8, {0x02, 0x53, 0x16, 0x2C, 0x8C, 0x4D, 0xA0, 0x90}});
  assert(ctrl2Tx == 1 && levelTx == 1 && configTx == 1);

  // 7. Corrupt / non-AUTO NVS value or unsupported topology fails closed to STOCK on boot.
  const uint8_t badModes[] = {SWHEAT_MODE_OFF, SWHEAT_MODE_LOW, SWHEAT_MODE_HIGH, 99u};
  for (uint8_t bad : badModes) {
    mockNvsHasSaved = true;
    mockNvsSavedMode = bad;
    swHeatState = {};
    steeringWheelHeatLoadFromNvs();
    assert(steeringWheelHeatGetMode() == SWHEAT_MODE_STOCK);
  }

  mockNvsHasSaved = true;
  mockNvsSavedMode = SWHEAT_MODE_AUTO;
  heatSupported = false;
  swHeatState = {};
  steeringWheelHeatLoadFromNvs();
  assert(steeringWheelHeatGetMode() == SWHEAT_MODE_STOCK);
  heatSupported = true;
}

static bool exerciseRequest(uint8_t byte, uint8_t mask) {
  resetHeaters();
  service(1000);
  can_frame ctrl2 = {0x3B3, 8, {0x80, 0x80, 0x05, 0x30, 0x80, 0, 0xA8, 0x81}};
  receive(ctrl2);
  receive({0x294, 8, {0x14, 0xC1, 0x40, 0, 0x40}});
  receive({0x7FF, 8, {0x02, 0x53, 0x16, 0x2C, 0x8C, 0x4D, 0xA0, 0x90}});
  assert(ctrl2Tx == 1 && levelTx == 1 && configTx == 1);

  // The stock request stays asserted across multiple 200 ms service ticks.
  // An old zero inserted here would give the next high a second rising edge.
  // 0x7FF mux2 stays at 1 on exact 200 ms boundaries (phase 0 != [40..70]).
  ctrl2.data[byte] |= mask;
  nowMs = 1100;
  receive(ctrl2);
  assert(ctrl2Tx == 1);
  service(1200);
  service(1400);
  nowMs = 1600;
  receive(ctrl2);
  service(1600);
  assert(levelTx == 4 && configTx == 1);
  const unsigned stray = ctrl2Tx - 1;
  if (stray) {
    fprintf(stderr, "CAN %c d[%u] mask 0x%02X: %u stale 0x3B3 transmissions during request\n",
            busB ? 'B' : 'A', byte, mask, stray);
    return false;
  }

  // Resume on the next clean frame. Switching to HIGH cancels AUTO refresh.
  ctrl2.data[byte] &= ~mask;
  nowMs = 1700;
  receive(ctrl2);
  assert(ctrl2Tx == 2);
  service(1800);
  assert(ctrl2Tx == 2); // +100 ms < 200 ms -> not yet due
  service(1900);
  assert(ctrl2Tx == 3); // +200 ms anchored step 1 fires!
  assert(steeringWheelHeatSetMode(SWHEAT_MODE_HIGH));
  service(2100);
  assert(ctrl2Tx == 3); // manual HIGH never runs periodic 0x3B3 refresh
  receive(ctrl2);
  assert(ctrl2Tx == 4);
  return true;
}

static void exerciseAutoTiming() {
  const can_frame idle = {0x3B3, 8, {0x80, 0x80, 0x05, 0x30, 0x80, 0, 0xA8, 0x81}};
  const can_frame level = {0x294, 8, {0x14, 0xC1, 0x40, 0, 0x40}};
  for (uint8_t mode : {SWHEAT_MODE_AUTO, SWHEAT_MODE_LOW, SWHEAT_MODE_HIGH}) {
    resetHeaters();
    assert(steeringWheelHeatSetMode(mode));
    service(1000);
    receive(level);
    receive(idle);
    assert(ctrl2Tx == 1);
    const bool automatic = mode == SWHEAT_MODE_AUTO;
    assert(lastLevel == (automatic ? 0xC3 : (mode == SWHEAT_MODE_LOW ? 0xC5 : 0xCD)));
    service(1199);
    assert(ctrl2Tx == 1);
    // At t=1200, 0x294 fires first; 25 ms pacing defers 0x3B3 to t=1225!
    service(1200);
    assert(ctrl2Tx == 1);
    service(1225);
    assert(ctrl2Tx == (automatic ? 2u : 1u));
    service(1400);
    service(1425);
    assert(ctrl2Tx == (automatic ? 3u : 1u));
    service(1600);
    service(1625);
    assert(ctrl2Tx == (automatic ? 4u : 1u));
    service(1800);
    service(1825);
    assert(ctrl2Tx == (automatic ? 5u : 1u));
    assert(swHeatState.auto3b3TxOk == (automatic ? 4u : 0u));
    for (int i = 0; i < 8; ++i)
      assert(lastCtrl2[i] == (i == 4 ? 0x82 : idle.data[i]));
    // Guard band [880..1199] around 1000 ms stock slot: no TX
    service(1880);
    service(2000);
    assert(ctrl2Tx == (automatic ? 5u : 1u));
    // Cycle 1 (+1200 ms) continues seamlessly across a dropped stock frame!
    service(2200);
    service(2225);
    assert(ctrl2Tx == (automatic ? 6u : 1u));
    // Hard timeout at 3000 ms expires 0x3B3 autoRefresh
    service(4000);
    service(4225);
    assert(ctrl2Tx == (automatic ? 6u : 1u));
  }

  // A new frame at a refresh boundary replaces the old one without a double TX.
  resetHeaters();
  service(1000);
  receive(idle);
  nowMs = 1200;
  receive(idle);
  service(1200);
  assert(ctrl2Tx == 2);
  service(1400);
  assert(ctrl2Tx == 3);
  for (unsigned scenario = 0; scenario < 8; ++scenario) {
    resetHeaters();
    service(1000);
    receive(idle);
    can_frame changed = idle;
    nowMs = 1100;
    switch (scenario) {
      case 0: changed.data[4] |= 2; receive(changed); break;
      case 1: changed.can_dlc = 7; receive(changed); break;
      case 2: ++epoch; break;
      case 3: passive = true; break;
      case 4: canTxAdministrativeHold = true; break;
      case 5: otaInProgress = true; break;
      case 6: assert(steeringWheelHeatSetMode(SWHEAT_MODE_STOCK)); break;
      case 7: assert(steeringWheelHeatSetMode(SWHEAT_MODE_OFF)); break;
    }
    service(1200);
    passive = canTxAdministrativeHold = otaInProgress = false;
    assert(steeringWheelHeatSetMode(SWHEAT_MODE_AUTO));
    service(1400);
    assert(ctrl2Tx == 1);
    receive(idle);
    service(1600);
    assert(ctrl2Tx == 3);
  }
  resetHeaters();
  service(0xFFFFFF80u);
  receive(idle);
  service(0x48u);   // +200 ms across uint32_t rollover -> step 1
  service(0x110u);  // +400 ms -> step 2
  service(0x1D8u);  // +600 ms -> step 3
  service(0x2A0u);  // +800 ms -> step 4
  service(0x2F0u);  // +880 ms -> guard band, no TX
  service(0x368u);  // +1000 ms -> guard band, no TX
  assert(ctrl2Tx == 5);
  service(0x430u);  // +1200 ms -> cycle 1 step 5 bridges dropped frame!
  assert(ctrl2Tx == 6);

  // A glovebox request arriving on a refresh boundary cancels that refresh.
  resetHeaters();
  service(1000);
  receive(idle);
  service(1200);
  can_frame request = idle;
  request.data[0] |= 0x01;
  nowMs = 1400;
  receive(request);
  service(1400);
  assert(steeringWheelHeatSetMode(SWHEAT_MODE_AUTO));
  service(1600);
  assert(ctrl2Tx == 2);
  receive(idle);
  service(1800);
  assert(ctrl2Tx == 4);
}

static void exerciseSharedTick() {
  const can_frame idle = {0x3B3, 8, {0x80, 0x80, 0x05, 0x30, 0x80, 0, 0xA8, 0x81}};
  // Verify 25 ms pacing guarantees 0x7FF, 0x294, 0x3B3, 0x273 NEVER collide on the same ms!
  resetHeaters();
  assert(rearSeatHeatSetZoneMode(RSEAT_ZONE_LEFT, RSEAT_MODE_L3));
  service(1000);
  receive({0x7FF, 8, {0x02, 0x53, 0x16, 0x2C, 0x8C, 0x4D, 0xA0, 0x90}});
  receive({0x294, 8, {0x14, 0xC1, 0x40, 0, 0x40}});
  receive(idle);
  receive({0x273, 8, {0x80, 1, 0, 0, 0x64, 0x25, 0x30, 1}});
  assert(configTx == 1 && levelTx == 1 && ctrl2Tx == 1 && rearTx == 1);
  unsigned lastPeriodicMs = 0;
  for (unsigned ms = 1001; ms <= 1879; ++ms) {
    const unsigned totalBefore = configTx + levelTx + ctrl2Tx + rearTx;
    service(ms);
    const unsigned sent = (configTx + levelTx + ctrl2Tx + rearTx) - totalBefore;
    assert(sent <= 1u); // STRICT: at most 1 periodic cabin heat frame per millisecond!
    if (sent == 1u) {
      if (lastPeriodicMs != 0u) assert(ms - lastPeriodicMs >= CABIN_HEAT_TX_PACING_MS);
      lastPeriodicMs = ms;
    }
  }
  // All 4 steps of 0x294, 0x3B3, 0x273 plus phase-anchored +40 ms 0x7FF refreshes completed!
  assert(levelTx == 5 && ctrl2Tx == 5 && rearTx == 5 && configTx >= 4);

  // A hold shorter than a tick still invalidates the template.
  resetHeaters();
  service(1000);
  receive(idle);
  canTxAdministrativeHold = true;
  service(1050);
  canTxAdministrativeHold = false;
  service(1200);
  assert(ctrl2Tx == 1);

  // Earlier submissions can delay this tick until the 3000 ms cache expires.
  resetHeaters();
  nowMs = 951;
  receive(idle);
  nowMs = 1000;
  receive({0x294, 8, {0x14, 0xC1, 0x40, 0, 0x40}});
  service(3950);
  assert(swHeatState.autoRefresh.valid);
  service(3951); // 3951 - 951 == 3000 ms -> expired!
  assert(!swHeatState.autoRefresh.valid);
}

static void exerciseAutoStream() {
  const can_frame idle = {0x3B3, 8, {0x80, 0x80, 0x05, 0x30, 0x80, 0, 0xA8, 0x81}};
  // A) 500 ms stock cycle with realistic 100 ms GTW 0x7FF rotation (mux0..9)
  for (bool missed : {false, true}) {
    resetHeaters();
    service(1000);
    unsigned previous = 0, longest = 0;
    for (unsigned t = 1; t <= 22000; ++t) {
      nowMs = t + 1000;
      const unsigned before = ctrl2Tx;
      if (t % 100 == 37) {
        const uint8_t mux = (uint8_t)((t / 100) % 10);
        if (mux == 2u) receive({0x7FF, 8, {0x02, 0x53, 0x16, 0x2C, 0x8C, 0x4D, 0xA0, 0x90}});
        else receive({0x7FF, 8, {mux, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77}});
      }
      if (t % 500 == 83) receive({0x294, 8, {0x14, 0xC1, 0x40, 0, 0x40}});
      if (t % 500 == 148 && !(missed && t == 10148)) receive(idle);
      service(nowMs);
      if (t == 2000) ctrl2Tx = configTx = levelTx = 0;
      if (t <= 2000 || ctrl2Tx == before) continue;
      if (previous && t - previous > longest) longest = t - previous;
      previous = t;
    }
    // 0x7FF refreshes at +40 ms anchored phase (~5 Hz = ~100 frames in 20 s, never colliding with 100 ms GTW).
    assert(configTx >= 95 && configTx <= 105);
    assert(levelTx == 120 && lastLevel == 0xC3);
    assert(ctrl2Tx == (missed ? 119u : 120u));
    assert(longest <= 230u);
  }

  // B) 1000 ms Model 3 Legacy cycle with 50% RX0OVR drops on 0x7FF mux2, 0x294, and 0x3B3!
  resetHeaters();
  service(1000);
  unsigned prev294 = 0, maxGap294 = 0, prev3b3 = 0, maxGap3b3 = 0, prev7ff = 0, maxGap7ff = 0;
  for (unsigned t = 1; t <= 22000; ++t) {
    nowMs = t + 1000;
    const unsigned b294 = levelTx, b3b3 = ctrl2Tx, b7ff = configTx;
    if (t % 100 == 37) {
      const uint8_t mux = (uint8_t)((t / 100) % 5); // mux2 every 500 ms
      // Drop 50% of mux2 frames to simulate MCP2515 RX0OVR!
      if (mux == 2u) {
        if ((t / 500) % 2 == 0) {
          receive({0x7FF, 8, {0x02, 0x53, 0x16, 0x2C, 0x8C, 0x4D, 0xA0, 0x90}});
        }
      } else {
        receive({0x7FF, 8, {mux, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77}});
      }
    }
    // Drop every other 0x294 & 0x3B3 stock frame (50% loss -> 2000 ms between stock RX!)
    if (t % 1000 == 183 && ((t / 1000) % 2 == 0)) {
      receive({0x294, 8, {0x14, 0xC1, 0x40, 0, 0x40}});
    }
    if (t % 1000 == 419 && ((t / 1000) % 2 == 0)) {
      receive(idle);
    }
    service(nowMs);
    if (t == 2000) ctrl2Tx = configTx = levelTx = 0;
    if (t <= 2000) continue;
    if (levelTx != b294) {
      if (prev294 && t - prev294 > maxGap294) maxGap294 = t - prev294;
      prev294 = t;
    }
    if (ctrl2Tx != b3b3) {
      if (prev3b3 && t - prev3b3 > maxGap3b3) maxGap3b3 = t - prev3b3;
      prev3b3 = t;
    }
    if (configTx != b7ff) {
      if (prev7ff && t - prev7ff > maxGap7ff) maxGap7ff = t - prev7ff;
      prev7ff = t;
    }
  }
  // Even with 50% RX0OVR frame drops on ALL 3 IDs:
  // - 0x7FF mux2 stays continuous (~4-5 Hz, max gap <= 300 ms instead of >2000 ms!)
  // - 0x294 & 0x3B3 stay continuous across dropped stock frames (max gap <= 450 ms instead of >1200 ms!)
  assert(configTx >= 80 && maxGap7ff <= 300u);
  assert(levelTx >= 85 && maxGap294 <= 450u);
  assert(ctrl2Tx >= 85 && maxGap3b3 <= 450u);

  can_frame open = idle;
  open.data[0] |= 1;
  for (unsigned offset = 1; offset <= 500; ++offset) {
    resetHeaters();
    service(1000);
    receive(idle);
    for (unsigned t = 1; t <= 1500; ++t) {
      nowMs = t + 1000;
      const unsigned before = ctrl2Tx;
      if (t >= offset && (t - offset) % 500 == 0) receive(open);
      service(nowMs);
      if (t >= offset) assert(ctrl2Tx == before);
    }
  }
}

static void exerciseFeedback() {
  resetHeaters();
  service(1000);
  can_frame feedback = {0x343, 8, {0, 0, 0, 0, 0, 0, 0x80, 100}};
  receive(feedback);
  assert(swHeatState.vc343Valid && swHeatState.vc343Ms == 1000);
  feedback.data[7] = 0;
  receive(feedback);
  feedback.data[7] = 127; // unavailable data never enters the denominator
  receive(feedback);
  assert(swHeatState.vc343Nonzero == 1 && swHeatState.vc343Samples == 2);
  assert(steeringWheelHeatSetMode(SWHEAT_MODE_AUTO));
  assert(swHeatState.vc343Samples == 2);
  assert(steeringWheelHeatSetMode(SWHEAT_MODE_HIGH));
  assert(swHeatState.vc343Nonzero == 0 && swHeatState.vc343Samples == 0);
  assert(!swHeatState.vc343Valid && !swHeatState.vcIsReq);
}

// Exercise both cached IDs. No live request may be copied or interrupted by
// an older idle template, even on a mode change or restoration to stock.
static bool exerciseCachedId(bool rear, uint8_t byte, uint8_t mask) {
  resetHeaters();
  can_frame idle = rear ? can_frame{0x273, 8, {0x80, 1, 0, 0, 0x64, 0x25, 0x30, 1}}
                        : can_frame{0x294, 8, {0x14, 0xC1, 0x40, 0, 0x40}};
  unsigned &count = rear ? rearTx : levelTx;
  if (rear) assert(rearSeatHeatSetZoneMode(RSEAT_ZONE_LEFT, RSEAT_MODE_L1));
  service(1000);
  receive(idle);
  assert(count == 1);
  can_frame request = idle;
  request.data[byte] |= mask;
  nowMs = 1100;
  receive(request);
  service(1200);
  if (rear) assert(rearSeatHeatSetZoneMode(RSEAT_ZONE_LEFT, RSEAT_MODE_L2));
  else assert(steeringWheelHeatSetMode(SWHEAT_MODE_LOW));
  service(1250);
  service(1400);
  if (rear) assert(rearSeatHeatSetZoneMode(RSEAT_ZONE_ALL, RSEAT_MODE_STOCK));
  else assert(steeringWheelHeatSetMode(SWHEAT_MODE_STOCK));
  service(1450);
  if (count != 1) {
    fprintf(stderr, "CAN %c 0x%X d[%u] mask 0x%02X: %u heater transmissions during request\n",
            busB ? 'B' : 'A', idle.can_id, byte, mask, count - 1);
    return false;
  }
  if (rear) assert(rearSeatHeatSetZoneMode(RSEAT_ZONE_LEFT, RSEAT_MODE_L3));
  else assert(steeringWheelHeatSetMode(SWHEAT_MODE_HIGH));
  service(1600);
  assert(count == 1);
  nowMs = 1700;
  receive(idle);
  assert(count == 2);
  service(1800);
  assert(count == 2); // +100 ms < 200 ms -> anchored refresh not yet due
  service(1900);
  assert(count == 3); // +200 ms anchored refresh fires!
  return true;
}

static void exerciseFieldForensicsRegressions() {
  const can_frame gtw = {0x7FF, 8, {0x02, 0x53, 0x16, 0x2C, 0x8C, 0x51, 0xA0, 0x90}};
  const can_frame lvl = {0x294, 8, {0x14, 0xC1, 0x40, 0, 0x40}};
  const can_frame c2  = {0x3B3, 8, {0x80, 0x80, 0x05, 0x30, 0x80, 0, 0xA8, 0x81}};
  const can_frame rsh = {0x273, 8, {0x80, 1, 0, 0, 0x64, 0x25, 0x30, 1}};

  // 1) Exact field forensics repro (CAN A): persisted AUTO boots while CAN B is
  //    not fresh yet (FRESH_MASK -> canTxMcpSend returns attempted=false).
  //    Software barrier rejections MUST NEVER increment mcpTxFail or
  //    mcpTxFailConsecutive (which previously hit >5 at 2000 ms -> fake Bus-Off).
  if (!busB) {
    resetHeaters(SWHEAT_MODE_STOCK);
    mockNvsHasSaved = true;
    mockNvsSavedMode = SWHEAT_MODE_AUTO;
    steeringWheelHeatLoadFromNvs();
    assert(rearSeatHeatSetZoneMode(RSEAT_ZONE_LEFT, RSEAT_MODE_L2));
    mockMcpBarrierAllows = false;
    nowMs = 288;
    receive(gtw);
    receive(lvl);
    receive(c2);
    receive(rsh);
    for (uint32_t t = 288; t <= 2488; t += 200) {
      service(t);
    }
    assert(mcpTxFail == 0 && mcpTxFailConsecutive == 0);
    assert(swHeatState.txFail == 0 && swHeatState.cfg7ffTxFail == 0 && swHeatState.cfg3b3TxFail == 0);
    assert(rearSeatHeatState.txFail == 0);
    assert(swHeatState.blockedCount > 0 && rearSeatHeatState.blockedCount > 0);
    mockMcpBarrierAllows = true;
  }

  // 2) Startup 3 s settle / RXEP physical error gate: while bus is settling or
  //    reporting RXEP/TXBO, passive observation works but ZERO frames are
  //    transmitted, and any pending 0x3B3 auto-refresh is cancelled.
  resetHeaters(SWHEAT_MODE_AUTO);
  assert(rearSeatHeatSetZoneMode(RSEAT_ZONE_RIGHT, RSEAT_MODE_L1));
  mockBusHealth = CABIN_HEAT_BUS_BLOCKED;
  nowMs = 288;
  receive(gtw);
  receive(lvl);
  receive(c2);
  receive(rsh);
  service(488);
  service(688);
  assert(configTx == 0 && levelTx == 0 && ctrl2Tx == 0 && rearTx == 0);
  assert(mcpTxFail == 0 && mcpTxFailConsecutive == 0);
  assert(swHeatState.gtwMux2Valid && swHeatState.stockValid && rearSeatHeatState.safeTemplateValid);
  const String settleJson = steeringWheelHeatStatusJson();
  assert(settleJson.find("\"state\":\"BUS_SETTLE_OR_BACKOFF\"") != std::string::npos);
  assert(settleJson.find("\"busHealthy\":false") != std::string::npos);

  // Stock frames continue arriving passively during the 3 s settle window (still 0 TX).
  nowMs = 2800;
  receive(lvl);
  receive(rsh);
  assert(configTx == 0 && levelTx == 0 && ctrl2Tx == 0 && rearTx == 0);

  // Once 3 s dual-bus settle completes, anchored refresh & RX follow resume cleanly (paced >= 25 ms).
  mockBusHealth = CABIN_HEAT_BUS_HEALTHY;
  service(3000); // +200 ms after 2800 -> 0x294 fires first
  assert(configTx == 0 && levelTx == 1 && rearTx == 0);
  service(3025); // +25 ms pacing -> 0x273 fires without colliding with 0x294!
  assert(configTx == 0 && levelTx == 1 && rearTx == 1);
  nowMs = 3040;
  receive(gtw);
  assert(configTx == 1);
  nowMs = 3350;
  receive(c2);
  assert(ctrl2Tx == 1 && swHeatState.autoRefresh.valid);
  // Sudden hard bus error between ticks immediately cancels pending 0x3B3 refresh.
  mockBusHealth = CABIN_HEAT_BUS_BLOCKED;
  service(3550);
  assert(ctrl2Tx == 1 && !swHeatState.autoRefresh.valid);
  mockBusHealth = CABIN_HEAT_BUS_HEALTHY;
  service(3750);
  assert(ctrl2Tx == 1); // stays cancelled until a fresh clean 0x3B3 arrives

  // 2b) Strict Vehicle/Body bus isolation for 0x7FF mux2:
  //     A 0x7FF mux2 frame arriving on the NON-vehicle bus (e.g. Chassis CAN B
  //     when Vehicle bus is CAN A) MUST be completely ignored and NEVER transmitted!
  resetHeaters(SWHEAT_MODE_AUTO);
  nowMs = 4000;
  if (!busB) {
    twai_message_t wrongBus7ff = {};
    wrongBus7ff.identifier = 0x7FFu;
    wrongBus7ff.data_length_code = 8u;
    memcpy(wrongBus7ff.data, gtw.data, 8u);
    cabinHeatObserve7ffCanB(wrongBus7ff, true);
  } else {
    cabinHeatObserve7ffCanA(gtw, true);
  }
  assert(configTx == 0 && !swHeatState.gtwMux2Valid && !swHeatState.any7ffValid);

  // 3) Transient ALLTXBUSY resilience & consecutive >= 3 HW TX error backoff:
  //    1 or 2 transient TX fails DO NOT freeze cabin heat for 1.5 s (and keep
  //    autoRefresh intact); 3 consecutive HW fails trigger 1.5 s backoff so
  //    mcpTxFailConsecutive stops at 3 (safely < 6 Bus-Off threshold).
  resetHeaters(SWHEAT_MODE_AUTO);
  assert(rearSeatHeatSetZoneMode(RSEAT_ZONE_LEFT, RSEAT_MODE_L3));
  nowMs = 4900;
  receive(gtw);
  receive(lvl);
  receive(c2);
  receive(rsh);
  const unsigned baseCfg = configTx, baseLvl = levelTx, baseC2 = ctrl2Tx, baseRear = rearTx;
  // Single transient fail at 5100 -> NO 1.5 s freeze, autoRefresh stays valid!
  mockHwSendOk = false;
  service(5100); // 1st fail (0x294)
  assert(swHeatState.txFail == 1 && swHeatState.autoRefresh.valid);
  assert(steeringWheelHeatStatusJson().find("\"state\":\"ACTIVE\"") != std::string::npos);
  // Recovers immediately on the very next clean TX at 5125 (streak resets to 0)!
  mockHwSendOk = true;
  service(5125); // 0x3B3 succeeds -> streak resets to 0
  assert(ctrl2Tx == baseC2 + 1);
  if (!busB) assert(mcpTxFailConsecutive == 0);

  // Now simulate 3 consecutive HW fails (persistent bus fault) -> triggers 1.5 s backoff!
  mockHwSendOk = false;
  service(5300); // fail #1 (0x294)
  service(5325); // fail #2 (0x3B3)
  service(5350); // fail #3 (0x273) -> threshold=3 reached -> 1.5 s backoff armed!
  assert(!swHeatState.autoRefresh.valid);
  assert(steeringWheelHeatStatusJson().find("\"state\":\"BUS_SETTLE_OR_BACKOFF\"") != std::string::npos);
  const uint32_t failCountAtBackoff = mcpTxFail;
  for (uint32_t t = 5400; t <= 6800; t += 100) {
    service(t); // completely silent during [5350, 6850)
  }
  if (!busB) {
    assert(mcpTxFail == failCountAtBackoff && mcpTxFailConsecutive == 3);
  }
  // Bus recovers after 1500 ms cooldown (>= 5350 + 1500 = 6850)
  mockHwSendOk = true;
  nowMs = 6850;
  receive(gtw);
  receive(lvl);
  receive(rsh);
  assert(configTx == baseCfg + 1 && levelTx == baseLvl + 1 && rearTx == baseRear + 1);
  if (!busB) {
    assert(mcpTxFailConsecutive == 0);
  }

  // 4) EFLG=0x55 (TXWAR/TXEP -> CABIN_HEAT_BUS_DEGRADED) self-healing probes:
  //    Suppresses all 200 ms periodic refreshes, allows at most 1 RX-follow
  //    probe per 1000 ms to walk TEC back below 96 without ever deadlocking!
  resetHeaters(SWHEAT_MODE_AUTO);
  mockBusHealth = CABIN_HEAT_BUS_DEGRADED;
  nowMs = 8000;
  receive(lvl); // 1st probe allowed at 8000!
  receive(gtw); // throttled (<1000 ms since 8000)
  receive(c2);  // throttled (<1000 ms since 8000)
  assert(levelTx == 1 && configTx == 0 && ctrl2Tx == 0);
  assert(!swHeatState.autoRefresh.valid);
  const String degJson = steeringWheelHeatStatusJson();
  assert(degJson.find("\"state\":\"DEGRADED_SELF_HEAL\"") != std::string::npos);
  for (uint32_t t = 8200; t <= 8800; t += 200) {
    service(t); // periodic refreshes 100% suppressed while DEGRADED
  }
  nowMs = 8999;
  receive(gtw); // 999 ms < 1000 ms -> still throttled
  assert(levelTx == 1 && configTx == 0 && ctrl2Tx == 0);
  nowMs = 9000;
  receive(gtw); // >= 1000 ms -> 2nd gentle self-heal probe allowed!
  assert(configTx == 1 && levelTx == 1);
  // Once clean probes walk TEC below 96, HEALTHY resumes full operation seamlessly.
  mockBusHealth = CABIN_HEAT_BUS_HEALTHY;
  nowMs = 9200;
  receive(lvl);
  receive(c2);
  service(9400);
  service(9425);
  assert(levelTx == 3 && ctrl2Tx == 2);
}

int main() {
  bool ok = true;
  for (bool b : {false, true}) {
    busB = b;
    exerciseBootAndPersistence();
    exerciseFieldForensicsRegressions();
    resetHeaters();
    service(1000);
    receive({0x1F9, 8, {}}); // four individual door requests belong to VCSEC
    receive({0x273, 8, {}}); // rear seats in STOCK even with wheel heat on
    receive({0x273, 8, {0, 0, 0x04}});
    service(1200);
    assert(ctrl2Tx == 0 && levelTx == 0 && configTx == 0 && rearTx == 0);
    ok &= exerciseRequest(0, 0x01); // glovebox
    ok &= exerciseRequest(0, 0x02); // trunk
    ok &= exerciseRequest(1, 0x20); // alarm
    exerciseAutoTiming();
    exerciseSharedTick();
    exerciseAutoStream();
    exerciseFeedback();
    for (uint8_t lock = 1; lock <= 6; ++lock) {
      ok &= exerciseCachedId(true, 2, lock << 1); // local/remote lock, unlock, reserved
    }
    ok &= exerciseCachedId(true, 0, 0x20); // front trunk
    ok &= exerciseCachedId(true, 6, 0x40); // remote rear trunk
    ok &= exerciseCachedId(true, 6, 0x80); // remote front trunk
    ok &= exerciseCachedId(false, 6, 0x80); // close trunk
    ok &= exerciseCachedId(false, 6, 0x21); // vent window
    ok &= exerciseCachedId(false, 0, 0x01); // flash lights
    ok &= exerciseCachedId(false, 1, 0x10); // headlight pulse
  }
  if (!ok) return 1;
  puts("PASS cabin heat runtime (CAN A/B, shared action frames)");
}
