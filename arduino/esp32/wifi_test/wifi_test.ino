/**
 * WiFi SSID scan — Arduino Nano ESP32
 * Serial Monitor 115200: lists nearby networks (2.4 GHz).
 * Type 's' + Enter to scan again.
 */

#include <WiFi.h>

const char* encTypeName(wifi_auth_mode_t t) {
  switch (t) {
    case WIFI_AUTH_OPEN:            return "OPEN";
    case WIFI_AUTH_WEP:             return "WEP";
    case WIFI_AUTH_WPA_PSK:         return "WPA";
    case WIFI_AUTH_WPA2_PSK:        return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA/WPA2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-ENT";
    case WIFI_AUTH_WPA3_PSK:        return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2/WPA3";
    default:                        return "?";
  }
}

void scanSsids() {
  Serial.println();
  Serial.println("Scanning...");

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);

  int n = WiFi.scanNetworks();
  if (n < 0) {
    Serial.println("Scan failed");
    return;
  }
  if (n == 0) {
    Serial.println("No networks found (ESP32 is 2.4 GHz only)");
    return;
  }

  Serial.printf("Found %d network(s)\n", n);
  Serial.println(" #  RSSI  Ch  Enc         SSID");
  Serial.println("----------------------------------------");

  for (int i = 0; i < n; i++) {
    Serial.printf("%2d  %4d  %2d  %-10s  %s\n",
                  i + 1,
                  WiFi.RSSI(i),
                  WiFi.channel(i),
                  encTypeName(WiFi.encryptionType(i)),
                  WiFi.SSID(i).c_str());
    delay(10);
  }

  WiFi.scanDelete();
  Serial.println("----------------------------------------");
  Serial.println("Type s + Enter to scan again");
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println();
  Serial.println("=== WiFi SSID Scan ===");
  scanSsids();
}

void loop() {
  if (Serial.available()) {
    char c = Serial.read();
    if (c == 's' || c == 'S') {
      scanSsids();
    }
  }
}
