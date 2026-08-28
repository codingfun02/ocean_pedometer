/**
 * HC-06 AT / baud 설정 (Uno SoftSerial D2=RX, D3=TX)
 *
 * ★ AT 무응답 흔한 원인
 *   1) macOS/폰이 HC-06에 **연결되어 있음** → Bluetooth에서 연결 해제 (LED 느리게 깜빡여야 AT 가능)
 *   2) SoftSerial baud ≠ 모듈 baud → USB에 **scan** 입력 (자동 탐지)
 *   3) TX/RX 반대 → HC-06 TX↔Uno D2, HC-06 RX↔Uno D3(분압)
 *   4) IDE 시리얼 모니터는 **115200**, 줄끝 **Both NL & CR**
 *
 * USB 명령:
 *   scan | at | set9600 | set115200 | baud9600 | baud38400 | baud115200 | help
 */

#include <SoftwareSerial.h>
#include <string.h>
#include <ctype.h>

SoftwareSerial bluetooth(2, 3);  // RX=D2, TX=D3
uint32_t hostBaud = 115200;

char line[48];
uint8_t lineLen = 0;

const uint32_t BAUD_CANDIDATES[] = {
  115200UL, 9600UL, 38400UL, 57600UL, 19200UL, 4800UL, 2400UL, 1200UL
};
const uint8_t BAUD_N = sizeof(BAUD_CANDIDATES) / sizeof(BAUD_CANDIDATES[0]);

void reopenBt(uint32_t baud) {
  bluetooth.end();
  delay(80);
  hostBaud = baud;
  bluetooth.begin(hostBaud);
  delay(120);
  while (bluetooth.available()) bluetooth.read();
  Serial.print(F("SoftSerial @ "));
  Serial.println(hostBaud);
}

/** 응답 바이트를 ASCII+HEX로 보여 줌. OK 포함이면 true */
bool collectReply(unsigned long ms) {
  char buf[48];
  uint8_t n = 0;
  unsigned long t0 = millis();
  while (millis() - t0 < ms) {
    while (bluetooth.available()) {
      char c = (char)bluetooth.read();
      if (n < sizeof(buf) - 1) buf[n++] = c;
      if (c >= 32 && c < 127) Serial.write(c);
      else {
        Serial.print(F("["));
        Serial.print((uint8_t)c, HEX);
        Serial.print(F("]"));
      }
    }
  }
  buf[n] = 0;
  if (n == 0) {
    Serial.print(F("(무응답)"));
    return false;
  }
  for (uint8_t i = 0; i < n; i++) {
    if (buf[i] == 'O' || buf[i] == 'o') {
      if (i + 1 < n && (buf[i + 1] == 'K' || buf[i + 1] == 'k')) return true;
    }
  }
  return false;
}

bool tryAtOnce(const char* cmd, bool withCrLf) {
  while (bluetooth.available()) bluetooth.read();
  Serial.print(F("  >> "));
  Serial.print(cmd);
  Serial.println(withCrLf ? F(" +CRLF") : F(" (개행없음)"));
  Serial.print(F("  << "));
  bluetooth.print(cmd);
  if (withCrLf) bluetooth.print(F("\r\n"));
  bool ok = collectReply(500);
  Serial.println();
  return ok;
}

bool probeAt() {
  // 클래식 HC-06 = 개행 없이 AT / 일부 클론 = AT\\r\\n
  if (tryAtOnce("AT", false)) return true;
  if (tryAtOnce("AT", true)) return true;
  return false;
}

void sendAt(const char* cmd) {
  Serial.print(F("@"));
  Serial.print(hostBaud);
  Serial.println(F(" baud"));
  tryAtOnce(cmd, false);
  tryAtOnce(cmd, true);
}

bool scanBaud() {
  Serial.println(F("=== baud scan (HC-06 연결 끊긴 상태여야 함) ==="));
  for (uint8_t i = 0; i < BAUD_N; i++) {
    reopenBt(BAUD_CANDIDATES[i]);
    Serial.print(F("시도 "));
    Serial.print(BAUD_CANDIDATES[i]);
    Serial.println(F(" …"));
    if (probeAt()) {
      Serial.print(F("★ 응답 있음 → 현재 SoftSerial = "));
      Serial.println(hostBaud);
      return true;
    }
  }
  Serial.println(F("=== 전 baud 무응답 ==="));
  Serial.println(F("체크:"));
  Serial.println(F(" 1) Mac Bluetooth → HC-06 '연결 해제' (LED 느리게 깜빡임)"));
  Serial.println(F(" 2) HC-06 TX→Uno D2, RX←D3 (교차), VCC 5V, GND"));
  Serial.println(F(" 3) RX에 5V→3.3V 분압 권장"));
  Serial.println(F(" 4) Chrome Bridge/hc06-test 탭 모두 닫기"));
  return false;
}

void set9600() {
  Serial.println(F("--- set HC-06 -> 9600 ---"));
  if (!probeAt()) {
    Serial.println(F("지금 baud에서 AT 실패 → 먼저 scan"));
    if (!scanBaud()) return;
  }
  sendAt("AT+BAUD4");           // 많은 HC-06: 4=9600
  sendAt("AT+UART=9600,0,0");   // 일부 펌웨어
  Serial.println(F("모듈이 9600으로 바뀌었을 수 있음 → SoftSerial 9600"));
  reopenBt(9600);
  if (probeAt()) {
    Serial.println(F("완료: AT→OK @9600. imu_logger / Bridge 도 9600."));
  } else {
    Serial.println(F("확인 실패. scan 다시 실행해 보세요."));
  }
}

void set115200() {
  Serial.println(F("--- set HC-06 -> 115200 ---"));
  if (!probeAt()) {
    Serial.println(F("지금 baud에서 AT 실패 → 먼저 scan"));
    if (!scanBaud()) return;
  }
  sendAt("AT+BAUD8");
  sendAt("AT+UART=115200,0,0");
  reopenBt(115200);
  if (probeAt()) Serial.println(F("완료: AT→OK @115200"));
  else Serial.println(F("확인 실패. scan 다시."));
}

void handleLine(char* s) {
  if (!strcmp(s, "help")) {
    Serial.println(F("scan | at | set9600 | set115200 | baud9600|38400|115200 | raw AT+NAME"));
  } else if (!strcmp(s, "scan")) {
    scanBaud();
  } else if (!strcmp(s, "at")) {
    Serial.print(F("현재 SoftSerial "));
    Serial.println(hostBaud);
    if (!probeAt()) Serial.println(F("실패 → scan 입력"));
  } else if (!strcmp(s, "set9600")) {
    set9600();
  } else if (!strcmp(s, "set115200")) {
    set115200();
  } else if (!strcmp(s, "baud9600")) {
    reopenBt(9600);
  } else if (!strcmp(s, "baud38400")) {
    reopenBt(38400);
  } else if (!strcmp(s, "baud115200")) {
    reopenBt(115200);
  } else if (!strncmp(s, "raw ", 4)) {
    sendAt(s + 4);
  } else {
    Serial.println(F("unknown — help"));
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);
  reopenBt(115200);
  Serial.println();
  Serial.println(F("=== hc06_baud ==="));
  Serial.println(F("시리얼 모니터: 115200 / Both NL&CR"));
  Serial.println(F("핀: D2=RX D3=TX · 모듈 기본 시도 115200"));
  Serial.println(F("1) HC-06 블루투스 연결 해제 (LED 깜빡임)"));
  Serial.println(F("2) scan  또는  at"));
  Serial.println(F("3) 응답 나오면 set115200 / set9600"));
  Serial.println(F("boot: 자동 scan…"));
  scanBaud();
}

void loop() {
  while (bluetooth.available()) {
    char c = (char)bluetooth.read();
    if (c >= 32 && c < 127) Serial.write(c);
    else {
      Serial.print(F("["));
      Serial.print((uint8_t)c, HEX);
      Serial.print(F("]"));
    }
  }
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
