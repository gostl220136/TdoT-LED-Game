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
constexpr uint32_t kMaxExtrapolateMs = 100;   // how far the slave guesses ahead

// Reads one datagram of exactly sizeof(T) bytes, or discards it.
template <typename T>
bool readPacket(WiFiUDP& udp, int size, T& out) {
  if (size != int(sizeof(T))) {
    udp.flush();
    return false;
  }
  return udp.read(reinterpret_cast<uint8_t*>(&out), sizeof(T)) == int(sizeof(T));
}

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
  return presses;
}

void MasterLink::sendState(const tennis::View& view, const proto::Rules& rules, uint32_t nowMs) {
  if (!peerConnected(nowMs) || nowMs - lastSentMs_ < STATE_INTERVAL_MS) return;
  lastSentMs_ = nowMs;

  proto::StatePacket pkt;
  pkt.header = proto::makeHeader(proto::Type::State);
  pkt.seq = ++seq_;
  pkt.view = view;
  pkt.rules = rules;
  udp_.beginPacket(peerIp_, peerPort_);
  udp_.write(reinterpret_cast<const uint8_t*>(&pkt), sizeof(pkt));
  udp_.endPacket();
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

  // The master is the access point, so it is our gateway.
  IPAddress master = WiFi.gatewayIP();
  if (master == IPAddress(0, 0, 0, 0)) master = IPAddress(MASTER_IP_BYTES);
  udp_.beginPacket(master, UDP_PORT);
  udp_.write(reinterpret_cast<const uint8_t*>(&pkt), sizeof(pkt));
  udp_.endPacket();
}

void SlaveLink::notePress(uint32_t nowMs) {
  pressCount_++;
  if (!udpStarted_ || WiFi.status() != WL_CONNECTED) return;
  sendInput(nowMs);
  repeatsLeft_ = 2;  // two more copies in case one gets lost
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
    if (!readPacket(udp_, size, pkt) || !proto::validHeader(pkt.header, proto::Type::State)) {
      continue;
    }
    last_ = pkt.view;
    rules_ = pkt.rules;
    receivedMs_ = nowMs;
    if (!haveState_) Serial.println("[net] receiving game state");
    haveState_ = true;
  }
}

bool SlaveLink::hasState(uint32_t nowMs) const {
  return haveState_ && nowMs - receivedMs_ < STATE_TIMEOUT_MS;
}

tennis::View SlaveLink::view(uint32_t nowMs) const {
  tennis::View v = last_;
  const uint32_t age = nowMs - receivedMs_;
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
