/**
 * HC-06 Bluetooth Classic 연결 테스트 — Arduino Uno
 *
 * 배선:
 *   HC-06 TX → Uno D2 (SoftwareSerial RX)
 *   HC-06 RX ← Uno D3 (SoftwareSerial TX, 5V→3.3V 분압 권장)
 *   VCC / GND
 *
 * IDE: 보드 "Arduino Uno", USB Serial 115200
 * 폰/PC: HC-06 페어링 (PIN 보통 1234), 115200 baud
 * Chrome: http://localhost:3000/hc06-test.html
 *
 * 동작:
 *   - 1초마다 BT로 "tick N" 전송
 *   - BT로 받은 글자를 USB Serial에 출력하고 에코
 *   - USB에서 'p' + Enter → BT로 "pong"
 */

#include <SoftwareSerial.h>

SoftwareSerial bluetooth(2, 3);  // RX=D2, TX=D3
const uint32_t BT_BAUD = 115200;

uint32_t tick = 0;
unsigned long lastTickMs = 0;

void setup() {
  Serial.begin(115200);
  bluetooth.begin(BT_BAUD);
  delay(300);
  Serial.println();
  Serial.println(F("=== HC-06 test (Uno) ==="));
  Serial.println(F("BT: D2=RX D3=TX @ 115200"));
  Serial.println(F("Chrome: /hc06-test.html"));
  Serial.println(F("USB: type p + Enter -> send pong over BT"));
  bluetooth.println(F("HC-06 ready"));
}

void loop() {
  while (bluetooth.available()) {
    char c = (char)bluetooth.read();
    Serial.print(F("BT RX: "));
    Serial.write(c);
    if (c == '\n' || c == '\r') Serial.println();
    bluetooth.write(c);  // echo
  }

  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == 'p' || c == 'P') {
      bluetooth.println(F("pong"));
      Serial.println(F("sent pong over BT"));
    }
  }

  unsigned long now = millis();
  if (now - lastTickMs >= 1000) {
    lastTickMs = now;
    tick++;
    bluetooth.print(F("tick "));
    bluetooth.println(tick);
    Serial.print(F("BT TX tick "));
    Serial.println(tick);
  }
}
