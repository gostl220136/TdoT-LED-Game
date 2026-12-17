// WiFi + UDP link between the two ESPs.
//
// The master opens an access point and runs the game. The slave joins it,
// reports its button presses and draws whatever state the master sends.
#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>

#include "game.h"
#include "protocol.h"

// How well the link between the two boards works, measured over the last
// kLinkStatsWindowMs. Printed as "[link]" on the serial monitor and shown on
// the web page.
struct LinkStats {
  uint16_t packetsPerSec = 0;   // master: messages from the slave; slave: game states
  uint8_t lossPercent = 0;      // slave: game states that never arrived
  uint16_t longestGapMs = 0;    // longest silence between two packets
  uint16_t lateMs = 0;          // slave: average delay beyond the fastest packet
  uint16_t roundTripMs = 0;     // master: average time there and back
  uint16_t roundTripMaxMs = 0;  // master: worst time there and back
  uint16_t sendFailures = 0;    // packets the WiFi driver refused (its buffers were full)
};

constexpr uint32_t kLinkStatsWindowMs = 3000;

class MasterLink {
 public:
  void begin();

  // Reads incoming packets and returns how many new presses the slave made.
  uint8_t poll(uint32_t nowMs);

  bool peerConnected(uint32_t nowMs) const;

  // Sends the game state to the slave, at most every STATE_INTERVAL_MS.
  void sendState(const tennis::View& view, const proto::Rules& rules, uint32_t nowMs);

  const LinkStats& stats() const { return stats_; }

 private:
  void finishStatsWindow(uint32_t nowMs);

  WiFiUDP udp_;
  IPAddress peerIp_;
  uint16_t peerPort_ = 0;
  bool heardPeer_ = false;
  uint32_t lastHeardMs_ = 0;
  uint16_t pressCount_ = 0;
  uint32_t seq_ = 0;
  uint32_t nextSendMs_ = 0;

  LinkStats stats_;
  uint32_t winStartMs_ = 0;
  uint32_t winPackets_ = 0;
  uint32_t winFailures_ = 0;
  uint32_t winMaxGapMs_ = 0;
  uint32_t winRttSum_ = 0;
  uint32_t winRttCount_ = 0;
  uint32_t winRttMax_ = 0;
};

class SlaveLink {
 public:
  void begin();

  // Call when the local button is pressed.
  void notePress(uint32_t nowMs);

  // Keeps WiFi up, sends heartbeats and reads the master's state.
  void poll(uint32_t nowMs);

  // True while state from the master keeps arriving.
  bool hasState(uint32_t nowMs) const;

  // The last state from the master, moved forward to where the ball is on
  // the master right now. A late packet then shifts nothing.
  tennis::View view(uint32_t nowMs) const;

  // The master's game rules (all zero until the first state arrives).
  const proto::Rules& rules() const { return rules_; }

  const LinkStats& stats() const { return stats_; }

 private:
  void sendInput(uint32_t nowMs);
  void receiveState(const proto::StatePacket& pkt, uint32_t nowMs);
  void finishStatsWindow(uint32_t nowMs);
  int32_t clockOffset() const;

  WiFiUDP udp_;
  bool udpStarted_ = false;
  bool wifiWasUp_ = false;
  uint32_t lastWifiUpMs_ = 0;
  uint32_t joinedMs_ = 0;
  uint16_t pressCount_ = 0;
  uint8_t repeatsLeft_ = 0;
  uint32_t lastSentMs_ = 0;
  bool haveState_ = false;
  uint32_t receivedMs_ = 0;
  uint32_t lastSeq_ = 0;
  uint32_t lastMasterMs_ = 0;
  tennis::View last_ = {};
  proto::Rules rules_ = {};

  // Clock sync: the smallest (our receive time - master's send time) seen
  // recently is our clock offset plus the fastest trip through the air.
  // Kept in two 5 s buckets so it follows slow drift and master restarts.
  int32_t offsetNow_ = INT32_MAX;
  int32_t offsetPrev_ = INT32_MAX;
  uint32_t offsetRotatedMs_ = 0;

  LinkStats stats_;
  uint32_t winStartMs_ = 0;
  uint32_t winPackets_ = 0;
  uint32_t winLost_ = 0;
  uint32_t winFailures_ = 0;
  uint32_t winMaxGapMs_ = 0;
  uint32_t winLateSum_ = 0;
};
