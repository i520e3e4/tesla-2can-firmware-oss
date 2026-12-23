#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "steering_wheel_heat_pure.h"
#include "vehicle_profile.h"

int main() {
  // 1. Real-car observed stock 0x294 frame: 14 C1 40 00 40 00 00 00
  const uint8_t stockC1[8] = {0x14, 0xC1, 0x40, 0x00, 0x40, 0x00, 0x00, 0x00};
  uint8_t out[8] = {};

  // Decode stock C1 -> auto=0, level=0 -> OFF
  uint8_t autoReq = 9u, levelReq = 9u;
  steeringWheelHeatDecodeByte1Pure(stockC1[1], autoReq, levelReq);
  assert(autoReq == 0u && levelReq == 0u);
  assert(strcmp(steeringWheelHeatDecodedNamePure(0xC1u), "OFF") == 0);
  assert(strcmp(steeringWheelHeatDecodedNamePure(0xC3u), "AUTO") == 0);
  assert(strcmp(steeringWheelHeatDecodedNamePure(0xC5u), "LOW") == 0);
  assert(strcmp(steeringWheelHeatDecodedNamePure(0xCDu), "HIGH") == 0);

  // Patch byte1 verification against observed baicyber values
  assert(steeringWheelHeatPatchByte1Pure(0xC1u, SWHEAT_MODE_STOCK) == 0xC1u);
  assert(steeringWheelHeatPatchByte1Pure(0xC1u, SWHEAT_MODE_OFF) == 0xC1u);
  assert(steeringWheelHeatPatchByte1Pure(0xC1u, SWHEAT_MODE_AUTO) == 0xC3u);
  assert(steeringWheelHeatPatchByte1Pure(0xC1u, SWHEAT_MODE_LOW) == 0xC5u);
  assert(steeringWheelHeatPatchByte1Pure(0xC1u, SWHEAT_MODE_HIGH) == 0xCDu);

  // Preserve non-heat bits (mask 0xF1) for arbitrary byte1 values
  assert(steeringWheelHeatPatchByte1Pure(0x5Fu, SWHEAT_MODE_OFF) == 0x51u);
  assert(steeringWheelHeatPatchByte1Pure(0xA0u, SWHEAT_MODE_AUTO) == 0xA2u);
  assert(steeringWheelHeatPatchByte1Pure(0xA0u, SWHEAT_MODE_LOW) == 0xA4u);
  assert(steeringWheelHeatPatchByte1Pure(0xA0u, SWHEAT_MODE_HIGH) == 0xACu);

  // 2. Follow-on-RX behavior
  // STOCK never transmits
  assert(!steeringWheelHeatPrepareFollowFramePure(SWHEAT_MODE_STOCK, stockC1, 8u, out));
  // OFF when stock is already OFF (0xC1) -> no redundant TX
  assert(!steeringWheelHeatPrepareFollowFramePure(SWHEAT_MODE_OFF, stockC1, 8u, out));
  // AUTO -> 0xC3
  assert(steeringWheelHeatPrepareFollowFramePure(SWHEAT_MODE_AUTO, stockC1, 8u, out));
  assert(out[0] == 0x14u && out[1] == 0xC3u && out[2] == 0x40u && out[4] == 0x40u);
  // LOW -> 0xC5
  assert(steeringWheelHeatPrepareFollowFramePure(SWHEAT_MODE_LOW, stockC1, 8u, out));
  assert(out[1] == 0xC5u);
  // HIGH -> 0xCD
  assert(steeringWheelHeatPrepareFollowFramePure(SWHEAT_MODE_HIGH, stockC1, 8u, out));
  assert(out[1] == 0xCDu);
  // Force OFF when stock is HIGH (0xCD) -> 0xC1
  uint8_t stockCD[8] = {0x14, 0xCD, 0x40, 0x00, 0x40, 0x00, 0x00, 0x00};
  assert(steeringWheelHeatPrepareFollowFramePure(SWHEAT_MODE_OFF, stockCD, 8u, out));
  assert(out[1] == 0xC1u);
  // Already matching HIGH -> no redundant TX
  assert(!steeringWheelHeatPrepareFollowFramePure(SWHEAT_MODE_HIGH, stockCD, 8u, out));
  // Bad DLC / null / invalid mode fail closed
  assert(!steeringWheelHeatPrepareFollowFramePure(SWHEAT_MODE_HIGH, stockC1, 7u, out));
  assert(!steeringWheelHeatPrepareFollowFramePure(SWHEAT_MODE_HIGH, nullptr, 8u, out));
  assert(!steeringWheelHeatPrepareFollowFramePure(99u, stockC1, 8u, out));

  // 3. 3000 ms freshness timeout (including uint32 wraparound)
  assert(!steeringWheelHeatStockFreshPure(false, 1000u, 1000u));
  assert(steeringWheelHeatStockFreshPure(true, 1000u, 1000u));
  assert(steeringWheelHeatStockFreshPure(true, 1000u, 4000u));
  assert(!steeringWheelHeatStockFreshPure(true, 1000u, 4001u));
  assert(steeringWheelHeatStockFreshPure(true, 0xFFFFFF00u, 0x00000100u));
  assert(!steeringWheelHeatStockFreshPure(true, 0xFFFFFF00u, 0x00000C00u));

  // 4. Immediate single-shot TX on mode change
  // Fresh STOCK -> HIGH sends 0xCD
  assert(steeringWheelHeatPrepareImmediateFramePure(
      SWHEAT_MODE_STOCK, SWHEAT_MODE_HIGH, true, 1000u, 1400u, stockC1, out));
  assert(out[1] == 0xCDu);
  // Stale (>3000 ms) refuses to transmit
  assert(!steeringWheelHeatPrepareImmediateFramePure(
      SWHEAT_MODE_STOCK, SWHEAT_MODE_HIGH, true, 1000u, 4001u, stockC1, out));
  // Fresh HIGH -> OFF sends 0xC1 even when stock is 0xC1 (instant turn-off)
  assert(steeringWheelHeatPrepareImmediateFramePure(
      SWHEAT_MODE_HIGH, SWHEAT_MODE_OFF, true, 1000u, 1800u, stockC1, out));
  assert(out[1] == 0xC1u);
  // Fresh HIGH -> STOCK sends cached stock frame once to restore immediately
  assert(steeringWheelHeatPrepareImmediateFramePure(
      SWHEAT_MODE_HIGH, SWHEAT_MODE_STOCK, true, 1000u, 1800u, stockC1, out));
  assert(memcmp(out, stockC1, 8u) == 0);
  // STOCK -> STOCK never transmits
  assert(!steeringWheelHeatPrepareImmediateFramePure(
      SWHEAT_MODE_STOCK, SWHEAT_MODE_STOCK, true, 1000u, 1200u, stockC1, out));

  // Even a fresh template marked valid must never repeat an action on restore.
  auto checkAction = [&](int byte, uint8_t mask) {
    uint8_t frame[8];
    memcpy(frame, stockC1, 8);
    frame[byte] |= mask;
    assert(!steeringWheelHeatPrepareFollowFramePure(SWHEAT_MODE_AUTO, frame, 8u, out));
    assert(!steeringWheelHeatPrepareImmediateFramePure(
        SWHEAT_MODE_HIGH, SWHEAT_MODE_LOW, true, 1000u, 1200u, frame, out));
    assert(!steeringWheelHeatPrepareImmediateFramePure(
        SWHEAT_MODE_HIGH, SWHEAT_MODE_STOCK, true, 1000u, 1200u, frame, out));
  };
  for (uint8_t flash = 1; flash <= 3; ++flash) checkAction(0, flash);
  checkAction(1, 0x10); // headlight pulse
  for (uint8_t window = 1; window <= 7; ++window) checkAction(6, window << 4);
  checkAction(6, 0x80); // close trunk

  // 5. Mode string parser
  uint8_t parsed = 255u;
  assert(steeringWheelHeatParseModePure("0", parsed) && parsed == SWHEAT_MODE_STOCK);
  assert(steeringWheelHeatParseModePure("stock", parsed) && parsed == SWHEAT_MODE_STOCK);
  assert(steeringWheelHeatParseModePure("OFF", parsed) && parsed == SWHEAT_MODE_OFF);
  assert(steeringWheelHeatParseModePure("1", parsed) && parsed == SWHEAT_MODE_OFF);
  assert(steeringWheelHeatParseModePure("auto", parsed) && parsed == SWHEAT_MODE_AUTO);
  assert(steeringWheelHeatParseModePure("2", parsed) && parsed == SWHEAT_MODE_AUTO);
  assert(steeringWheelHeatParseModePure("low", parsed) && parsed == SWHEAT_MODE_LOW);
  assert(steeringWheelHeatParseModePure("L1", parsed) && parsed == SWHEAT_MODE_LOW);
  assert(steeringWheelHeatParseModePure("3", parsed) && parsed == SWHEAT_MODE_LOW);
  assert(steeringWheelHeatParseModePure("high", parsed) && parsed == SWHEAT_MODE_HIGH);
  assert(steeringWheelHeatParseModePure("l2", parsed) && parsed == SWHEAT_MODE_HIGH);
  assert(steeringWheelHeatParseModePure("4", parsed) && parsed == SWHEAT_MODE_HIGH);
  assert(!steeringWheelHeatParseModePure("", parsed));
  assert(!steeringWheelHeatParseModePure("5", parsed));
  assert(!steeringWheelHeatParseModePure("turbo", parsed));

  // 6. Vehicle profile / topology gating
  assert(vehicleProfileSteeringHeatSupported(VEHICLE_MODEL_3_LEGACY, VEHICLE_TOPOLOGY_STANDARD_BODY_CHASSIS));
  assert(vehicleProfileVehicleBusOnCanA(VEHICLE_MODEL_3_LEGACY, VEHICLE_TOPOLOGY_STANDARD_BODY_CHASSIS));
  assert(!vehicleProfileVehicleBusOnCanB(VEHICLE_MODEL_3_LEGACY, VEHICLE_TOPOLOGY_STANDARD_BODY_CHASSIS));

  assert(vehicleProfileSteeringHeatSupported(VEHICLE_MODEL_Y_JUNIPER, VEHICLE_TOPOLOGY_STANDARD_BODY_CHASSIS));
  assert(vehicleProfileSteeringHeatSupported(VEHICLE_MODEL_3_HIGHLAND, VEHICLE_TOPOLOGY_STANDARD_BODY_CHASSIS));

  assert(vehicleProfileSteeringHeatSupported(VEHICLE_MODEL_YL, VEHICLE_TOPOLOGY_YL_PARTY_VH));
  assert(!vehicleProfileVehicleBusOnCanA(VEHICLE_MODEL_YL, VEHICLE_TOPOLOGY_YL_PARTY_VH));
  assert(vehicleProfileVehicleBusOnCanB(VEHICLE_MODEL_YL, VEHICLE_TOPOLOGY_YL_PARTY_VH));

  assert(!vehicleProfileSteeringHeatSupported(VEHICLE_MODEL_3_LEGACY, VEHICLE_TOPOLOGY_STANDARD_PARTY_CHASSIS));
  assert(!vehicleProfileSteeringHeatSupported(VEHICLE_MODEL_S_2017, VEHICLE_TOPOLOGY_YL_PARTY_VH));
  assert(!vehicleProfileSteeringHeatSupported(VEHICLE_PROFILE_NONE, VEHICLE_TOPOLOGY_NONE));

  // 7. 0x7FF mux2 on-demand heater enablement (tested on real 2021 Model 3 frame)
  const uint8_t real7ffMux2[8] = {0x02, 0x53, 0x16, 0x2C, 0x8C, 0x4D, 0xA0, 0x90};
  assert(!cabinHeatPrepare7ffMux2Pure(false, false, real7ffMux2, 8u, out));
  assert(cabinHeatPrepare7ffMux2Pure(true, false, real7ffMux2, 8u, out));
  assert(out[1] == 0x53u && out[4] == 0x8Eu);
  assert(cabinHeatPrepare7ffMux2Pure(false, true, real7ffMux2, 8u, out));
  assert(out[1] == 0x57u && out[4] == 0x8Cu);
  assert(cabinHeatPrepare7ffMux2Pure(true, true, real7ffMux2, 8u, out));
  assert(out[1] == 0x57u && out[4] == 0x8Eu);
  // Already enabled -> no redundant TX
  assert(!cabinHeatPrepare7ffMux2Pure(true, true, out, 8u, out));
  // Non-mux2 (e.g. mux1 country / mux3 map) -> NEVER touched
  const uint8_t real7ffMux1[8] = {0x01, 0xA5, 0x4E, 0x43, 0x02, 0x04, 0x7B, 0x00};
  assert(!cabinHeatPrepare7ffMux2Pure(true, true, real7ffMux1, 8u, out));

  // 8. 0x3B3 bit 33 linkage (tested on real 2021 Model 3 frame)
  const uint8_t real3b3[8] = {0x80, 0x80, 0x05, 0x30, 0x80, 0x00, 0xA8, 0x81};
  assert(!steeringWheelHeatPrepare3b3FollowPure(SWHEAT_MODE_STOCK, real3b3, 8u, out));
  assert(!steeringWheelHeatPrepare3b3FollowPure(SWHEAT_MODE_OFF, real3b3, 8u, out));
  assert(steeringWheelHeatPrepare3b3FollowPure(SWHEAT_MODE_HIGH, real3b3, 8u, out));
  assert(out[4] == 0x82u);
  uint8_t bad3b3[8];
  memcpy(bad3b3, real3b3, 8u);
  bad3b3[0] |= 0x02u; // trunk request pulse -> skip!
  assert(!steeringWheelHeatPrepare3b3FollowPure(SWHEAT_MODE_HIGH, bad3b3, 8u, out));

  // 9. VCRIGHT 0x343 / 0x243 feedback decoding
  const uint8_t real343[8] = {0x32, 0x92, 0x5C, 0x0E, 0x9C, 0x00, 0x80, 0x64}; // req=1, dc=100%
  bool vcReq = false; uint8_t vcDc = 0u;
  vcRightDecode343SteerHeatPure(real343, vcReq, vcDc);
  assert(vcReq && vcDc == 100u);
  const uint8_t real243m3[8] = {0xC3, 0x21, 0x00, 0x03, 0xE6, 0x47, 0x83, 0x00};
  uint8_t vcSt = 0u;
  assert(vcRightDecode243SteerHeatPure(real243m3, vcSt) && vcSt == 3u);

  // 10. Boot mode resolution & persist value (AUTO-only memory)
  assert(steeringWheelHeatPersistValuePure(SWHEAT_MODE_STOCK) == SWHEAT_MODE_STOCK);
  assert(steeringWheelHeatPersistValuePure(SWHEAT_MODE_OFF) == SWHEAT_MODE_STOCK);
  assert(steeringWheelHeatPersistValuePure(SWHEAT_MODE_AUTO) == SWHEAT_MODE_AUTO);
  assert(steeringWheelHeatPersistValuePure(SWHEAT_MODE_LOW) == SWHEAT_MODE_STOCK);
  assert(steeringWheelHeatPersistValuePure(SWHEAT_MODE_HIGH) == SWHEAT_MODE_STOCK);

  assert(steeringWheelHeatResolveBootModePure(false, SWHEAT_MODE_AUTO, true) == SWHEAT_MODE_STOCK);
  assert(steeringWheelHeatResolveBootModePure(true, SWHEAT_MODE_STOCK, true) == SWHEAT_MODE_STOCK);
  assert(steeringWheelHeatResolveBootModePure(true, SWHEAT_MODE_OFF, true) == SWHEAT_MODE_STOCK);
  assert(steeringWheelHeatResolveBootModePure(true, SWHEAT_MODE_AUTO, true) == SWHEAT_MODE_AUTO);
  assert(steeringWheelHeatResolveBootModePure(true, SWHEAT_MODE_LOW, true) == SWHEAT_MODE_STOCK);
  assert(steeringWheelHeatResolveBootModePure(true, SWHEAT_MODE_HIGH, true) == SWHEAT_MODE_STOCK);
  assert(steeringWheelHeatResolveBootModePure(true, 99u, true) == SWHEAT_MODE_STOCK);
  assert(steeringWheelHeatResolveBootModePure(true, SWHEAT_MODE_AUTO, false) == SWHEAT_MODE_STOCK);
  assert(steeringWheelHeatResolveBootModePure(true, SWHEAT_MODE_HIGH, false) == SWHEAT_MODE_STOCK);

  printf("PASS steering_wheel_heat_pure (0x294)\n");
  return 0;
}
