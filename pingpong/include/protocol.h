// UDP messages between master and slave.
//
//   slave  -> master  Input: sent every HEARTBEAT_INTERVAL_MS and three times
//                     right after a button press. pressCount only ever grows,
//                     so a lost packet loses no press and a repeated one adds none.
//                     It echoes the newest state's timestamp for round-trip timing.
//   master -> slave   State: the full game View and the master's game rules,
//                     every STATE_INTERVAL_MS.
#pragma once

#include <stdint.h>

#include "game.h"

namespace proto {

constexpr uint16_t kMagic = 0x5454;  // "TT"
constexpr uint8_t kVersion = 3;  // 3: timestamps for clock sync and link stats

enum class Type : uint8_t { State = 1, Input = 2 };

#pragma pack(push, 1)
struct Header {
  uint16_t magic;
  uint8_t version;
  uint8_t type;
};

// The master's gameplay settings, so the slave's web page shows the rules
// actually in use.
struct Rules {
  uint8_t pointsToWin;
  uint8_t hitZoneLeds;
  uint8_t smashZoneLeds;
  uint8_t switchChancePercent;
  uint16_t serveCrossMs;
  uint16_t fastestCrossMs;
  uint16_t whiffLockoutMs;
  uint16_t speedUpPermille;     // 1080 = x1.08 per hit
  uint16_t smashBoostPermille;  // 1250 = x1.25 for a smash
};

struct StatePacket {
  Header header;
  uint32_t seq;
  uint32_t masterMs;  // master's millis() when sent: the slave syncs its clock to it
  tennis::View view;
  Rules rules;
};

struct InputPacket {
  Header header;
  uint8_t player;       // which player the slave's button belongs to
  uint8_t reserved;
  uint16_t pressCount;  // total presses since the slave booted
  uint32_t echoMasterMs;  // masterMs of the newest state the slave has
  uint16_t echoHoldMs;    // how long the slave has had it (0xFFFF: no state yet)
  uint16_t reserved2;     // -> the master measures the round trip
};
#pragma pack(pop)

inline Rules rulesFrom(const tennis::Settings& s) {
  Rules r;
  r.pointsToWin = s.pointsToWin;
  r.hitZoneLeds = s.hitZoneLeds;
  r.smashZoneLeds = s.smashZoneLeds;
  r.switchChancePercent = s.switchChancePercent;
  r.serveCrossMs = s.serveCrossMs;
  r.fastestCrossMs = s.fastestCrossMs;
  r.whiffLockoutMs = s.whiffLockoutMs;
  r.speedUpPermille = uint16_t(s.speedUpPerHit * 1000.0f + 0.5f);
  r.smashBoostPermille = uint16_t(s.smashBoost * 1000.0f + 0.5f);
  return r;
}

inline Header makeHeader(Type type) { return Header{kMagic, kVersion, uint8_t(type)}; }

inline bool validHeader(const Header& h, Type type) {
  return h.magic == kMagic && h.version == kVersion && h.type == uint8_t(type);
}

}  // namespace proto
