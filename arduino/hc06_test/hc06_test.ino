/**
 * HC-06 Bluetooth Classic 연결 테스트 — Arduino Nano (ATmega328P)
 *
 * 배선 (ocean_pedometer와 동일):
 *   HC-06 TX → Nano D10 (SoftwareSerial RX)
 *   HC-06 RX ← Nano D11 (SoftwareSerial TX, 5V→3.3V 분압 권장)
 *   VCC / GND
 *
 * 보드: Arduino Nano, 115200 USB Serial
 * 폰/PC: HC-06 페어링 (PIN 보통 1234), 9600 baud
 * Chrome: http://localhost:3000/hc06-test.html
 *
 * 동작:
 *   - 1초마다 BT로 "tick N" 전송
 *   - BT로 받은 글자를 USB Serial에 출력하고 에코
 *   - USB에서 'p' + Enter → BT로 "pong"
 */

#include <SoftwareSerial.h>

SoftwareSerial bt(10, 11);  // RX, TX
const uint32_t BT_BAUD = 9600;

uint32_t tick = 0;
unsigned long lastTickMs = 0;

void setup() {
  Serial.begin(115200);
  bt.begin(BT_BAUD);
  delay(300);
  Serial.println();
  Serial.println(F("=== HC-06 test (Nano) ==="));
  Serial.println(F("BT: D10=RX D11=TX @ 9600"));
  Serial.println(F("Chrome: /hc06-test.html"));
  Serial.println(F("USB: type p + Enter -> send pong over BT"));
  bt.println(F("HC-06 ready"));
}

void loop() {
  while (bt.available()) {
    char c = (char)bt.read();
    Serial.print(F("BT RX: "));
    Serial.write(c);
    if (c == '\n' || c == '\r') Serial.println();
    bt.write(c);  // echo
  }

  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == 'p' || c == 'P') {
      bt.println(F("pong"));
      Serial.println(F("sent pong over BT"));
    }
  }

  unsigned long now = millis();
  if (now - lastTickMs >= 1000) {
    lastTickMs = now;
    tick++;
    bt.print(F("tick "));
    bt.println(tick);
    Serial.print(F("BT TX tick "));
    Serial.println(tick);
  }
}
