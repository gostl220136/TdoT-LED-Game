#include "web.h"

#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>

#include "config.h"
#include "web_page.h"

namespace {

WebServer server(80);
portMUX_TYPE snapshotLock = portMUX_INITIALIZER_UNLOCKED;
WebSnapshot latest = {};
const char* restartReason = "";

WebSnapshot readSnapshot() {
  WebSnapshot s;
  portENTER_CRITICAL(&snapshotLock);
  s = latest;
  portEXIT_CRITICAL(&snapshotLock);
  return s;
}

void handlePage() { server.send_P(200, "text/html", kWebPage); }

// Everything the page shows. The page itself turns it into "you" and
// "your opponent" using "me".
void handleState() {
  const WebSnapshot s = readSnapshot();
  const tennis::View& v = s.view;
  const proto::Rules& r = s.rules;

  char wifiInfo[48];
  if (IS_MASTER) {
    snprintf(wifiInfo, sizeof(wifiInfo), "\"clients\":%d,\"rssi\":null",
             int(WiFi.softAPgetStationNum()));
  } else {
    snprintf(wifiInfo, sizeof(wifiInfo), "\"clients\":null,\"rssi\":%d",
             WiFi.status() == WL_CONNECTED ? int(WiFi.RSSI()) : 0);
  }
  const LinkStats& n = s.link;
  char netInfo[160];
  snprintf(netInfo, sizeof(netInfo),
           "\"net\":{\"rate\":%u,\"loss\":%u,\"gap\":%u,\"late\":%u,\"rtt\":%u,"
           "\"rttMax\":%u,\"fails\":%u}",
           n.packetsPerSec, n.lossPercent, n.longestGapMs, n.lateMs, n.roundTripMs,
           n.roundTripMaxMs, n.sendFailures);
  const IPAddress other = IS_MASTER ? IPAddress(SLAVE_IP_BYTES) : IPAddress(MASTER_IP_BYTES);
  const IPAddress mine = IS_MASTER ? WiFi.softAPIP() : WiFi.localIP();

  char json[1300];
  snprintf(json, sizeof(json),
           "{\"me\":%d,\"role\":\"%s\",\"solo\":%s,\"game\":%s,\"link\":%s,"
           "\"phase\":%u,\"phaseAge\":%lu,\"score\":[%u,%u],\"server\":%u,"
           "\"lastScorer\":%u,\"winner\":%u,\"dir\":%d,\"strip\":%u,"
           "\"event\":%u,\"eventPlayer\":%u,\"eventAge\":%lu,\"lockedOut\":%u,"
           "\"rules\":{\"pointsToWin\":%u,\"hitZone\":%u,\"smashZone\":%u,\"switchChance\":%u,"
           "\"serveMs\":%u,\"fastestMs\":%u,\"lockoutMs\":%u,\"speedUp\":%.3f,\"smashBoost\":%.3f},"
           "\"board\":{\"leds\":%d,\"ledPin\":%d,\"buttonPin\":%d,\"brightness\":%d,"
           "\"maxMilliamps\":%d,\"ssid\":\"%s\",\"ip\":\"%s\",\"otherIp\":\"%s\",%s,"
           "\"uptime\":%lu,\"restart\":\"%s\"},%s}",
           LOCAL_PLAYER, IS_MASTER ? "master" : "slave", SOLO_MODE ? "true" : "false",
           s.haveGame ? "true" : "false", s.linkUp ? "true" : "false", v.phase,
           (unsigned long)v.phaseAgeMs, v.score[0], v.score[1], v.server, v.lastScorer, v.winner,
           v.ballDir, v.ballStrip, v.event, v.eventPlayer, (unsigned long)v.eventAgeMs,
           v.lockedOutMask, r.pointsToWin, r.hitZoneLeds, r.smashZoneLeds, r.switchChancePercent,
           r.serveCrossMs, r.fastestCrossMs, r.whiffLockoutMs, r.speedUpPermille / 1000.0,
           r.smashBoostPermille / 1000.0, NUM_LEDS, LED_PIN, BUTTON_PIN, LED_BRIGHTNESS,
           LED_MAX_MILLIAMPS, WIFI_SSID, mine.toString().c_str(), other.toString().c_str(),
           wifiInfo, (unsigned long)(millis() / 1000), restartReason, netInfo);

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

void webTask(void*) {
  server.on("/", HTTP_GET, handlePage);
  server.on("/api/state", HTTP_GET, handleState);
  server.onNotFound([] {
    server.sendHeader("Location", "/");
    server.send(302, "text/plain", "");
  });
  server.begin();
  for (;;) {
    server.handleClient();
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

}  // namespace

void webBegin(const char* reason) {
  restartReason = reason;
  // Core 0, next to the WiFi driver; the game loop runs on core 1.
  xTaskCreatePinnedToCore(webTask, "web", 8192, nullptr, 1, nullptr, 0);
  Serial.printf("[web] page at http://%s/\n",
                (IS_MASTER ? IPAddress(MASTER_IP_BYTES) : IPAddress(SLAVE_IP_BYTES)).toString().c_str());
}

void webPublish(const WebSnapshot& snapshot) {
  portENTER_CRITICAL(&snapshotLock);
  latest = snapshot;
  portEXIT_CRITICAL(&snapshotLock);
}
