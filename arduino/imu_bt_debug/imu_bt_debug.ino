/**
 * IMU + HC-06 디버그 — Arduino Uno
 *
 * bt: FROM_HC06 N 만 BT로 송신
 * both: AX=,AY=,AZ= 를 BT로 송신 (웹에서 숫자 확인)
 *
 * 배선: Uno D3 → HC-06 RX(분압), HC-06 TX → D2
 *       MPU SDA/SCL → Uno SDA/SCL
 *
 * Chrome /imu-bt-debug.html → HC-06 포트 → BOTH 버튼
 * USB/BT 명령: bt | both | mpu | who | help
 */

#include <Wire.h>
#include <SoftwareSerial.h>
#include <string.h>

SoftwareSerial bluetooth(2, 3);  // RX=D2, TX=D3
uint32_t btBaud = 115200;

#define MPU_ADDR 0x68

enum Mode : uint8_t { MODE_BOTH = 0, MODE_MPU = 1, MODE_BT = 2 };
Mode mode = MODE_BT;

char line[28];
uint8_t lineLen = 0;
char btLine[28];
uint8_t btLineLen = 0;
unsigned long lastMs = 0;
uint32_t loopCount = 0;

void i2cWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission((uint8_t)MPU_ADDR);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission();
}

uint8_t i2cRead(uint8_t reg) {
  Wire.beginTransmission((uint8_t)MPU_ADDR);
  Wire.write(reg);
  Wire.endTransmission(false);
  Wire.requestFrom((uint8_t)MPU_ADDR, (uint8_t)1);
  return Wire.available() ? Wire.read() : 0xFF;
}

bool mpuBegin() {
  Wire.begin();
  delay(50);
  uint8_t who = i2cRead(0x75);
  Serial.print(F("WHO_AM_I=0x"));
  Serial.println(who, HEX);
  if (who != 0x68 && who != 0x70 && who != 0x72) {
    Serial.println(F("FAIL: MPU — SDA/SCL"));
    return false;
  }
  i2cWrite(0x6B, 0x00);
  delay(50);
  Serial.println(F("OK: MPU awake"));
  return true;
}

bool readAccel(int16_t& ax, int16_t& ay, int16_t& az) {
  i2cRead(0x3A);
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

void setMode(Mode m) {
  mode = m;
  if (m == MODE_MPU) {
    Serial.println(F("mode=mpu"));
    bluetooth.println(F("MODE mpu"));
  } else if (m == MODE_BT) {
    Serial.println(F("mode=bt"));
    bluetooth.println(F("MODE bt"));
  } else {
    Serial.println(F("mode=both"));
    bluetooth.println(F("MODE both"));
  }
}

void handleLine(char* s) {
  if (!strcmp(s, "help")) {
    Serial.println(F("bt | both | mpu | who"));
  } else if (!strcmp(s, "who")) {
    mpuBegin();
  } else if (!strcmp(s, "mpu")) {
    setMode(MODE_MPU);
  } else if (!strcmp(s, "bt")) {
    setMode(MODE_BT);
  } else if (!strcmp(s, "both")) {
    setMode(MODE_BOTH);
  } else if (!strcmp(s, "baud9600")) {
    btBaud = 9600;
    bluetooth.end();
    delay(50);
    bluetooth.begin(btBaud);
  } else if (!strcmp(s, "baud38400")) {
    btBaud = 38400;
    bluetooth.end();
    delay(50);
    bluetooth.begin(btBaud);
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
  while (bluetooth.available()) feedLine((char)bluetooth.read(), btLine, btLineLen, sizeof(btLine));
}

void setup() {
  Serial.begin(115200);
  bluetooth.begin(btBaud);
  delay(400);
  Serial.println(F("=== imu_bt_debug ==="));
  Serial.println(F("Web: BOTH button -> AX= on screen"));
  setMode(MODE_BT);
  mpuBegin();
  for (uint8_t i = 0; i < 3; i++) {
    bluetooth.println(F("FROM_HC06 boot"));
    delay(80);
  }
}

void loop() {
  pollUsb();
  pollBt();

  unsigned long now = millis();
  if (now - lastMs < 200) return;  // both 모드 ~5 Hz (고속 SoftSerial)
  lastMs = now;
  loopCount++;

  if (mode == MODE_BT) {
    bluetooth.print(F("FROM_HC06 "));
    bluetooth.println(loopCount);
    Serial.print(F("[USB] FROM_HC06 "));
    Serial.println(loopCount);
    return;
  }

  if (mode == MODE_MPU || mode == MODE_BOTH) {
    int16_t ax, ay, az;
    if (!readAccel(ax, ay, az)) {
      Serial.println(F("MPU read FAIL"));
      if (mode == MODE_BOTH) bluetooth.println(F("MPU_FAIL"));
      return;
    }
    float fax = ax / 16384.0f;
    float fay = ay / 16384.0f;
    float faz = az / 16384.0f;

    Serial.print(F("USB ax="));
    Serial.print(fax, 3);
    Serial.print(F(" ay="));
    Serial.print(fay, 3);
    Serial.print(F(" az="));
    Serial.println(faz, 3);

    if (mode == MODE_BOTH) {
      bluetooth.print(F("AX="));
      bluetooth.print(fax, 3);
      bluetooth.print(F(",AY="));
      bluetooth.print(fay, 3);
      bluetooth.print(F(",AZ="));
      bluetooth.println(faz, 3);
    }
  }
}
