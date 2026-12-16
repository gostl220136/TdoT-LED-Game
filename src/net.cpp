#include "net.h"

#include <WiFi.h>
#include <WiFiUdp.h>

#include "config.h"

namespace {
WiFiUDP udp;

bool validHeader(const uint8_t* buf, int len, int expectedLen, uint8_t type) {
  return len == expectedLen && buf[0] == PROTO_MAGIC && buf[1] == PROTO_VERSION && buf[2] == type;
}
}  // namespace

// ------------------------------------------------------------------ master
namespace master_net {
namespace {
IPAddress slaveIp;
uint16_t slavePort = 0;
uint32_t lastHeardMs = 0;
bool heardAny = false;
bool haveCount = false;
uint32_t lastPressCount = 0;
uint32_t pendingPresses = 0;
}  // namespace

void begin() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(WIFI_SSID, WIFI_PASSWORD);
  WiFi.setSleep(false);  // lower latency
  udp.begin(UDP_PORT);
  Serial.printf("[master] access point '%s' at %s\n", WIFI_SSID, WiFi.softAPIP().toString().c_str());
}

void poll() {
  int size;
  while ((size = udp.parsePacket()) > 0) {
    uint8_t buf[64];
    const int len = udp.read(buf, sizeof(buf));
    if (!validHeader(buf, len, sizeof(SlaveStatusMsg), MSG_SLAVE_STATUS)) continue;
    SlaveStatusMsg msg;
    memcpy(&msg, buf, sizeof(msg));

    if (!heardAny || !linkUp()) Serial.println("[master] slave connected");
    slaveIp = udp.remoteIP();
    slavePort = udp.remotePort();
    lastHeardMs = millis();
    heardAny = true;

    if (!haveCount || msg.pressCount < lastPressCount) {
      // First message, or the slave restarted: just sync the counter.
      haveCount = true;
    } else {
      pendingPresses += msg.pressCount - lastPressCount;
    }
    lastPressCount = msg.pressCount;
  }
}

bool linkUp() { return heardAny && millis() - lastHeardMs < LINK_TIMEOUT_MS; }

uint32_t takeSlavePresses() {
  const uint32_t n = pendingPresses;
  pendingPresses = 0;
  return n;
}

void sendFrame(const FrameMsg& msg) {
  if (!heardAny) return;
  udp.beginPacket(slaveIp, slavePort);
  udp.write(reinterpret_cast<const uint8_t*>(&msg), sizeof(msg));
  udp.endPacket();
}
}  // namespace master_net

// ------------------------------------------------------------------- slave
namespace slave_net {
namespace {
const IPAddress masterIp(MASTER_IP);
FrameMsg lastFrame{};
uint32_t lastHeardMs = 0;
bool heardAny = false;
uint32_t pressCount = 0;
uint32_t seq = 0;
uint32_t lastSentMs = 0;
bool wasConnected = false;
}  // namespace

void begin() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  udp.begin(UDP_PORT);
  Serial.printf("[slave] joining '%s'\n", WIFI_SSID);
}

void poll() {
  const bool connected = WiFi.status() == WL_CONNECTED;
  if (connected != wasConnected) {
    wasConnected = connected;
    Serial.println(connected ? "[slave] Wi-Fi connected" : "[slave] Wi-Fi lost, reconnecting");
  }

  int size;
  while ((size = udp.parsePacket()) > 0) {
    uint8_t buf[64];
    const int len = udp.read(buf, sizeof(buf));
    if (!validHeader(buf, len, sizeof(FrameMsg), MSG_FRAME)) continue;
    FrameMsg msg;
    memcpy(&msg, buf, sizeof(msg));
    // Ignore frames that arrive out of order.
    if (heardAny && static_cast<int32_t>(msg.seq - lastFrame.seq) <= 0) continue;
    lastFrame = msg;
    lastHeardMs = millis();
    heardAny = true;
  }
}

bool linkUp() { return heardAny && millis() - lastHeardMs < LINK_TIMEOUT_MS; }

void countPress() { pressCount++; }

void sendStatusIfDue() {
  const uint32_t now = millis();
  if (now - lastSentMs < FRAME_INTERVAL_MS) return;
  lastSentMs = now;
  if (WiFi.status() != WL_CONNECTED) return;
  SlaveStatusMsg msg{PROTO_MAGIC, PROTO_VERSION, MSG_SLAVE_STATUS, ++seq, pressCount};
  udp.beginPacket(masterIp, UDP_PORT);
  udp.write(reinterpret_cast<const uint8_t*>(&msg), sizeof(msg));
  udp.endPacket();
}

RenderState state() {
  RenderState rs;
  rs.linkUp = linkUp();
  rs.phase = static_cast<Phase>(lastFrame.phase);
  rs.ballStrip = lastFrame.ballStrip;
  rs.ballPos = lastFrame.ballPos;
  rs.ballDir = lastFrame.ballDir;
  rs.highlightPlayer = lastFrame.highlightPlayer;
  return rs;
}
}  // namespace slave_net
