/**
 * 학습용 IMU 로거 — Arduino Uno + HC-06
 *
 * BT: AX=,AY=,AZ= @ 115200 · ~50 Hz
 *     TEMP=,SOUND= · STROKES= · TELEM/SOS 바이너리
 * → /serial-bridge.html
 *
 * 배선:
 *   MPU6050 + MLX90614 → SDA/SCL (A4/A5)
 *   HC-06 TX→D2, RX←D3(분압), 115200
 *   Sound AO → A0
 *   Record D4→GND
 *
 * USB 115200: record on|off | label 0..4 | status | ping
 */

#include <Wire.h>
#include <SoftwareSerial.h>
#include <string.h>
#include <stdlib.h>

SoftwareSerial bluetooth(2, 3);  // RX=D2, TX=D3
const uint32_t BT_BAUD = 115200;

#define RECORD_PIN 4
#define SOUND_PIN A0
#define MPU_ADDR 0x68
#define MLX_ADDR 0x5A

#define CMD_REC_ON 0x01
#define CMD_REC_OFF 0x02
#define CMD_LABEL 0x03
#define CMD_PING 0x04

#define OCEAN_MAGIC 0x4F
#define OCEAN_TELEM 0x10
#define OCEAN_SOS 0x11

const int SOUND_THRESHOLD = 500;
const int SOUND_HOLD_MS = 200;
const unsigned long TEMP_MS = 500;
const unsigned long SENS_BT_MS = 500;
const unsigned long TELEMETRY_MS = 1000;
const float HYPO_TEMP_C = 25.0f;           // ≤25°C
const unsigned long HYPO_HOLD_MS = 5000;  // 5초
bool hypoEnabled = false;                // Bridge 「저체온 활성화」로 ON

// ocean_pedometer와 동일 스트로크 검출
const float AZ_EMA_ALPHA = 0.22f;
const float PEAK_THRESHOLD = 0.28f;
const float MIN_PROMINENCE = 0.20f;
const unsigned long REFRACTORY_MS = 700;

const unsigned long IMU_MS = 20;
const unsigned long BTN_MS = 40;

unsigned long lastImu = 0;
unsigned long lastSensBt = 0;
unsigned long lastTelem = 0;
bool recording = false;
uint8_t labelId = 0;
bool btnStable = true, btnRaw = true;
unsigned long btnChange = 0;
uint8_t rxCmd = 0;
uint8_t rxWait = 0;
char line[28];
uint8_t lineLen = 0;
char btLine[28];
uint8_t btLineLen = 0;

uint16_t btSeq = 0;
bool mlxOk = false;
float lastTempC = 0;
unsigned long lastTempMs = 0;
int lastSound = 0;
unsigned long soundStart = 0;
bool sosSoundSent = false;
unsigned long lowTempSince = 0;
bool hypoSent = false;

int strokesDelta = 0;
uint32_t strokesTotal = 0;
bool azReady = false;
float azEma = 0, azPrev = 0, azPrev2 = 0, azValley = 0;
unsigned long lastPeakMs = 0;

static float fabsf_(float x) { return x < 0 ? -x : x; }

void i2cWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission((uint8_t)MPU_ADDR);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission();
}

uint8_t i2cReadReg(uint8_t reg) {
  Wire.beginTransmission((uint8_t)MPU_ADDR);
  Wire.write(reg);
  Wire.endTransmission(false);
  Wire.requestFrom((uint8_t)MPU_ADDR, (uint8_t)1);
  return Wire.available() ? Wire.read() : 0xFF;
}

void putU16(uint8_t* p, uint16_t v) {
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
}

void putU32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
  p[2] = (uint8_t)(v >> 16);
  p[3] = (uint8_t)(v >> 24);
}

void putI16(uint8_t* p, int16_t v) { putU16(p, (uint16_t)v); }

int16_t toDeciC(float t) {
  long v = (long)(t * 10.0f);
  if (v > 32767) v = 32767;
  if (v < -32768) v = -32768;
  return (int16_t)v;
}

bool mpuBegin() {
  Wire.begin();
  delay(50);
  uint8_t who = i2cReadReg(0x75);
  Serial.print(F("WHO_AM_I=0x"));
  Serial.println(who, HEX);
  if (who != 0x68 && who != 0x70 && who != 0x72) {
    Serial.println(F("FAIL: MPU — check SDA/SCL"));
    return false;
  }
  i2cWrite(0x6B, 0x00);
  delay(50);
  Serial.println(F("OK: MPU awake"));
  return true;
}

bool mlxBegin() {
  Wire.beginTransmission(MLX_ADDR);
  return Wire.endTransmission() == 0;
}

void updateTemp() {
  if (!mlxOk || millis() - lastTempMs < TEMP_MS) return;
  lastTempMs = millis();
  Wire.beginTransmission(MLX_ADDR);
  Wire.write(0x07);
  if (Wire.endTransmission(false) != 0) return;
  Wire.requestFrom((uint8_t)MLX_ADDR, (uint8_t)3);
  if (Wire.available() < 2) return;
  uint16_t raw = Wire.read();
  raw |= (uint16_t)Wire.read() << 8;
  if (Wire.available()) Wire.read();
  lastTempC = (float)raw * 0.02f - 273.15f;
}

bool readAccelRaw(int16_t& ax, int16_t& ay, int16_t& az) {
  i2cReadReg(0x3A);
  Wire.beginTransmission((uint8_t)MPU_ADDR);
  Wire.write((uint8_t)0x3B);
  Wire.endTransmission(false);
  Wire.requestFrom((uint8_t)MPU_ADDR, (uint8_t)6);
  if (Wire.available() < 6) return false;
  uint8_t r0 = Wire.read(), r1 = Wire.read();
  uint8_t r2 = Wire.read(), r3 = Wire.read();
  uint8_t r4 = Wire.read(), r5 = Wire.read();
  ax = (int16_t)((r0 << 8) | r1);
  ay = (int16_t)((r2 << 8) | r3);
  az = (int16_t)((r4 << 8) | r5);
  return true;
}

/** Bridge / 디버그와 동일 텍스트 */
void sendAxLine(float fax, float fay, float faz) {
  bluetooth.print(F("AX="));
  bluetooth.print(fax, 3);
  bluetooth.print(F(",AY="));
  bluetooth.print(fay, 3);
  bluetooth.print(F(",AZ="));
  bluetooth.println(faz, 3);
}

void sendSensLine() {
  bluetooth.print(F("TEMP="));
  bluetooth.print(lastTempC, 2);
  bluetooth.print(F(",SOUND="));
  bluetooth.print(lastSound);
  bluetooth.print(F(",STROKES="));
  bluetooth.println(strokesTotal);
}

void sendStatusText() {
  bluetooth.print(F("STATUS rec="));
  bluetooth.print(recording ? 1 : 0);
  bluetooth.print(F(" label="));
  bluetooth.println(labelId);
}

void notifyTelem(uint16_t dStrokes) {
  uint8_t b[18];
  b[0] = OCEAN_MAGIC;
  b[1] = OCEAN_TELEM;
  putU16(b + 2, btSeq++);
  putU32(b + 4, millis());
  putU16(b + 8, dStrokes);
  putI16(b + 10, 0);
  putI16(b + 12, toDeciC(lastTempC));
  putI16(b + 14, 0);
  putI16(b + 16, 0);
  bluetooth.write(b, 18);
}

void sendTelem() {
  notifyTelem((uint16_t)strokesDelta);
  strokesDelta = 0;
}

/** ocean_pedometer와 동일 az 피크 검출 */
void countStroke(float az, unsigned long now) {
  if (!azReady) {
    azEma = azPrev = azPrev2 = az;
    azValley = fabsf_(az);
    azReady = true;
    return;
  }
  azEma = AZ_EMA_ALPHA * az + (1.0f - AZ_EMA_ALPHA) * azEma;
  float a0 = fabsf_(azPrev2);
  float a1 = fabsf_(azPrev);
  float a2 = fabsf_(azEma);
  if (a1 < a0 && a1 <= a2) azValley = a1;
  else if (a2 < azValley) azValley = a2;

  if (a1 > a0 && a1 >= a2 && a1 >= PEAK_THRESHOLD &&
      (a1 - azValley) >= MIN_PROMINENCE && now - lastPeakMs > REFRACTORY_MS) {
    strokesDelta++;
    strokesTotal++;
    lastPeakMs = now;
    azValley = a1;
    lastTelem = now;
    sendTelem();
    bluetooth.print(F("STROKE total="));
    bluetooth.println(strokesTotal);
    Serial.print(F("stroke #"));
    Serial.println(strokesTotal);
  }
  azPrev2 = azPrev;
  azPrev = azEma;
}

/** ocean_pedometer와 동일 SOS 프레임 → serial-bridge 알림 */
void notifySos(uint8_t reason) {
  uint8_t b[11];
  b[0] = OCEAN_MAGIC;
  b[1] = OCEAN_SOS;
  putU16(b + 2, btSeq++);
  putU32(b + 4, millis());
  b[8] = reason;
  putI16(b + 9, toDeciC(lastTempC));
  bluetooth.write(b, 11);
  Serial.print(F("SOS reason="));
  Serial.println(reason);
}

void checkHypo(unsigned long now) {
  if (!hypoEnabled) {
    lowTempSince = 0;
    hypoSent = false;
    return;
  }
  // 유효 체온이면서 25°C 이하가 5초 지속 → SOS (토글 ON일 때만)
  if (lastTempC > 0.5f && lastTempC <= HYPO_TEMP_C) {
    if (!lowTempSince) lowTempSince = now;
    if (!hypoSent && now - lowTempSince >= HYPO_HOLD_MS) {
      notifySos(1);
      hypoSent = true;
      bluetooth.println(F("HYPO ALARM"));
    }
  } else {
    lowTempSince = 0;
    if (hypoSent && lastTempC > HYPO_TEMP_C) hypoSent = false;
  }
}

void pollSound(unsigned long now) {
  lastSound = analogRead(SOUND_PIN);
  if (lastSound > SOUND_THRESHOLD) {
    if (!soundStart) soundStart = now;
    if (!sosSoundSent && now - soundStart >= (unsigned long)SOUND_HOLD_MS) {
      notifySos(0);
      sosSoundSent = true;
      bluetooth.println(F("SOUND ALARM"));
      Serial.println(F("SOUND ALARM"));
    }
  } else {
    soundStart = 0;
    sosSoundSent = false;
  }
}

void startRec() {
  if (recording) return;
  recording = true;
  sendStatusText();
  Serial.println(F("rec ON"));
}

void stopRec() {
  if (!recording) return;
  recording = false;
  sendStatusText();
  Serial.println(F("rec OFF"));
}

void setLabel(uint8_t id) {
  if (id > 4) id = 0;
  labelId = id;
  sendStatusText();
  Serial.print(F("label "));
  Serial.println(labelId);
}

void handleCmd(uint8_t type, uint8_t payload) {
  if (type == CMD_REC_ON) startRec();
  else if (type == CMD_REC_OFF) stopRec();
  else if (type == CMD_LABEL) setLabel(payload);
  else if (type == CMD_PING) sendStatusText();
}

void handleLine(char* s) {
  if (!strcmp(s, "status")) {
    Serial.print(F("rec="));
    Serial.print(recording);
    Serial.print(F(" label="));
    Serial.print(labelId);
    Serial.print(F(" temp="));
    Serial.print(lastTempC, 2);
    Serial.print(F(" sound="));
    Serial.print(lastSound);
    Serial.print(F(" strokes="));
    Serial.println(strokesTotal);
    sendStatusText();
    sendSensLine();
  } else if (!strcmp(s, "record on")) startRec();
  else if (!strcmp(s, "record off")) stopRec();
  else if (!strncmp(s, "label ", 6)) setLabel((uint8_t)atoi(s + 6));
  else if (!strcmp(s, "ping")) sendStatusText();
  else if (!strcmp(s, "strokes")) {
    Serial.print(F("strokes="));
    Serial.println(strokesTotal);
    bluetooth.print(F("STROKES="));
    bluetooth.println(strokesTotal);
  } else if (!strcmp(s, "hypo on")) {
    hypoEnabled = true;
    hypoSent = false;
    lowTempSince = 0;
    Serial.println(F("hypo ON (<=25C / 5s)"));
    bluetooth.println(F("HYPO on"));
  } else if (!strcmp(s, "hypo off")) {
    hypoEnabled = false;
    hypoSent = false;
    lowTempSince = 0;
    Serial.println(F("hypo OFF"));
    bluetooth.println(F("HYPO off"));
  } else if (!strcmp(s, "reset strokes")) {
    strokesTotal = 0;
    strokesDelta = 0;
    Serial.println(F("strokes reset"));
  }
}

void feedLine(char c, char* buf, uint8_t& len, uint8_t cap) {
  if (c == '\r') return;
  if (c == '\n') {
    buf[len] = 0;
    if (len) handleLine(buf);
    len = 0;
  } else if (len < cap - 1) {
    buf[len++] = c;
  } else {
    len = 0;
  }
}

void pollUsb() {
  while (Serial.available()) feedLine((char)Serial.read(), line, lineLen, sizeof(line));
}

void pollBt() {
  while (bluetooth.available()) {
    uint8_t b = (uint8_t)bluetooth.read();
    if (rxWait) {
      handleCmd(rxCmd, b);
      rxWait = 0;
      continue;
    }
    if (b >= CMD_REC_ON && b <= CMD_PING) {
      if (b == CMD_LABEL) {
        rxCmd = b;
        rxWait = 1;
      } else {
        handleCmd(b, 0);
      }
      continue;
    }
    if (b >= 32 && b < 127) {
      feedLine((char)b, btLine, btLineLen, sizeof(btLine));
    } else if (b == '\n' || b == '\r') {
      feedLine((char)b, btLine, btLineLen, sizeof(btLine));
    }
  }
}

void pollBtn() {
  bool raw = digitalRead(RECORD_PIN);
  unsigned long now = millis();
  if (raw != btnRaw) {
    btnRaw = raw;
    btnChange = now;
  }
  if (now - btnChange < BTN_MS || raw == btnStable) return;
  btnStable = raw;
  if (raw == LOW) {
    if (recording) stopRec();
    else startRec();
  }
}

void setup() {
  Serial.begin(115200);
  bluetooth.begin(BT_BAUD);
  delay(400);
  pinMode(RECORD_PIN, INPUT_PULLUP);
  btnStable = btnRaw = digitalRead(RECORD_PIN);

  Serial.print(F("imu_logger AX+stroke+TEMP+SOUND @"));
  Serial.print(BT_BAUD);
  Serial.print(F(" baud, "));
  Serial.print(1000UL / IMU_MS);
  Serial.println(F(" Hz"));

  if (!mpuBegin()) Serial.println(F("MPU fail"));
  mlxOk = mlxBegin();
  Serial.println(mlxOk ? F("MLX ok") : F("MLX fail"));

  lastTelem = millis();

  for (uint8_t i = 0; i < 3; i++) {
    bluetooth.println(F("LOGGER boot"));
    delay(40);
  }
  sendStatusText();
}

void loop() {
  pollUsb();
  pollBt();
  pollBtn();

  unsigned long now = millis();
  updateTemp();
  pollSound(now);
  checkHypo(now);

  if (now - lastSensBt >= SENS_BT_MS) {
    lastSensBt = now;
    sendSensLine();
  }

  if (now - lastTelem >= TELEMETRY_MS) {
    lastTelem = now;
    sendTelem();
  }

  if (now - lastImu < IMU_MS) return;
  lastImu = now;

  int16_t axR, ayR, azR;
  if (!readAccelRaw(axR, ayR, azR)) {
    Serial.println(F("accel read FAIL"));
    bluetooth.println(F("MPU_FAIL"));
    return;
  }

  float fax = axR / 16384.0f;
  float fay = ayR / 16384.0f;
  float faz = azR / 16384.0f;

  countStroke(faz, now);
  sendAxLine(fax, fay, faz);

  static unsigned long lastUsb;
  if (now - lastUsb >= 1000) {
    lastUsb = now;
    Serial.print(F("USB ax="));
    Serial.print(fax, 3);
    Serial.print(F(" ay="));
    Serial.print(fay, 3);
    Serial.print(F(" az="));
    Serial.print(faz, 3);
    Serial.print(F(" T="));
    Serial.print(lastTempC, 2);
    Serial.print(F(" S="));
    Serial.print(lastSound);
    Serial.print(F(" strokes="));
    Serial.println(strokesTotal);
  }
}
