#pragma once
// UDP messages between the two boards. Both run the same firmware, so the
// structs are identical on each side.
#include <stdint.h>

constexpr uint8_t PROTO_MAGIC = 0x7E;
constexpr uint8_t PROTO_VERSION = 1;

enum MsgType : uint8_t {
  MSG_FRAME = 1,         // master -> slave, sent every FRAME_INTERVAL_MS
  MSG_SLAVE_STATUS = 2,  // slave -> master, sent every FRAME_INTERVAL_MS
};

// Everything the slave needs to draw its strip.
struct __attribute__((packed)) FrameMsg {
  uint8_t magic;
  uint8_t version;
  uint8_t type;
  uint32_t seq;
  uint8_t phase;      // Phase
  uint8_t ballStrip;
  float ballPos;
  int8_t ballDir;
  uint8_t score[2];
  uint8_t highlightPlayer;
};

// pressCount only ever goes up. The master compares it with the last value
// it saw, so a press is never lost even if some UDP packets are.
struct __attribute__((packed)) SlaveStatusMsg {
  uint8_t magic;
  uint8_t version;
  uint8_t type;
  uint32_t seq;
  uint32_t pressCount;
};
