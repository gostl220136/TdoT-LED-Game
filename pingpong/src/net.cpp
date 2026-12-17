#include "net.h"

#include "config.h"
#include "protocol.h"

namespace {

constexpr uint32_t kPressRepeatGapMs = 5;     // spacing of the repeated press packets
constexpr uint32_t kRejoinAfterMs = 5000;     // restart WiFi after this long offline
// When the master restarts, the slave's WiFi can keep reporting "connected"
// to an access point that no longer knows it. Silence from the master for
// this long while "connected" means exactly that, so join again.
constexpr uint32_t kSilentRejoinMs = 3000;
constexpr uint32_t kMaxExtrapolateMs = 150;   // how far the slave moves the ball on its own
constexpr uint32_t kSendBackoffMs = 50;       // pause after the WiFi driver refused a packet
constexpr uint32_t kOffsetBucketMs = 5000;    // clock-sync bucket length
constexpr uint16_t kNoEcho = 0xFFFF;

// Reads one datagram of exactly sizeof(T) bytes, or discards it.
template <typename T>
bool readPacket(WiFiUDP& udp, int size, T& out) {
  if (size != int(sizeof(T))) {
    udp.flush();
    return false;
  }
  return udp.read(reinterpret_cast<uint8_t*>(&out), sizeof(T)) == int(sizeof(T));
}

uint16_t clamp16(uint32_t v) { return v > 0xFFFF ? 0xFFFF : uint16_t(v); }

}  // namespace

// ------------------------------------------------------------------ master --

void MasterLink::begin() {
  WiFi.mode(WIFI_AP);
  WiFi.setSleep(false);
  const bool ok = WiFi.softAP(WIFI_SSID, WIFI_PASSWORD, WIFI_CHANNEL, 0, WIFI_MAX_CLIENTS);
  // Hand out phone addresses from .10 up, so the slave's fixed .2 stays free.
  const IPAddress ip(MASTER_IP_BYTES);
  WiFi.softAPConfig(ip, ip, IPAddress(255, 255, 255, 0), IPAddress(DHCP_FIRST_IP_BYTES));
  Serial.printf("[net] access point \"%s\" %s, master IP %s, UDP port %d\n", WIFI_SSID,
                ok ? "started" : "FAILED", WiFi.softAPIP().toString().c_str(), UDP_PORT);
  udp_.begin(UDP_PORT);
}

bool MasterLink::peerConnected(uint32_t nowMs) const {
  return heardPeer_ && nowMs - lastHeardMs_ < PEER_TIMEOUT_MS;
}

uint8_t MasterLink::poll(uint32_t nowMs) {
  const bool wasConnected = peerConnected(nowMs);
  bool connected = wasConnected;
  uint8_t presses = 0;
  int size;
  while ((size = udp_.parsePacket()) > 0) {
    proto::InputPacket pkt;
    if (!readPacket(udp_, size, pkt) || !proto::validHeader(pkt.header, proto::Type::Input)) {
      continue;
    }
    // Link statistics.
    if (connected && nowMs - lastHeardMs_ > winMaxGapMs_) winMaxGapMs_ = nowMs - lastHeardMs_;
    winPackets_++;
    if (pkt.echoHoldMs != kNoEcho) {
      // Our state went out at echoMasterMs, the slave held it echoHoldMs.
      const uint32_t rtt = nowMs - pkt.echoMasterMs - pkt.echoHoldMs;
      if (rtt < 5000) {
        winRttSum_ += rtt;
        winRttCount_++;
        if (rtt > winRttMax_) winRttMax_ = rtt;
      }
    }

    peerIp_ = udp_.remoteIP();
    peerPort_ = udp_.remotePort();
    lastHeardMs_ = nowMs;

    if (!connected) {
      // (Re)connected: take its counter as the baseline.
      connected = heardPeer_ = true;
      pressCount_ = pkt.pressCount;
      Serial.printf("[net] slave connected (%s)\n", peerIp_.toString().c_str());
      continue;
    }
    const int16_t fresh = int16_t(pkt.pressCount - pressCount_);
    if (fresh > 0 && fresh <= 3) presses += uint8_t(fresh);  // more means we lost sync
    pressCount_ = pkt.pressCount;
  }
  if (wasConnected && !peerConnected(nowMs)) Serial.println("[net] slave lost");
  if (nowMs - winStartMs_ >= kLinkStatsWindowMs) finishStatsWindow(nowMs);
  return presses;
}

void MasterLink::finishStatsWindow(uint32_t nowMs) {
  const uint32_t elapsed = nowMs - winStartMs_;
  uint32_t gap = winMaxGapMs_;
  if (heardPeer_ && nowMs - lastHeardMs_ > gap) gap = nowMs - lastHeardMs_;

  stats_.packetsPerSec = clamp16(winPackets_ * 1000 / elapsed);
  stats_.longestGapMs = clamp16(gap);
  stats_.roundTripMs = clamp16(winRttCount_ ? winRttSum_ / winRttCount_ : 0);
  stats_.roundTripMaxMs = clamp16(winRttMax_);
  stats_.sendFailures = clamp16(winFailures_);

  if (heardPeer_) {
    Serial.printf("[link] from slave %u/s, longest gap %u ms, round trip %u ms (max %u), "
                  "send failures %u\n",
                  stats_.packetsPerSec, stats_.longestGapMs, stats_.roundTripMs,
                  stats_.roundTripMaxMs, stats_.sendFailures);
  }
  winStartMs_ = nowMs;
  winPackets_ = winFailures_ = winMaxGapMs_ = winRttSum_ = winRttCount_ = winRttMax_ = 0;
}

void MasterLink::sendState(const tennis::View& view, const proto::Rules& rules, uint32_t nowMs) {
  if (!peerConnected(nowMs) || int32_t(nowMs - nextSendMs_) < 0) return;
  nextSendMs_ = nowMs + STATE_INTERVAL_MS;

  proto::StatePacket pkt;
  pkt.header = proto::makeHeader(proto::Type::State);
  pkt.seq = ++seq_;
  pkt.masterMs = nowMs;
  pkt.view = view;
  pkt.rules = rules;
  udp_.beginPacket(peerIp_, peerPort_);
  udp_.write(reinterpret_cast<const uint8_t*>(&pkt), sizeof(pkt));
  if (!udp_.endPacket()) {
    // The driver's buffers are full because earlier packets still wait for
    // the air. Piling on more only makes it worse; give it a moment.
    winFailures_++;
    nextSendMs_ = nowMs + kSendBackoffMs;
  }
}

// ------------------------------------------------------------------- slave --

void SlaveLink::begin() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // power saving adds up to ~100 ms of lag
  // A fixed address, so Player 2's web page is always at http://192.168.4.2
  const IPAddress master(MASTER_IP_BYTES);
  WiFi.config(IPAddress(SLAVE_IP_BYTES), master, IPAddress(255, 255, 255, 0), master);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.printf("[net] joining \"%s\"...\n", WIFI_SSID);
}

void SlaveLink::sendInput(uint32_t nowMs) {
  lastSentMs_ = nowMs;
  proto::InputPacket pkt;
  pkt.header = proto::makeHeader(proto::Type::Input);
  pkt.player = SLAVE_PLAYER;
  pkt.reserved = 0;
  pkt.pressCount = pressCount_;
  // Echo the newest state's timestamp so the master can time the round trip.
  pkt.echoMasterMs = lastMasterMs_;
  const uint32_t held = nowMs - receivedMs_;
  pkt.echoHoldMs = haveState_ ? uint16_t(held < kNoEcho ? held : kNoEcho - 1) : kNoEcho;
  pkt.reserved2 = 0;

  // The master is the access point, so it is our gateway.
  IPAddress master = WiFi.gatewayIP();
  if (master == IPAddress(0, 0, 0, 0)) master = IPAddress(MASTER_IP_BYTES);
  udp_.beginPacket(master, UDP_PORT);
  udp_.write(reinterpret_cast<const uint8_t*>(&pkt), sizeof(pkt));
  if (!udp_.endPacket()) winFailures_++;
}

void SlaveLink::notePress(uint32_t nowMs) {
  pressCount_++;
  if (!udpStarted_ || WiFi.status() != WL_CONNECTED) return;
  sendInput(nowMs);
  repeatsLeft_ = 2;  // two more copies in case one gets lost
}

int32_t SlaveLink::clockOffset() const {
  return offsetNow_ < offsetPrev_ ? offsetNow_ : offsetPrev_;
}

void SlaveLink::receiveState(const proto::StatePacket& pkt, uint32_t nowMs) {
  // The master's clock jumping back by more than a second means it restarted.
  const bool masterRestarted = haveState_ && int32_t(lastMasterMs_ - pkt.masterMs) > 1000;
  // After a long silence, take whatever comes as the new start.
  const bool resync = !haveState_ || masterRestarted || nowMs - receivedMs_ > STATE_TIMEOUT_MS;
  if (masterRestarted) offsetNow_ = offsetPrev_ = INT32_MAX;
  if (!resync && pkt.seq <= lastSeq_) return;  // older than what we have (out of order)

  if (!resync) {
    if (nowMs - receivedMs_ > winMaxGapMs_) winMaxGapMs_ = nowMs - receivedMs_;
    const uint32_t missing = pkt.seq - lastSeq_ - 1;
    winLost_ += missing < 1000 ? missing : 1000;
  }
  winPackets_++;

  const int32_t offset = int32_t(nowMs - pkt.masterMs);
  if (offset < offsetNow_) offsetNow_ = offset;
  winLateSum_ += uint32_t(offset - clockOffset());

  lastSeq_ = pkt.seq;
  lastMasterMs_ = pkt.masterMs;
  last_ = pkt.view;
  rules_ = pkt.rules;
  receivedMs_ = nowMs;
  if (!haveState_) Serial.println("[net] receiving game state");
  haveState_ = true;
}

void SlaveLink::poll(uint32_t nowMs) {
  const bool wifiUp = WiFi.status() == WL_CONNECTED;
  if (wifiUp) {
    lastWifiUpMs_ = nowMs;
    if (!wifiWasUp_) {
      joinedMs_ = nowMs;
      Serial.printf("[net] joined, IP %s, master %s\n", WiFi.localIP().toString().c_str(),
                    WiFi.gatewayIP().toString().c_str());
    }
    const bool heardSinceJoin = haveState_ && int32_t(receivedMs_ - joinedMs_) >= 0;
    const uint32_t lastHeardMs = heardSinceJoin ? receivedMs_ : joinedMs_;
    if (nowMs - lastHeardMs > kSilentRejoinMs) {
      Serial.println("[net] master silent, joining again...");
      WiFi.disconnect();
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
      wifiWasUp_ = false;
      return;
    }
    if (!udpStarted_) {
      udp_.begin(UDP_PORT);
      udpStarted_ = true;
    }
  } else {
    if (wifiWasUp_) Serial.println("[net] WiFi lost");
    if (nowMs - lastWifiUpMs_ > kRejoinAfterMs) {
      Serial.println("[net] still no master, retrying...");
      WiFi.disconnect();
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
      lastWifiUpMs_ = nowMs;
    }
  }
  wifiWasUp_ = wifiUp;
  if (!udpStarted_) return;

  if (wifiUp) {
    if (repeatsLeft_ > 0 && nowMs - lastSentMs_ >= kPressRepeatGapMs) {
      sendInput(nowMs);
      repeatsLeft_--;
    } else if (nowMs - lastSentMs_ >= HEARTBEAT_INTERVAL_MS) {
      sendInput(nowMs);
    }
  }

  int size;
  while ((size = udp_.parsePacket()) > 0) {
    proto::StatePacket pkt;
    if (readPacket(udp_, size, pkt) && proto::validHeader(pkt.header, proto::Type::State)) {
      receiveState(pkt, nowMs);
    }
  }

  if (nowMs - offsetRotatedMs_ >= kOffsetBucketMs) {
    offsetPrev_ = offsetNow_;
    offsetNow_ = INT32_MAX;
    offsetRotatedMs_ = nowMs;
  }
  if (nowMs - winStartMs_ >= kLinkStatsWindowMs) finishStatsWindow(nowMs);
}

void SlaveLink::finishStatsWindow(uint32_t nowMs) {
  const uint32_t elapsed = nowMs - winStartMs_;
  uint32_t gap = winMaxGapMs_;
  if (haveState_ && nowMs - receivedMs_ > gap) gap = nowMs - receivedMs_;
  const uint32_t total = winPackets_ + winLost_;

  stats_.packetsPerSec = clamp16(winPackets_ * 1000 / elapsed);
  stats_.lossPercent = uint8_t(total ? winLost_ * 100 / total : 0);
  stats_.longestGapMs = clamp16(gap);
  stats_.lateMs = clamp16(winPackets_ ? winLateSum_ / winPackets_ : 0);
  stats_.sendFailures = clamp16(winFailures_);

  if (haveState_ && WiFi.status() == WL_CONNECTED) {
    Serial.printf("[link] from master %u/s, %u %% lost, longest gap %u ms, late by %u ms, "
                  "signal %d dBm, send failures %u\n",
                  stats_.packetsPerSec, stats_.lossPercent, stats_.longestGapMs, stats_.lateMs,
                  int(WiFi.RSSI()), stats_.sendFailures);
  }
  winStartMs_ = nowMs;
  winPackets_ = winLost_ = winFailures_ = winMaxGapMs_ = winLateSum_ = 0;
}

bool SlaveLink::hasState(uint32_t nowMs) const {
  return haveState_ && nowMs - receivedMs_ < STATE_TIMEOUT_MS;
}

tennis::View SlaveLink::view(uint32_t nowMs) const {
  tennis::View v = last_;
  // How long ago the master sent this state, by the master's clock. Without a
  // clock offset yet, count from when it arrived.
  uint32_t age = nowMs - receivedMs_;
  const int32_t offset = clockOffset();
  if (offset != INT32_MAX) {
    const int32_t sinceSent = int32_t(nowMs - lastMasterMs_) - offset;
    if (sinceSent > int32_t(age)) age = uint32_t(sinceSent);
  }
  v.phaseAgeMs += age;
  if (v.eventAgeMs != 0xFFFFFFFFu) v.eventAgeMs += age;

  if (v.phase == uint8_t(tennis::Phase::Rally)) {
    const uint32_t ahead = age < kMaxExtrapolateMs ? age : kMaxExtrapolateMs;
    float pos = v.ballPos + v.ballDir * v.ballSpeed * (ahead / 1000.0f);
    const float lo = -0.5f, hi = float(v.numLeds) - 0.5f;
    v.ballPos = pos < lo ? lo : (pos > hi ? hi : pos);
  }
  return v;
}
