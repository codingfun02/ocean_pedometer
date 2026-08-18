/**
 * 바다 만보기 — Arduino Nano ESP32 (WiFi.h)
 * Nano 33 IoT: WiFi.h 대신 WiFiNINA.h, WiFiClient 동일.
 *
 * 1) secrets 아래 WiFi SSID/비밀번호, 서버 IP를 맞춘다.
 * 2) 서버 .env 의 DEVICE_SECRET 과 DEVICE_SECRET 상수를 맞춘다.
 * 3) MPU9250: SDA/SCL, 사운드: SOUND_PIN 아날로그.
 */

#include <WiFi.h>
#include <HTTPClient.h>
#include <Wire.h>

const char* WIFI_SSID = "YOUR_SSID";
const char* WIFI_PASS = "YOUR_PASS";
const char* SERVER = "http://192.168.0.10:3000";
const char* DEVICE_ID = "OCEAN-PEDO-A7F2";
const char* DEVICE_SECRET = "ocean-proto-secret";

const int SOUND_PIN = 34;
const int SOUND_THRESHOLD = 2800;
const int SOUND_HOLD_MS = 200;
const unsigned long TELEMETRY_MS = 3000;
const float SAMPLE_HZ = 50.0f;
const float PEAK_THRESHOLD = 1.6f; // g, 튜닝
const unsigned long REFRACTORY_MS = 400;

const uint8_t MPU_ADDR = 0x68;

String sessionId;
unsigned long lastTelemetry = 0;
int strokesDelta = 0;
float posX = 0, posY = 0;
float velX = 0, velY = 0;
float lastAx = 0, lastAy = 0, lastAz = 1;
bool rising = false;
unsigned long lastPeakMs = 0;
unsigned long soundStart = 0;
bool sosSent = false;

void mpuWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission();
}

bool mpuBegin() {
  Wire.begin();
  mpuWrite(0x6B, 0x00); // PWR_MGMT_1
  delay(50);
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x75);
  if (Wire.endTransmission(false) != 0) return false;
  Wire.requestFrom(MPU_ADDR, (uint8_t)1);
  return Wire.available();
}

bool readAccelG(float& ax, float& ay, float& az, float& tempC) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(MPU_ADDR, (uint8_t)8) < 8) return false;
  int16_t rax = (Wire.read() << 8) | Wire.read();
  int16_t ray = (Wire.read() << 8) | Wire.read();
  int16_t raz = (Wire.read() << 8) | Wire.read();
  int16_t t = (Wire.read() << 8) | Wire.read();
  ax = rax / 16384.0f;
  ay = ray / 16384.0f;
  az = raz / 16384.0f;
  tempC = t / 333.87f + 21.0f;
  return true;
}

// Simpson 한 스텝: ∫ a dt ≈ (dt/3)*(a_prev + 4*a_mid + a) 대신 dt 사다리꼴로 속도, 다시 위치.
void integrateSimpson(float ax, float ay, float dt) {
  static float prevAx = 0, prevAy = 0, midAx = 0, midAy = 0;
  static int n = 0;
  n++;
  if (n % 2 == 1) {
    midAx = ax;
    midAy = ay;
    return;
  }
  float h = dt * 2;
  float dvx = (h / 6.0f) * (prevAx + 4.0f * midAx + ax) * 9.81f;
  float dvy = (h / 6.0f) * (prevAy + 4.0f * midAy + ay) * 9.81f;
  velX += dvx;
  velY += dvy;
  posX += velX * h;
  posY += velY * h;
  prevAx = ax;
  prevAy = ay;
}

void countStrokePeak(float mag, unsigned long now) {
  if (mag > PEAK_THRESHOLD && !rising && now - lastPeakMs > REFRACTORY_MS) {
    strokesDelta++;
    lastPeakMs = now;
    rising = true;
  }
  if (mag < PEAK_THRESHOLD * 0.8f) rising = false;
}

int httpJson(const char* method, const String& path, const String& body, String& response) {
  HTTPClient http;
  http.begin(String(SERVER) + path);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-Device-Id", DEVICE_ID);
  http.addHeader("X-Device-Secret", DEVICE_SECRET);
  int code = 0;
  if (strcmp(method, "POST") == 0) code = http.POST(body);
  else if (strcmp(method, "PATCH") == 0) code = http.sendRequest("PATCH", body);
  response = http.getString();
  http.end();
  return code;
}

String extractId(const String& json) {
  int i = json.indexOf("\"id\":\"");
  if (i < 0) return "";
  i += 6;
  int j = json.indexOf("\"", i);
  return json.substring(i, j);
}

void startSession() {
  String res;
  int code = httpJson("POST", "/api/sessions",
                      "{\"locationLabel\":\"open water\"}", res);
  sessionId = extractId(res);
  Serial.printf("session start %d id=%s\n", code, sessionId.c_str());
}

void sendTelemetry(float tempC) {
  if (!sessionId.length()) return;
  char buf[320];
  snprintf(buf, sizeof(buf),
           "{\"t\":\"\",\"strokesDelta\":%d,\"headingDeg\":0,\"pathDelta\":[{\"x\":%.2f,\"y\":%.2f}],\"tempC\":%.1f}",
           strokesDelta, posX, posY, tempC);
  String res;
  httpJson("POST", "/api/sessions/" + sessionId + "/telemetry", String(buf), res);
  strokesDelta = 0;
}

void sendSos(float tempC) {
  char buf[240];
  snprintf(buf, sizeof(buf),
           "{\"sessionId\":\"%s\",\"type\":\"sound\",\"tempC\":%.1f,\"message\":\"sound threshold\"}",
           sessionId.c_str(), tempC);
  String res;
  httpJson("POST", "/api/alerts", String(buf), res);
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) {
    delay(400);
    Serial.print(".");
  }
  Serial.println(WiFi.localIP());
  mpuBegin();
  startSession();
}

void loop() {
  float ax, ay, az, tempC = 0;
  if (readAccelG(ax, ay, az, tempC)) {
    float mag = sqrt(ax * ax + ay * ay + az * az);
    countStrokePeak(mag, millis());
    integrateSimpson(ax, ay, 1.0f / SAMPLE_HZ);
    lastAx = ax;
    lastAy = ay;
    lastAz = az;
  }

  int sound = analogRead(SOUND_PIN);
  if (sound > SOUND_THRESHOLD) {
    if (!soundStart) soundStart = millis();
    if (!sosSent && millis() - soundStart >= SOUND_HOLD_MS) {
      sendSos(tempC);
      sosSent = true;
    }
  } else {
    soundStart = 0;
    sosSent = false;
  }

  if (millis() - lastTelemetry >= TELEMETRY_MS) {
    lastTelemetry = millis();
    sendTelemetry(tempC);
  }

  delay(1000.0f / SAMPLE_HZ);
}
