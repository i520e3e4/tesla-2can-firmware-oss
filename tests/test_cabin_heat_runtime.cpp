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
constexpr int ESP_OK = 0, CAN_TX_FRESH_VH = 1;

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
  recordTx(f->can_id, f->data);
  err = MCP2515::ERROR_OK;
  return true;
}
esp_err_t canTxTwaiTransmitWithMask(twai_message_t *f, uint32_t, int) {
  assert(busB && f->data_length_code == 8);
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
  ctrl2.data[byte] |= mask;
  nowMs = 1100;
  receive(ctrl2);
  assert(ctrl2Tx == 1);
  service(1200);
  service(1400);
  nowMs = 1600;
  receive(ctrl2);
  service(1600);
  assert(levelTx == 4 && configTx == 4);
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
  assert(ctrl2Tx == 3); // first shared tick after the new idle frame
  assert(steeringWheelHeatSetMode(SWHEAT_MODE_HIGH));
  service(2000);
  assert(ctrl2Tx == 3);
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
    service(1200);
    assert(ctrl2Tx == (automatic ? 2u : 1u));
    service(1400);
    assert(ctrl2Tx == (automatic ? 3u : 1u));
    assert(swHeatState.auto3b3TxOk == (automatic ? 2u : 0u));
    for (int i = 0; i < 8; ++i)
      assert(lastCtrl2[i] == (i == 4 ? 0x82 : idle.data[i]));
    service(1600);
    service(2000);
    assert(ctrl2Tx == (automatic ? 3u : 1u));
  }

  // A new frame at a timer boundary replaces the old one without a double TX.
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
  service(0x48u);
  service(0x110u);
  service(0x1D8u);
  assert(ctrl2Tx == 3);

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
  for (unsigned offset = 0; offset < 200; ++offset) {
    resetHeaters();
    service(1000);
    receive({0x7FF, 8, {0x02, 0x53, 0x16, 0x2C, 0x8C, 0x4D, 0xA0, 0x90}});
    receive({0x294, 8, {0x14, 0xC1, 0x40, 0, 0x40}});
    nowMs = 1000 + offset;
    receive(idle);
    unsigned expected = 1;
    for (unsigned ms = nowMs; ms <= 1800; ++ms) {
      service(ms);
      if (ms > 1000 && ms % 200 == 0 && ms - (1000 + offset) < 500) {
        ++expected;
        assert(lastIds[0] == 0x7FF && lastIds[1] == 0x294 && lastIds[2] == 0x3B3);
      }
      assert(ctrl2Tx == expected && swHeatState.auto3b3TxOk == expected - 1);
    }
  }
  // A hold shorter than a tick still invalidates the template.
  resetHeaters();
  service(1000);
  receive(idle);
  canTxAdministrativeHold = true;
  service(1050);
  canTxAdministrativeHold = false;
  service(1200);
  assert(ctrl2Tx == 1);

  // Earlier submissions can delay this tick until the cache expires.
  resetHeaters();
  service(1000);
  receive({0x294, 8, {0x14, 0xC1, 0x40, 0, 0x40}});
  nowMs = 1101;
  receive(idle);
  service(1200);
  service(1400);
  levelDelay = 1;
  service(1600);
  assert(nowMs == 1601 && ctrl2Tx == 3);
}

static void exerciseAutoStream() {
  const can_frame idle = {0x3B3, 8, {0x80, 0x80, 0x05, 0x30, 0x80, 0, 0xA8, 0x81}};
  for (bool missed : {false, true}) {
    resetHeaters();
    service(1000);
    unsigned previous = 0, longest = 0;
    for (unsigned t = 1; t <= 22000; ++t) {
      nowMs = t + 1000;
      const unsigned before = ctrl2Tx;
      if (t % 2000 == 37) receive({0x7FF, 8, {0x02, 0x53, 0x16, 0x2C, 0x8C, 0x4D, 0xA0, 0x90}});
      if (t % 500 == 83) receive({0x294, 8, {0x14, 0xC1, 0x40, 0, 0x40}});
      if (t % 500 == 148 && !(missed && t == 10148)) receive(idle);
      service(nowMs);
      if (t == 2000) ctrl2Tx = configTx = levelTx = 0;
      if (t <= 2000 || ctrl2Tx == before) continue;
      if (previous && t - previous > longest) longest = t - previous;
      previous = t;
    }
    assert(configTx == 110 && levelTx == 140 && lastLevel == 0xC3);
    assert(ctrl2Tx == (missed ? 136u : 140u));
    // A missing frame must leave a gap rather than extend the 500 ms window.
    assert(longest == (missed ? 648u : 200u));
  }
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
  assert(count == 3);
  return true;
}

int main() {
  bool ok = true;
  for (bool b : {false, true}) {
    busB = b;
    exerciseBootAndPersistence();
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
