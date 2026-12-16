#include <Arduino.h>
#include <Wire.h>
#include <math.h>

// ESP8266 I2C-Pins: SDA = GPIO 4 (D2), SCL = GPIO 5 (D1)
constexpr uint8_t SDA_PIN = 4;
constexpr uint8_t SCL_PIN = 5;

// MPU6050 Register
constexpr uint8_t REG_SMPLRT_DIV   = 0x19;
constexpr uint8_t REG_CONFIG       = 0x1A;
constexpr uint8_t REG_GYRO_CONFIG  = 0x1B;
constexpr uint8_t REG_ACCEL_CONFIG = 0x1C;
constexpr uint8_t REG_GYRO_XOUT_H  = 0x43;
constexpr uint8_t REG_PWR_MGMT_1   = 0x6B;

// ±2000 deg/s -> 16.4 LSB pro deg/s
constexpr float GYRO_SCALE = 16.4f;

// Aufnahme-Parameter (100 Hz)
constexpr uint32_t SAMPLE_MS    = 10;
constexpr int PRE_SAMPLES       = 25;   // 250 ms vor dem Trigger (erfasst Ausholen)
constexpr int POST_SAMPLES      = 65;   // 650 ms nach dem Trigger
constexpr int TOTAL_SAMPLES     = PRE_SAMPLES + POST_SAMPLES;
constexpr float TRIGGER_DPS     = 120.0f; // Startschwelle für die Aufnahme
constexpr int MAX_SWINGS        = 20;

struct SwingRecord {
  float mainVal[3];     // Vorzeichenbehafteter Haupt-Peak der 3 Achsen [deg/s]
  float prePosPeak[3];  // Stärkstes positives Ausholen vor dem Peak [>= 0]
  float preNegPeak[3];  // Stärkstes negatives Ausholen vor dem Peak (Betrag >= 0)
  bool clipped;
};

uint8_t mpuAddr = 0;
float gyroBias[3] = {0.0f, 0.0f, 0.0f};
float idleMax[3]  = {30.0f, 30.0f, 30.0f};

SwingRecord rightSwings[MAX_SWINGS];
SwingRecord leftSwings[MAX_SWINGS];
int rightCount = 0;
int leftCount  = 0;

// Puffer global (schont den ESP8266-Stack)
float ringBuf[PRE_SAMPLES][3];
float recBuf[TOTAL_SAMPLES][3];

// Ergebnis der Auswertung (wird auch für Live-Test genutzt)
bool hasCalibration = false;
int bestAxis = 2;              // 0=GX, 1=GY, 2=GZ
bool rightIsPositive = true;
float threshPos = 250.0f;
float threshNeg = -250.0f;
constexpr int MIN_HOLD_SAMPLES = 2;     // 20 ms über Schwelle -> filtert Störspitzen
constexpr uint32_t COOLDOWN_MS = 400;   // Sperrzeit gegen Rückschwung

bool liveMode = false;
int liveHoldPos = 0;
int liveHoldNeg = 0;
uint32_t liveCooldownUntil = 0;
uint32_t lastLiveSampleMs = 0;

const char* axisName(int a) {
  if (a == 0) return "GX";
  if (a == 1) return "GY";
  return "GZ";
}

int16_t readInt16() {
  uint8_t hi = Wire.read();
  uint8_t lo = Wire.read();
  return static_cast<int16_t>((hi << 8) | lo);
}

bool writeReg(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(mpuAddr);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

bool initMpu() {
  const uint8_t addrs[2] = {0x68, 0x69};
  mpuAddr = 0;
  for (uint8_t a : addrs) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      mpuAddr = a;
      break;
    }
  }
  if (mpuAddr == 0) return false;

  if (!writeReg(REG_PWR_MGMT_1, 0x01)) return false;   // Aufwecken + X-Gyro PLL
  delay(50);
  if (!writeReg(REG_CONFIG, 0x03)) return false;       // DLPF ~44 Hz (filtert Ball-Vibration)
  if (!writeReg(REG_SMPLRT_DIV, 0x09)) return false;   // 100 Hz intern
  if (!writeReg(REG_GYRO_CONFIG, 0x18)) return false;  // ±2000 deg/s
  if (!writeReg(REG_ACCEL_CONFIG, 0x18)) return false; // ±16 g
  return true;
}

bool readGyro(float out[3], bool* clipped = nullptr) {
  Wire.beginTransmission(mpuAddr);
  Wire.write(REG_GYRO_XOUT_H);
  if (Wire.endTransmission(false) != 0) return false;

  if (Wire.requestFrom(mpuAddr, static_cast<uint8_t>(6), static_cast<uint8_t>(true)) != 6) {
    return false;
  }

  int16_t rx = readInt16();
  int16_t ry = readInt16();
  int16_t rz = readInt16();

  if (clipped != nullptr) {
    *clipped = (abs(rx) >= 32700 || abs(ry) >= 32700 || abs(rz) >= 32700);
  }

  out[0] = (rx / GYRO_SCALE) - gyroBias[0];
  out[1] = (ry / GYRO_SCALE) - gyroBias[1];
  out[2] = (rz / GYRO_SCALE) - gyroBias[2];
  return true;
}

void flushSerial() {
  while (Serial.available()) {
    Serial.read();
  }
}

void printMenu() {
  Serial.println("\n================ TISCHTENNIS RECORDER ================");
  Serial.printf("Gespeichert: %d RECHTS | %d LINKS\n", rightCount, leftCount);
  Serial.println("Befehl senden:");
  Serial.println("  [c] Kalibrieren (Ruhe + normale Bereitstellung)");
  Serial.println("  [r] 1 Schlag nach RECHTS aufnehmen (5-10x empfohlen)");
  Serial.println("  [l] 1 Schlag nach LINKS  aufnehmen (5-10x empfohlen)");
  Serial.println("  [a] Auswerten -> beste Achse & perfekte Schwellen");
  Serial.println("  [t] Live-Test starten / stoppen");
  Serial.println("  [x] Alle Aufnahmen loeschen");
  Serial.println("  [h] Menue anzeigen");
  Serial.println("======================================================");
}

void calibrateSensor(bool withIdlePhase) {
  Serial.println("\n[Kalibrierung] Schlaeger 1,5 Sek. GANZ RUHIG halten...");
  delay(400);

  double sum[3] = {0.0, 0.0, 0.0};
  int count = 0;
  float g[3];

  // Temporär Bias auf 0, um Roh-Offset zu messen
  gyroBias[0] = gyroBias[1] = gyroBias[2] = 0.0f;

  uint32_t startMs = millis();
  while (millis() - startMs < 1500) {
    if (readGyro(g)) {
      sum[0] += g[0];
      sum[1] += g[1];
      sum[2] += g[2];
      count++;
    }
    delay(SAMPLE_MS);
  }

  if (count > 0) {
    for (int a = 0; a < 3; a++) {
      gyroBias[a] = static_cast<float>(sum[a] / count);
    }
    Serial.printf("Nullpunkt-Offset: GX=%.1f GY=%.1f GZ=%.1f deg/s\n",
                  gyroBias[0], gyroBias[1], gyroBias[2]);
  }

  if (!withIdlePhase) {
    idleMax[0] = idleMax[1] = idleMax[2] = 30.0f;
    return;
  }

  Serial.println("Jetzt 2,5 Sek. Schlaeger normal in Bereitstellung halten/leicht bewegen (KEIN Schlag)...");
  delay(300);

  idleMax[0] = idleMax[1] = idleMax[2] = 15.0f;
  startMs = millis();
  while (millis() - startMs < 2500) {
    if (readGyro(g)) {
      for (int a = 0; a < 3; a++) {
        float mag = fabsf(g[a]);
        if (mag > idleMax[a]) idleMax[a] = mag;
      }
    }
    delay(SAMPLE_MS);
  }

  Serial.printf("Ruhe-Rauschen Max: GX=%.1f GY=%.1f GZ=%.1f deg/s\n",
                idleMax[0], idleMax[1], idleMax[2]);
  Serial.println("Kalibrierung fertig!");
}

void recordSwing(bool isRight) {
  if ((isRight && rightCount >= MAX_SWINGS) || (!isRight && leftCount >= MAX_SWINGS)) {
    Serial.println("Speicher voll (max. 20 pro Seite). Erst [a] auswerten oder [x] loeschen.");
    return;
  }

  Serial.printf("\n>>> BEREIT fuer Schlag nach %s! (Einfach innerhalb von 10 Sek. schlagen...)\n",
                isRight ? "RECHTS" : "LINKS");

  int ringHead = 0;
  int ringCount = 0;
  bool triggered = false;
  bool anyClipped = false;
  uint32_t waitStart = millis();
  uint32_t nextSample = millis();

  while (millis() - waitStart < 10000) {
    uint32_t now = millis();
    if (now < nextSample) {
      delay(1);
      continue;
    }
    nextSample = now + SAMPLE_MS;

    float g[3];
    bool clip = false;
    if (!readGyro(g, &clip)) continue;
    if (clip) anyClipped = true;

    ringBuf[ringHead][0] = g[0];
    ringBuf[ringHead][1] = g[1];
    ringBuf[ringHead][2] = g[2];
    ringHead = (ringHead + 1) % PRE_SAMPLES;
    if (ringCount < PRE_SAMPLES) ringCount++;

    float mag = sqrtf(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
    if (mag >= TRIGGER_DPS) {
      triggered = true;
      break;
    }
  }

  if (!triggered) {
    Serial.println("Timeout: Kein Schlag erkannt (zu langsam oder kein Sensor-Kontakt).");
    return;
  }

  // Pre-Trigger aus Ringpuffer chronologisch kopieren
  int n = 0;
  int startIdx = (ringCount < PRE_SAMPLES) ? 0 : ringHead;
  for (int i = 0; i < ringCount; i++) {
    int idx = (startIdx + i) % PRE_SAMPLES;
    recBuf[n][0] = ringBuf[idx][0];
    recBuf[n][1] = ringBuf[idx][1];
    recBuf[n][2] = ringBuf[idx][2];
    n++;
  }

  // Post-Trigger aufnehmen
  for (int i = 0; i < POST_SAMPLES; i++) {
    uint32_t target = millis() + SAMPLE_MS;
    float g[3];
    bool clip = false;
    if (readGyro(g, &clip)) {
      if (clip) anyClipped = true;
      recBuf[n][0] = g[0];
      recBuf[n][1] = g[1];
      recBuf[n][2] = g[2];
      n++;
    }
    while (millis() < target) delay(1);
  }

  // Zeitpunkt der maximalen Gesamt-Drehrate finden (= eigentlicher Schlag)
  int peakIdx = 0;
  float bestMag2 = -1.0f;
  for (int i = 0; i < n; i++) {
    float m2 = recBuf[i][0] * recBuf[i][0] +
               recBuf[i][1] * recBuf[i][1] +
               recBuf[i][2] * recBuf[i][2];
    if (m2 > bestMag2) {
      bestMag2 = m2;
      peakIdx = i;
    }
  }

  SwingRecord rec;
  rec.clipped = anyClipped;

  // 3-Sample-Mittelwert um den Peak (stabil gegen Einzel-Ausreisser)
  int lo = max(0, peakIdx - 1);
  int hi = min(n - 1, peakIdx + 1);
  int winLen = hi - lo + 1;

  for (int a = 0; a < 3; a++) {
    float s = 0.0f;
    for (int i = lo; i <= hi; i++) s += recBuf[i][a];
    rec.mainVal[a] = s / winLen;

    // Aushol-Peaks VOR dem Hauptschlag erfassen
    float maxPos = 0.0f;
    float maxNeg = 0.0f;
    for (int i = 0; i <= peakIdx - 3; i++) {
      if (recBuf[i][a] > maxPos) maxPos = recBuf[i][a];
      if (-recBuf[i][a] > maxNeg) maxNeg = -recBuf[i][a];
    }
    rec.prePosPeak[a] = maxPos;
    rec.preNegPeak[a] = maxNeg;
  }

  if (isRight) {
    rightSwings[rightCount++] = rec;
  } else {
    leftSwings[leftCount++] = rec;
  }

  Serial.printf("OK: %s #%d gespeichert | Peak: GX=%+6.0f GY=%+6.0f GZ=%+6.0f deg/s",
                isRight ? "RECHTS" : "LINKS",
                isRight ? rightCount : leftCount,
                rec.mainVal[0], rec.mainVal[1], rec.mainVal[2]);
  if (anyClipped) {
    Serial.print(" [Hinweis: kurz am Limit +-2000]");
  }
  Serial.println();
}

void analyzeSwings() {
  if (rightCount < 2 || leftCount < 2) {
    Serial.println("\nBitte erst mindestens 2x RECHTS [r] und 2x LINKS [l] aufnehmen (besser 5-10x)!");
    return;
  }

  Serial.println("\n==================== AUSWERTUNG ====================");
  if (rightCount < 5 || leftCount < 5) {
    Serial.println("Tipp: Mit 5-10 Schlaegen pro Seite werden die Schwellen noch genauer.");
  }

  int chosenAxis = -1;
  float bestScore = -1e9f;
  bool chosenRightPos = true;
  float chosenPosThresh = 200.0f;
  float chosenNegThresh = -200.0f;

  for (int a = 0; a < 3; a++) {
    float sumR = 0.0f, sumL = 0.0f;
    for (int i = 0; i < rightCount; i++) sumR += rightSwings[i].mainVal[a];
    for (int i = 0; i < leftCount; i++)  sumL += leftSwings[i].mainVal[a];
    float meanR = sumR / rightCount;
    float meanL = sumL / leftCount;

    Serial.printf("Achse %s: Mittelwert RECHTS=%+6.0f | LINKS=%+6.0f deg/s",
                  axisName(a), meanR, meanL);

    // Für Rechts vs. Links müssen die Vorzeichen gegensätzlich sein
    if (meanR * meanL >= 0.0f) {
      Serial.println(" -> ungeeignet (gleiches Vorzeichen)");
      continue;
    }

    bool rPos = (meanR > 0.0f);
    SwingRecord* posArr = rPos ? rightSwings : leftSwings;
    int posN            = rPos ? rightCount  : leftCount;
    SwingRecord* negArr = rPos ? leftSwings  : rightSwings;
    int negN            = rPos ? leftCount   : rightCount;

    float posMin = 1e9f;
    float negMax = -1e9f; // am nächsten an 0 (schwächerer negativer Schlag)
    float windupPos = idleMax[a];
    float windupNeg = idleMax[a];

    for (int i = 0; i < posN; i++) {
      if (posArr[i].mainVal[a] < posMin) posMin = posArr[i].mainVal[a];
      if (posArr[i].preNegPeak[a] > windupNeg) windupNeg = posArr[i].preNegPeak[a];
    }
    for (int i = 0; i < negN; i++) {
      if (negArr[i].mainVal[a] > negMax) negMax = negArr[i].mainVal[a];
      if (negArr[i].prePosPeak[a] > windupPos) windupPos = negArr[i].prePosPeak[a];
    }

    float negWeakMag = -negMax; // Betrag des schwächsten negativen Schlags
    float marginPos = posMin - windupPos;
    float marginNeg = negWeakMag - windupNeg;
    float score = min(marginPos, marginNeg);

    Serial.printf(" | Reserve: +%4.0f / -%4.0f (Score: %.0f)\n", marginPos, marginNeg, score);

    // Schwellenwert sauber zwischen Ruhe/Ausholen und schwächstem echten Schlag legen
    float tPos = (marginPos > 0.0f)
                   ? (windupPos + 0.45f * marginPos)
                   : (0.55f * fabsf(rPos ? meanR : meanL));
    float tNegMag = (marginNeg > 0.0f)
                      ? (windupNeg + 0.45f * marginNeg)
                      : (0.55f * fabsf(rPos ? meanL : meanR));

    // Mindestabstand zum Ruhe-Rauschen
    tPos    = max(tPos, idleMax[a] * 1.4f + 30.0f);
    tNegMag = max(tNegMag, idleMax[a] * 1.4f + 30.0f);

    if (score > bestScore) {
      bestScore = score;
      chosenAxis = a;
      chosenRightPos = rPos;
      chosenPosThresh = tPos;
      chosenNegThresh = -tNegMag;
    }
  }

  if (chosenAxis < 0) {
    Serial.println("\nFEHLER: Keine Achse trennt RECHTS und LINKS sauber!");
    Serial.println("-> Pruefe, ob der Sensor fest am Schlaeger sitzt und schlage deutlicher.");
    return;
  }

  bestAxis = chosenAxis;
  rightIsPositive = chosenRightPos;
  threshPos = chosenPosThresh;
  threshNeg = chosenNegThresh;
  hasCalibration = true;

  // Selbsttest (Backtest) auf allen aufgenommenen Schlägen
  int rHit = 0, lHit = 0;
  for (int i = 0; i < rightCount; i++) {
    bool ok = rightIsPositive
      ? (rightSwings[i].mainVal[bestAxis] >= threshPos && rightSwings[i].preNegPeak[bestAxis] < fabsf(threshNeg))
      : (rightSwings[i].mainVal[bestAxis] <= threshNeg && rightSwings[i].prePosPeak[bestAxis] < threshPos);
    if (ok) rHit++;
  }
  for (int i = 0; i < leftCount; i++) {
    bool ok = rightIsPositive
      ? (leftSwings[i].mainVal[bestAxis] <= threshNeg && leftSwings[i].prePosPeak[bestAxis] < threshPos)
      : (leftSwings[i].mainVal[bestAxis] >= threshPos && leftSwings[i].preNegPeak[bestAxis] < fabsf(threshNeg));
    if (ok) lHit++;
  }

  Serial.println("\n---------------- DEINE PERFEKTEN WERTE ----------------");
  Serial.printf("Beste Achse:      %s\n", axisName(bestAxis));
  Serial.printf("RECHTS-Schwelle:  %s %.1f deg/s\n",
                rightIsPositive ? ">=" : "<=",
                rightIsPositive ? threshPos : threshNeg);
  Serial.printf("LINKS-Schwelle:   %s %.1f deg/s\n",
                rightIsPositive ? "<=" : ">=",
                rightIsPositive ? threshNeg : threshPos);
  Serial.printf("Trefferquote:     RECHTS %d/%d | LINKS %d/%d\n", rHit, rightCount, lHit, leftCount);

  if (bestScore <= 0.0f) {
    Serial.println("WARNUNG: Starkes Ausholen ueberlappt leicht mit schwachen Schlaegen.");
    Serial.println("         Tipp: Nochmal ruhig mit [c] kalibrieren und sauberer schlagen.");
  }

  Serial.println("\n// Direkt zum Kopieren fuer dein spaeteres Projekt:");
  Serial.printf("constexpr int   GYRO_AXIS         = %d;       // 0=GX, 1=GY, 2=GZ (%s)\n", bestAxis, axisName(bestAxis));
  Serial.printf("constexpr bool  RIGHT_IS_POSITIVE = %s;\n", rightIsPositive ? "true" : "false");
  Serial.printf("constexpr float THRESH_POS_DPS    = %.1ff;\n", threshPos);
  Serial.printf("constexpr float THRESH_NEG_DPS    = %.1ff;\n", threshNeg);
  Serial.printf("constexpr int   MIN_HOLD_SAMPLES  = %d;       // %d ms bei 100 Hz\n", MIN_HOLD_SAMPLES, MIN_HOLD_SAMPLES * (int)SAMPLE_MS);
  Serial.printf("constexpr int   COOLDOWN_MS       = %lu;\n", COOLDOWN_MS);
  Serial.println("-------------------------------------------------------");
  Serial.println("Sende jetzt [t], um die Erkennung direkt LIVE zu testen!");
}

void runLiveStep() {
  uint32_t now = millis();
  if (now - lastLiveSampleMs < SAMPLE_MS) return;
  lastLiveSampleMs = now;

  float g[3];
  if (!readGyro(g)) return;

  if (now < liveCooldownUntil) {
    liveHoldPos = 0;
    liveHoldNeg = 0;
    return;
  }

  float val = g[bestAxis];
  if (val >= threshPos) {
    liveHoldPos++;
    liveHoldNeg = 0;
    if (liveHoldPos >= MIN_HOLD_SAMPLES) {
      Serial.printf(">>> SCHLAG ERKANNT: %-6s  (%s = %+.0f deg/s)\n",
                    rightIsPositive ? "RECHTS" : "LINKS", axisName(bestAxis), val);
      liveCooldownUntil = now + COOLDOWN_MS;
      liveHoldPos = 0;
    }
  } else if (val <= threshNeg) {
    liveHoldNeg++;
    liveHoldPos = 0;
    if (liveHoldNeg >= MIN_HOLD_SAMPLES) {
      Serial.printf(">>> SCHLAG ERKANNT: %-6s  (%s = %+.0f deg/s)\n",
                    rightIsPositive ? "LINKS" : "RECHTS", axisName(bestAxis), val);
      liveCooldownUntil = now + COOLDOWN_MS;
      liveHoldNeg = 0;
    }
  } else {
    liveHoldPos = 0;
    liveHoldNeg = 0;
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\nStarte Tischtennis Schlag-Recorder...");

  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(100000);

  if (!initMpu()) {
    Serial.println("FEHLER: GY-521 nicht gefunden! Kontakte pruefen (SDA=D2/GPIO4, SCL=D1/GPIO5).");
    while (true) delay(500);
  }

  Serial.printf("GY-521 OK auf 0x%02X (+-2000 deg/s, 100 Hz)\n", mpuAddr);
  calibrateSensor(false);
  printMenu();
}

void loop() {
  if (Serial.available()) {
    char cmd = Serial.read();
    if (cmd == '\r' || cmd == '\n' || cmd == ' ') return;
    flushSerial();

    if (liveMode) {
      liveMode = false;
      Serial.println("Live-Test gestoppt.");
      printMenu();
      return;
    }

    switch (cmd) {
      case 'c':
      case 'C':
        calibrateSensor(true);
        break;
      case 'r':
      case 'R':
        recordSwing(true);
        break;
      case 'l':
      case 'L':
        recordSwing(false);
        break;
      case 'a':
      case 'A':
        analyzeSwings();
        break;
      case 't':
      case 'T':
        if (!hasCalibration) {
          Serial.println("Erst mit [r]/[l] aufnehmen und mit [a] auswerten!");
        } else {
          liveMode = true;
          liveHoldPos = liveHoldNeg = 0;
          liveCooldownUntil = 0;
          Serial.println("\n=== LIVE-TEST AKTIV (Schlaeger schwingen! Zum Stoppen beliebigen Buchstaben senden) ===");
        }
        break;
      case 'x':
      case 'X':
        rightCount = leftCount = 0;
        hasCalibration = false;
        Serial.println("Alle Aufnahmen geloescht.");
        break;
      case 'h':
      case 'H':
      default:
        printMenu();
        break;
    }
  }

  if (liveMode) {
    runLiveStep();
  }
}