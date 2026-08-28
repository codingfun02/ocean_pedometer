/**
 * 바다 만보기 — 제품 펌웨어 (Arduino Uno + HC-06)
 * 학습용 IMU 녹화는 arduino/imu_logger/ 사용.
 *
 * IDE: 보드 "Arduino Uno"
 * HC-06: TX→D2, RX←D3(5V→3.3V 분압 권장), 115200
 * MPU6050 + MLX90614: I2C → Uno SDA/SCL (A4/A5, 디지털 핀 아님)
 * Sound A0
 * Chrome: /serial-bridge.html
 */

#include <Wire.h>
#include <SoftwareSerial.h>

SoftwareSerial bluetooth(2, 3);
const uint32_t BT_BAUD = 115200;

const int SOUND_PIN = A0;
const int SOUND_THRESHOLD = 500;
const int SOUND_HOLD_MS = 200;

const unsigned long SAMPLE_MS = 40;     // 25 Hz
const unsigned long TELEMETRY_MS = 1000;

const float AZ_EMA_ALPHA = 0.22f;
const float PEAK_THRESHOLD = 0.28f;
const float MIN_PROMINENCE = 0.20f;
const unsigned long REFRACTORY_MS = 700;

const float HYPO_TEMP_C = 35.0f;
const unsigned long HYPO_HOLD_MS = 10000;
const float ACTIVITY_MAG2 = 1.44f;     // 1.2g^2
const unsigned long INACTIVITY_MS = 30000;
const unsigned long RESCUE_ARM_MS = 5000;
const unsigned long TEMP_MS = 500;

#define MPU_ADDR 0x68
#define MLX_ADDR 0x5A
#define OCEAN_MAGIC 0x4F
#define OCEAN_TELEM 0x10
#define OCEAN_SOS   0x11

uint16_t btSeq = 0;
unsigned long lastTelem = 0;
unsigned long lastSample = 0;
int strokesDelta = 0;

bool azReady = false;
float azEma = 0, azPrev = 0, azPrev2 = 0, azValley = 0;
unsigned long lastPeakMs = 0;

unsigned long soundStart = 0;
bool sosSoundSent = false;
float lastTempC = 0;
bool mlxOk = false;
unsigned long lastTempMs = 0;

unsigned long lowTempSince = 0;
bool hypoSent = false;
unsigned long lastMotionMs = 0;
bool inactiveSent = false;
unsigned long bootMs = 0;

static float fabsf_(float x) { return x < 0 ? -x : x; }

void i2cWrite(uint8_t addr, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission();
}

uint8_t i2cRead(uint8_t addr, uint8_t reg) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.endTransmission(false);
  Wire.requestFrom((uint8_t)addr, (uint8_t)1);
  return Wire.available() ? Wire.read() : 0;
}

void i2cReadN(uint8_t addr, uint8_t reg, uint8_t n, uint8_t* dest) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.endTransmission(false);
  Wire.requestFrom((uint8_t)addr, (uint8_t)n);
  for (uint8_t i = 0; i < n && Wire.available(); i++) dest[i] = Wire.read();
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
  delay(40);
  uint8_t who = i2cRead(MPU_ADDR, 0x75);
  if (who != 0x68 && who != 0x70 && who != 0x72) return false;
  i2cWrite(MPU_ADDR, 0x6B, 0x00);
  delay(40);
  return true;
}

bool readAccel(float& ax, float& ay, float& az) {
  i2cRead(MPU_ADDR, 0x3A);
  uint8_t r[6];
  i2cReadN(MPU_ADDR, 0x3B, 6, r);
  const float s = 2.0f / 32768.0f;
  ax = (float)(int16_t)((r[0] << 8) | r[1]) * s;
  ay = (float)(int16_t)((r[2] << 8) | r[3]) * s;
  az = (float)(int16_t)((r[4] << 8) | r[5]) * s;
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

void notifySos(uint8_t reason) {
  uint8_t b[11];
  b[0] = OCEAN_MAGIC;
  b[1] = OCEAN_SOS;
  putU16(b + 2, btSeq++);
  putU32(b + 4, millis());
  b[8] = reason;
  putI16(b + 9, toDeciC(lastTempC));
  bluetooth.write(b, 11);
}

void sendTelem() {
  notifyTelem((uint16_t)strokesDelta);
  strokesDelta = 0;
}

void noteMotion(unsigned long now) {
  lastMotionMs = now;
  inactiveSent = false;
}

void checkRescue(float mag2, unsigned long now) {
  if (mag2 >= ACTIVITY_MAG2) noteMotion(now);

  if (lastTempC > 0.5f && lastTempC < HYPO_TEMP_C) {
    if (!lowTempSince) lowTempSince = now;
    if (!hypoSent && now - lowTempSince >= HYPO_HOLD_MS) {
      notifySos(1);
      hypoSent = true;
    }
  } else {
    lowTempSince = 0;
    if (hypoSent && lastTempC >= HYPO_TEMP_C) hypoSent = false;
  }

  if (now - bootMs < RESCUE_ARM_MS) return;
  if (!lastMotionMs) lastMotionMs = now;
  if (!inactiveSent && now - lastMotionMs >= INACTIVITY_MS) {
    notifySos(2);
    inactiveSent = true;
  }
}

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
    lastPeakMs = now;
    azValley = a1;
    noteMotion(now);
    lastTelem = now;
    sendTelem();
  }
  azPrev2 = azPrev;
  azPrev = azEma;
}

void pollBtDrain() {
  while (bluetooth.available()) bluetooth.read();
}

void setup() {
  Serial.begin(115200);
  bluetooth.begin(BT_BAUD);
  delay(200);
  Serial.println(F("ocean_pedometer Uno+HC-06"));

  bootMs = millis();
  lastMotionMs = bootMs;

  if (!mpuBegin()) Serial.println(F("MPU fail"));
  else Serial.println(F("MPU ok"));

  mlxOk = mlxBegin();
  Serial.println(mlxOk ? F("MLX ok") : F("MLX fail"));
}

void loop() {
  pollBtDrain();
  updateTemp();

  unsigned long now = millis();
  if (now - lastSample >= SAMPLE_MS) {
    lastSample = now;
    float ax, ay, az;
    if (readAccel(ax, ay, az)) {
      countStroke(az, now);
      checkRescue(ax * ax + ay * ay + az * az, now);
    }
  }

  int sound = analogRead(SOUND_PIN);
  if (sound > SOUND_THRESHOLD) {
    if (!soundStart) soundStart = now;
    if (!sosSoundSent && now - soundStart >= (unsigned long)SOUND_HOLD_MS) {
      notifySos(0);
      sosSoundSent = true;
    }
  } else {
    soundStart = 0;
    sosSoundSent = false;
  }

  if (now - lastTelem >= TELEMETRY_MS) {
    lastTelem = now;
    sendTelem();
  }
}
