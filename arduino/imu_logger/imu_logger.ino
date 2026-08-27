/**
 * 학습용 IMU 로거 — Arduino Nano (ATmega328P) + HC-06
 * (제품 펌웨어와 별도. CSV/영법 라벨 수집용)
 *
 * HC-06: TX→D10, RX←D11(분압), 9600
 * MPU6050 I2C A4/A5 | Record 버튼 D4→GND
 * Chrome: /serial-bridge.html → Record ON
 *
 * USB 115200: record on|off | label 0..4 | status
 * label: 0 idle 1 freestyle 2 backstroke 3 breaststroke 4 butterfly
 */

#include <Wire.h>
#include <SoftwareSerial.h>
#include <string.h>
#include <stdlib.h>

SoftwareSerial bt(10, 11);
const uint32_t BT_BAUD = 9600;

#define RECORD_PIN 4
#define MPU_ADDR 0x68
#define OCEAN_MAGIC 0x4F
#define OCEAN_IMU 0x01
#define OCEAN_STATUS 0x20
#define CMD_REC_ON 0x01
#define CMD_REC_OFF 0x02
#define CMD_LABEL 0x03
#define CMD_PING 0x04
#define FLAG_REC 0x01

const unsigned long IMU_MS = 80;
const unsigned long BTN_MS = 40;

uint16_t seq = 0;
unsigned long lastImu = 0;
bool recording = false;
uint8_t labelId = 0;
bool btnStable = true, btnRaw = true;
unsigned long btnChange = 0;
uint8_t rxCmd = 0;
uint8_t rxWait = 0;
char line[24];
uint8_t lineLen = 0;

void i2cWrite(uint8_t a, uint8_t r, uint8_t v) {
  Wire.beginTransmission(a);
  Wire.write(r);
  Wire.write(v);
  Wire.endTransmission();
}

uint8_t i2cRead(uint8_t a, uint8_t r) {
  Wire.beginTransmission(a);
  Wire.write(r);
  Wire.endTransmission(false);
  Wire.requestFrom(a, (uint8_t)1);
  return Wire.available() ? Wire.read() : 0;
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

int16_t rawToMilliG(int16_t raw) {
  return (int16_t)((long)raw * 2000L / 32768L);
}

int16_t rawToDps10(int16_t raw) {
  return (int16_t)((long)raw * 2500L / 32768L);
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

void notifyStatus() {
  uint8_t b[10];
  b[0] = OCEAN_MAGIC;
  b[1] = OCEAN_STATUS;
  putU16(b + 2, seq++);
  putU32(b + 4, millis());
  b[8] = recording ? FLAG_REC : 0;
  b[9] = labelId;
  bt.write(b, 10);
}

void notifyImu(uint32_t t, int16_t ax, int16_t ay, int16_t az,
               int16_t gx, int16_t gy, int16_t gz) {
  uint8_t b[20];
  b[0] = OCEAN_MAGIC;
  b[1] = OCEAN_IMU;
  putU16(b + 2, seq++);
  putU32(b + 4, t);
  putI16(b + 8, ax);
  putI16(b + 10, ay);
  putI16(b + 12, az);
  putI16(b + 14, gx);
  putI16(b + 16, gy);
  putI16(b + 18, gz);
  bt.write(b, 20);
}

void startRec() {
  if (recording) return;
  recording = true;
  notifyStatus();
  Serial.println(F("rec ON"));
}

void stopRec() {
  if (!recording) return;
  recording = false;
  notifyStatus();
  Serial.println(F("rec OFF"));
}

void setLabel(uint8_t id) {
  if (id > 4) id = 0;
  labelId = id;
  notifyStatus();
  Serial.print(F("label "));
  Serial.println(labelId);
}

void handleCmd(uint8_t type, uint8_t payload) {
  if (type == CMD_REC_ON) startRec();
  else if (type == CMD_REC_OFF) stopRec();
  else if (type == CMD_LABEL) setLabel(payload);
  else if (type == CMD_PING) notifyStatus();
}

void pollBt() {
  while (bt.available()) {
    uint8_t b = (uint8_t)bt.read();
    if (!rxWait) {
      if (b >= 0x01 && b <= 0x04) {
        if (b == CMD_LABEL) {
          rxCmd = b;
          rxWait = 1;
        } else {
          handleCmd(b, 0);
        }
      }
    } else {
      handleCmd(rxCmd, b);
      rxWait = 0;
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

void handleLine(char* s) {
  if (!strcmp(s, "status")) {
    Serial.print(F("rec="));
    Serial.print(recording);
    Serial.print(F(" label="));
    Serial.println(labelId);
  } else if (!strcmp(s, "record on")) startRec();
  else if (!strcmp(s, "record off")) stopRec();
  else if (!strncmp(s, "label ", 6)) setLabel((uint8_t)atoi(s + 6));
}

void pollUsb() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      line[lineLen] = 0;
      if (lineLen) handleLine(line);
      lineLen = 0;
    } else if (lineLen < sizeof(line) - 1) {
      line[lineLen++] = c;
    } else {
      lineLen = 0;
    }
  }
}

void setup() {
  Serial.begin(115200);
  bt.begin(BT_BAUD);
  delay(200);
  pinMode(RECORD_PIN, INPUT_PULLUP);
  btnStable = btnRaw = digitalRead(RECORD_PIN);
  Serial.println(F("imu_logger learn"));
  if (!mpuBegin()) Serial.println(F("MPU fail"));
  else Serial.println(F("MPU ok"));
  notifyStatus();
}

void loop() {
  pollUsb();
  pollBt();
  pollBtn();

  unsigned long now = millis();
  if (now - lastImu < IMU_MS) return;
  lastImu = now;

  i2cRead(MPU_ADDR, 0x3A);
  uint8_t r[14];
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);
  Wire.endTransmission(false);
  Wire.requestFrom(MPU_ADDR, (uint8_t)14);
  for (uint8_t i = 0; i < 14 && Wire.available(); i++) r[i] = Wire.read();

  int16_t ax = rawToMilliG((int16_t)((r[0] << 8) | r[1]));
  int16_t ay = rawToMilliG((int16_t)((r[2] << 8) | r[3]));
  int16_t az = rawToMilliG((int16_t)((r[4] << 8) | r[5]));
  int16_t gx = rawToDps10((int16_t)((r[8] << 8) | r[9]));
  int16_t gy = rawToDps10((int16_t)((r[10] << 8) | r[11]));
  int16_t gz = rawToDps10((int16_t)((r[12] << 8) | r[13]));

  // 학습 시에는 항상 스트림 (브리지 차트). CSV는 recording 중만 저장.
  notifyImu(now, ax, ay, az, gx, gy, gz);
}
