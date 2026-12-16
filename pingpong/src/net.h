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

class MasterLink {
 public:
  void begin();

  // Reads incoming packets and returns how many new presses the slave made.
  uint8_t poll(uint32_t nowMs);

  bool peerConnected(uint32_t nowMs) const;

  // Sends the game state to the slave, at most every STATE_INTERVAL_MS.
  void sendState(const tennis::View& view, const proto::Rules& rules, uint32_t nowMs);

 private:
  WiFiUDP udp_;
  IPAddress peerIp_;
  uint16_t peerPort_ = 0;
  bool heardPeer_ = false;
  uint32_t lastHeardMs_ = 0;
  uint16_t pressCount_ = 0;
  uint32_t seq_ = 0;
  uint32_t lastSentMs_ = 0;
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

  // The last state from the master, moved forward to nowMs so the ball
  // keeps gliding smoothly between packets.
  tennis::View view(uint32_t nowMs) const;

  // The master's game rules (all zero until the first state arrives).
  const proto::Rules& rules() const { return rules_; }

 private:
  void sendInput(uint32_t nowMs);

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
  tennis::View last_ = {};
  proto::Rules rules_ = {};
};
