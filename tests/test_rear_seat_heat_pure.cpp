#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "rear_seat_heat_pure.h"

int main() {
  // Clean idle 0x273 stock frame:
  //   d[5] = 0x25 -> frontLeft=1 (bits2..3), frontRight=2 (bits4..5), rearLeft=0 (bits6..7), low bits=0x01
  //   d[6] = 0x30 -> rearCenter=0 (bits0..1), rearRight=0 (bits2..3), autoFold=1 (bit4), mirrorDip=1 (bit5), remoteClosure=0 (bits6..7)
  const uint8_t idleStock[8] = {0x80, 0x01, 0x00, 0x00, 0x64, 0x25, 0x30, 0x01};
  uint8_t out[8] = {};

  assert(rearSeatHeatStockFrameSafePure(idleStock));

  uint8_t sl = 9, sc = 9, sr = 9;
  rearSeatHeatDecodeStockPure(idleStock, sl, sc, sr);
  assert(sl == 0 && sc == 0 && sr == 0);

  // 1. Patch individual rear seats while preserving ALL other bits (front seats, mirrors, etc.)
  RearSeatHeatTargetsPure t = {RSEAT_MODE_L3, RSEAT_MODE_L1, RSEAT_MODE_L2};
  bool unsafeSkipped = true;
  assert(rearSeatHeatPrepareFollowFramePure(t, idleStock, 8u, out, &unsafeSkipped));
  assert(!unsafeSkipped);
  // d[5]: (0x25 & 0x3F) | (3 << 6) = 0x25 | 0xC0 = 0xE5
  assert(out[5] == 0xE5u);
  // d[6]: (0x30 & 0xF0) | (1 << 0) | (2 << 2) = 0x30 | 0x01 | 0x08 = 0x39
  assert(out[6] == 0x39u);
  // Other 6 bytes untouched
  assert(out[0] == idleStock[0] && out[1] == idleStock[1] && out[2] == idleStock[2] &&
         out[3] == idleStock[3] && out[4] == idleStock[4] && out[7] == idleStock[7]);

  rearSeatHeatDecodeStockPure(out, sl, sc, sr);
  assert(sl == 3 && sc == 1 && sr == 2);

  // 2. Partial override (only center = L3, left & right = STOCK -> keep stock bits)
  uint8_t stockWithLeftL2[8] = {0x80, 0x01, 0x00, 0x00, 0x64, 0xA5, 0x3C, 0x01}; // L=2, C=0, R=3
  RearSeatHeatTargetsPure partial = {RSEAT_MODE_STOCK, RSEAT_MODE_L3, RSEAT_MODE_STOCK};
  assert(rearSeatHeatPrepareFollowFramePure(partial, stockWithLeftL2, 8u, out));
  rearSeatHeatDecodeStockPure(out, sl, sc, sr);
  assert(sl == 2 && sc == 3 && sr == 3);
  assert((out[5] & 0x3Fu) == (stockWithLeftL2[5] & 0x3Fu));
  assert((out[6] & 0xF0u) == (stockWithLeftL2[6] & 0xF0u));

  // 3. No redundant TX when stock already matches targets
  RearSeatHeatTargetsPure matchStock = {RSEAT_MODE_OFF, RSEAT_MODE_OFF, RSEAT_MODE_OFF};
  assert(!rearSeatHeatPrepareFollowFramePure(matchStock, idleStock, 8u, out));
  RearSeatHeatTargetsPure allStock = {RSEAT_MODE_STOCK, RSEAT_MODE_STOCK, RSEAT_MODE_STOCK};
  assert(!rearSeatHeatPrepareFollowFramePure(allStock, idleStock, 8u, out));

  // 4. Momentary-action safety guards (ALL 9 dangerous signals must skip!)
  auto checkUnsafe = [&](int byteIdx, uint8_t orMask) {
    uint8_t bad[8];
    memcpy(bad, idleStock, 8);
    bad[byteIdx] |= orMask;
    assert(!rearSeatHeatStockFrameSafePure(bad));
    bool skipped = false;
    assert(!rearSeatHeatPrepareFollowFramePure(t, bad, 8u, out, &skipped));
    assert(skipped);
  };
  checkUnsafe(0, 0x20u); // UI_frunkRequest
  checkUnsafe(2, 0x02u); // UI_lockRequest = 1 (LOCK)
  checkUnsafe(2, 0x40u); // UI_stop12vSupport
  checkUnsafe(3, 0x01u); // UI_mirrorFoldRequest = 1 (RETRACT)
  checkUnsafe(3, 0x08u); // UI_remoteStartRequest = 1 (START)
  checkUnsafe(3, 0x80u); // UI_powerOff
  checkUnsafe(6, 0x40u); // UI_remoteClosureRequest = 1 (REAR_TRUNK_MOVE)
  checkUnsafe(7, 0x20u); // UI_honkHorn
  checkUnsafe(7, 0x40u); // UI_driveStateRequest

  // SNA values for lock(7), mirrorFold(3), remoteStart(4), remoteClosure(3) are safe/idle!
  uint8_t snaIdle[8];
  memcpy(snaIdle, idleStock, 8);
  snaIdle[2] |= (7u << 1);
  snaIdle[3] |= 3u | (4u << 3);
  snaIdle[6] |= (3u << 6);
  assert(rearSeatHeatStockFrameSafePure(snaIdle));

  // 5. Freshness timeout (3000 ms) + immediate TX behavior
  assert(rearSeatHeatPrepareImmediateFramePure(
      allStock, t, true, 1000u, 4000u, idleStock, out));
  assert(out[5] == 0xE5u && out[6] == 0x39u);
  assert(!rearSeatHeatPrepareImmediateFramePure(
      allStock, t, true, 1000u, 4001u, idleStock, out));
  // Returning from override to all STOCK sends 1 restoration copy when fresh
  assert(rearSeatHeatPrepareImmediateFramePure(
      t, allStock, true, 1000u, 1500u, idleStock, out));
  assert(memcmp(out, idleStock, 8u) == 0);
  // STOCK -> STOCK never transmits
  assert(!rearSeatHeatPrepareImmediateFramePure(
      allStock, allStock, true, 1000u, 1200u, idleStock, out));

  // 6. Zone & mode parsers
  uint8_t z = 99, m = 99;
  assert(rearSeatHeatParseZonePure("left", z) && z == RSEAT_ZONE_LEFT);
  assert(rearSeatHeatParseZonePure("C", z) && z == RSEAT_ZONE_CENTER);
  assert(rearSeatHeatParseZonePure("R", z) && z == RSEAT_ZONE_RIGHT);
  assert(rearSeatHeatParseZonePure("all", z) && z == RSEAT_ZONE_ALL);
  assert(!rearSeatHeatParseZonePure("front", z));

  assert(rearSeatHeatParseModePure("stock", m) && m == RSEAT_MODE_STOCK);
  assert(rearSeatHeatParseModePure("S", m) && m == RSEAT_MODE_STOCK);
  assert(rearSeatHeatParseModePure("0", m) && m == RSEAT_MODE_OFF);
  assert(rearSeatHeatParseModePure("off", m) && m == RSEAT_MODE_OFF);
  assert(rearSeatHeatParseModePure("1", m) && m == RSEAT_MODE_L1);
  assert(rearSeatHeatParseModePure("2", m) && m == RSEAT_MODE_L2);
  assert(rearSeatHeatParseModePure("3", m) && m == RSEAT_MODE_L3);
  assert(!rearSeatHeatParseModePure("4", m));

  printf("PASS rear_seat_heat_pure (0x273)\n");
  return 0;
}
