/**
 * 바다 만보기 (통합 스케치) — Arduino Nano ESP32
 *
 * ocean_pedometer + imu_logger 를 하나로 합친 단일 스케치.
 *  - 스트로크 카운트 / 경로 적분 / MLX90614 체온 / 소리 SOS / 구조 요청(저체온·무동작)
 *  - IMU 원시 데이터 기록(라벨링) + 업로드 (ML 학습용)
 *
 * #define CONNECTION_METHOD  1 = Bluetooth (BLE) → Chrome /ble-bridge.html
 *                            2 = WiFi HTTP → SERVER
 *
 * WiFi: WIFI_SSID, WIFI_PASS, SERVER + DEVICE_SECRET (.env)
 * BLE:  OceanBle library (symlink arduino/libraries/OceanBle → ~/Documents/Arduino/libraries/OceanBle)
 *
 * Hardware: MPU6050 + MLX90614 (I2C), sound on SOUND_PIN, D4 ↔ GND toggles record on/off
 * Strokes: EMA-smoothed |az| local max + valley prominence (no raw derivative)
 * Library: Adafruit MLX90614
 *
 * Serial: help | status | stroke n | path x y | temp c | sos | session | send
 *         record on | record off | label freestyle|backstroke|breaststroke|butterfly|idle
 */

#define CONNECTION_METHOD 1  // 1=Bluetooth, 2=WiFi

#if CONNECTION_METHOD == 2
#include <WiFi.h>
#include <HTTPClient.h>
#elif CONNECTION_METHOD == 1
#include <OceanBle.h>
#else
#error "CONNECTION_METHOD must be 1 (Bluetooth) or 2 (WiFi)"
#endif

#include <Wire.h>
#include <math.h>
#include <Adafruit_MLX90614.h>

Adafruit_MLX90614 mlx = Adafruit_MLX90614();
bool mlxOk = false;
unsigned long lastTempReadMs = 0;
const unsigned long TEMP_READ_MS = 500;

#if CONNECTION_METHOD == 2
const char* WIFI_SSID = "";
const char* WIFI_PASS = "";
const char* SERVER = "";
#endif
const char* DEVICE_ID = "OCEAN-PEDO-A7F2";
const char* DEVICE_SECRET = "ocean-proto-secret";

// 현장 수집 모드: 부팅하자마자 FIELD_LABEL 로 FIELD_RECORD_SEC 초간 자동 기록
#define FIELD_MODE 0
const char* FIELD_LABEL = "freestyle";
const unsigned long FIELD_RECORD_SEC = 60;

const int SOUND_PIN = A0;
const int SOUND_THRESHOLD = 2000; // scream: analogRead > 2000 (measured)
const int SOUND_HOLD_MS = 200;
const unsigned long TELEMETRY_MS = 1000; // 1초 + 스트로크 시 즉시 전송
const float SAMPLE_HZ = 50.0f;
// BLE IMU notify 스로틀 (50Hz 전부는 스택/Chrome이 드롭 → 그래프 공백)
const unsigned long BLE_IMU_NOTIFY_MS = 50; // ~20 Hz

// 스트로크: EMA 스무딩 + |az| 국소 극값 + 골짜기 대비 prominence (미분 미사용)
const float AZ_EMA_ALPHA = 0.22f;       // 낮을수록 더 부드럽게 (노이즈 억제)
const float PEAK_THRESHOLD = 0.28f;     // g, 스무딩된 |az| 최소 높이
const float MIN_PROMINENCE = 0.20f;     // g, 직전 골짜기 대비 상승폭
const unsigned long REFRACTORY_MS = 700; // ms, 연속 오검출 방지
const unsigned long STROKE_HEARTBEAT_MS = 1000; // STROKE 0 주기 출력

// 구조 요청: 저체온 / 무동작
const float HYPO_TEMP_C = 35.0f;
const unsigned long HYPO_HOLD_MS = 10000;       // 체온 < 35°C 가 10초 이상
const float ACTIVITY_MAG_G = 1.2f;             // |a| 이 이상이면 "동작 중"
const unsigned long INACTIVITY_MS = 30000;     // 동작 없음 30초
const unsigned long RESCUE_ARM_MS = 5000;      // 부팅 후 이 시간 지나야 무동작 감시

// IMU 기록 업로드
const int BATCH_SIZE = 50;
const int JSON_BUF_SIZE = 8192;
const int UPLOAD_RETRIES = 3;

#define RECORD_BTN_PIN D4
const unsigned long BTN_DEBOUNCE_MS = 40;


// --- MPU6050 registers (Kris Winer) ---
#define XGOFFS_TC        0x00
#define YGOFFS_TC        0x01
#define ZGOFFS_TC        0x02
#define SMPLRT_DIV       0x19
#define CONFIG           0x1A
#define GYRO_CONFIG      0x1B
#define ACCEL_CONFIG     0x1C
#define FIFO_EN          0x23
#define INT_PIN_CFG      0x37
#define INT_ENABLE       0x38
#define INT_STATUS       0x3A
#define ACCEL_XOUT_H     0x3B
#define TEMP_OUT_H       0x41
#define GYRO_XOUT_H      0x43
#define SELF_TEST_X      0x0D
#define SELF_TEST_Y      0x0E
#define SELF_TEST_Z      0x0F
#define SELF_TEST_A      0x10
#define XA_OFFSET_H      0x06
#define YA_OFFSET_H      0x08
#define ZA_OFFSET_H      0x0A
#define XA_OFFSET_L_TC   0x07
#define YA_OFFSET_L_TC   0x09
#define ZA_OFFSET_L_TC   0x0B
#define FIFO_COUNTH      0x72
#define FIFO_R_W         0x74
#define I2C_MST_CTRL     0x24
#define USER_CTRL        0x6A
#define PWR_MGMT_1       0x6B
#define PWR_MGMT_2       0x6C
#define WHO_AM_I_MPU6050 0x75

#define MPU6050_ADDRESS 0x68

enum Ascale { AFS_2G = 0, AFS_4G, AFS_8G, AFS_16G };
enum Gscale { GFS_250DPS = 0, GFS_500DPS, GFS_1000DPS, GFS_2000DPS };

int Gscale = GFS_250DPS;
int Ascale = AFS_2G;
float aRes = 2.0f / 32768.0f;
float gRes = 250.0f / 32768.0f;
float gyroBias[3] = {0, 0, 0};
float accelBias[3] = {0, 0, 0};

String sessionId;
unsigned long lastTelemetry = 0;
unsigned long lastBleImuMs = 0;
int strokesDelta = 0;
int strokeTotal = 0;
float posX = 0, posY = 0;
float velX = 0, velY = 0;
bool azStrokeReady = false;
float azEma = 0;
float azEmaPrev = 0;
float azEmaPrev2 = 0;
float azValley = 0; // |az| 최근 골짜기
unsigned long lastPeakMs = 0;
unsigned long lastStrokeHeartbeatMs = 0;
bool strokeThisSecond = false;
unsigned long soundStart = 0;
bool sosSoundSent = false;
float lastTempC = 0;
String serialLine;

unsigned long lowTempSinceMs = 0;
bool rescueHypoSent = false;
unsigned long lastMotionMs = 0;
bool rescueInactiveSent = false;
unsigned long bootMs = 0;

// IMU 기록 상태
bool recording = false;
String currentLabel = "idle";
unsigned long sampleCount = 0;
unsigned long uploadedCount = 0;
#if CONNECTION_METHOD == 1
bool serverCsvReady = false;
#endif

bool btnStable = true;
bool btnLastRaw = true;
unsigned long btnLastChangeMs = 0;

struct Sample {
  unsigned long t;
  float ax, ay, az, gx, gy, gz;
};

#if CONNECTION_METHOD == 2
char jsonBuf[JSON_BUF_SIZE];
bool uploadBusy = false;
bool pendingFlush = false;
String recordingId;
Sample batch[BATCH_SIZE];
int batchLen = 0;
const int LIVE_BATCH = 10;
Sample liveBatch[LIVE_BATCH];
int liveBatchLen = 0;
unsigned long lastLivePostMs = 0;
const unsigned long LIVE_POST_MS = 200;
#endif

void writeByte(uint8_t address, uint8_t subAddress, uint8_t data) {
  Wire.beginTransmission(address);
  Wire.write(subAddress);
  Wire.write(data);
  Wire.endTransmission();
}

uint8_t readByte(uint8_t address, uint8_t subAddress) {
  Wire.beginTransmission(address);
  Wire.write(subAddress);
  Wire.endTransmission(false);
  Wire.requestFrom(address, (uint8_t)1);
  return Wire.read();
}

void readBytes(uint8_t address, uint8_t subAddress, uint8_t count, uint8_t* dest) {
  Wire.beginTransmission(address);
  Wire.write(subAddress);
  Wire.endTransmission(false);
  uint8_t i = 0;
  Wire.requestFrom(address, count);
  while (Wire.available() && i < count) {
    dest[i++] = Wire.read();
  }
}

void getGres() {
  switch (Gscale) {
    case GFS_250DPS:  gRes = 250.0f / 32768.0f; break;
    case GFS_500DPS:  gRes = 500.0f / 32768.0f; break;
    case GFS_1000DPS: gRes = 1000.0f / 32768.0f; break;
    case GFS_2000DPS: gRes = 2000.0f / 32768.0f; break;
  }
}

void getAres() {
  switch (Ascale) {
    case AFS_2G:  aRes = 2.0f / 32768.0f; break;
    case AFS_4G:  aRes = 4.0f / 32768.0f; break;
    case AFS_8G:  aRes = 8.0f / 32768.0f; break;
    case AFS_16G: aRes = 16.0f / 32768.0f; break;
  }
}

void readAccelData(int16_t* destination) {
  uint8_t rawData[6];
  readBytes(MPU6050_ADDRESS, ACCEL_XOUT_H, 6, rawData);
  destination[0] = (int16_t)((rawData[0] << 8) | rawData[1]);
  destination[1] = (int16_t)((rawData[2] << 8) | rawData[3]);
  destination[2] = (int16_t)((rawData[4] << 8) | rawData[5]);
}

void readGyroData(int16_t* destination) {
  uint8_t rawData[6];
  readBytes(MPU6050_ADDRESS, GYRO_XOUT_H, 6, rawData);
  destination[0] = (int16_t)((rawData[0] << 8) | rawData[1]);
  destination[1] = (int16_t)((rawData[2] << 8) | rawData[3]);
  destination[2] = (int16_t)((rawData[4] << 8) | rawData[5]);
}

int16_t readTempData() {
  uint8_t rawData[2];
  readBytes(MPU6050_ADDRESS, TEMP_OUT_H, 2, rawData);
  return (int16_t)((rawData[0] << 8) | rawData[1]);
}

void MPU6050SelfTest(float* destination) {
  uint8_t rawData[4];
  uint8_t selfTest[6];
  float factoryTrim[6];

  writeByte(MPU6050_ADDRESS, ACCEL_CONFIG, 0xF0);
  writeByte(MPU6050_ADDRESS, GYRO_CONFIG, 0xE0);
  delay(250);

  rawData[0] = readByte(MPU6050_ADDRESS, SELF_TEST_X);
  rawData[1] = readByte(MPU6050_ADDRESS, SELF_TEST_Y);
  rawData[2] = readByte(MPU6050_ADDRESS, SELF_TEST_Z);
  rawData[3] = readByte(MPU6050_ADDRESS, SELF_TEST_A);

  selfTest[0] = (rawData[0] >> 3) | ((rawData[3] & 0x30) >> 4);
  selfTest[1] = (rawData[1] >> 3) | ((rawData[3] & 0x0C) >> 2);
  selfTest[2] = (rawData[2] >> 3) | (rawData[3] & 0x03);
  selfTest[3] = rawData[0] & 0x1F;
  selfTest[4] = rawData[1] & 0x1F;
  selfTest[5] = rawData[2] & 0x1F;

  factoryTrim[0] = (4096.0f * 0.34f) * powf((0.92f / 0.34f), (((float)selfTest[0] - 1.0f) / 30.0f));
  factoryTrim[1] = (4096.0f * 0.34f) * powf((0.92f / 0.34f), (((float)selfTest[1] - 1.0f) / 30.0f));
  factoryTrim[2] = (4096.0f * 0.34f) * powf((0.92f / 0.34f), (((float)selfTest[2] - 1.0f) / 30.0f));
  factoryTrim[3] = (25.0f * 131.0f) * powf(1.046f, ((float)selfTest[3] - 1.0f));
  factoryTrim[4] = (-25.0f * 131.0f) * powf(1.046f, ((float)selfTest[4] - 1.0f));
  factoryTrim[5] = (25.0f * 131.0f) * powf(1.046f, ((float)selfTest[5] - 1.0f));

  for (int i = 0; i < 6; i++) {
    destination[i] = 100.0f + 100.0f * ((float)selfTest[i] - factoryTrim[i]) / factoryTrim[i];
  }
}

void calibrateMPU6050(float* destGyroBias, float* destAccelBias) {
  uint8_t data[12];
  uint16_t packet_count, fifo_count;
  int32_t gyro_bias[3] = {0, 0, 0}, accel_bias[3] = {0, 0, 0};
  const uint16_t gyrosensitivity = 131;
  const uint16_t accelsensitivity = 16384;

  writeByte(MPU6050_ADDRESS, PWR_MGMT_1, 0x80);
  delay(100);
  writeByte(MPU6050_ADDRESS, PWR_MGMT_1, 0x01);
  writeByte(MPU6050_ADDRESS, PWR_MGMT_2, 0x00);
  delay(200);

  writeByte(MPU6050_ADDRESS, INT_ENABLE, 0x00);
  writeByte(MPU6050_ADDRESS, FIFO_EN, 0x00);
  writeByte(MPU6050_ADDRESS, PWR_MGMT_1, 0x00);
  writeByte(MPU6050_ADDRESS, I2C_MST_CTRL, 0x00);
  writeByte(MPU6050_ADDRESS, USER_CTRL, 0x00);
  writeByte(MPU6050_ADDRESS, USER_CTRL, 0x0C);
  delay(15);

  writeByte(MPU6050_ADDRESS, CONFIG, 0x01);
  writeByte(MPU6050_ADDRESS, SMPLRT_DIV, 0x00);
  writeByte(MPU6050_ADDRESS, GYRO_CONFIG, 0x00);
  writeByte(MPU6050_ADDRESS, ACCEL_CONFIG, 0x00);

  writeByte(MPU6050_ADDRESS, USER_CTRL, 0x40);
  writeByte(MPU6050_ADDRESS, FIFO_EN, 0x78);
  delay(80);

  writeByte(MPU6050_ADDRESS, FIFO_EN, 0x00);
  readBytes(MPU6050_ADDRESS, FIFO_COUNTH, 2, data);
  fifo_count = ((uint16_t)data[0] << 8) | data[1];
  packet_count = fifo_count / 12;

  for (uint16_t ii = 0; ii < packet_count; ii++) {
    int16_t accel_temp[3] = {0, 0, 0}, gyro_temp[3] = {0, 0, 0};
    readBytes(MPU6050_ADDRESS, FIFO_R_W, 12, data);
    accel_temp[0] = (int16_t)(((int16_t)data[0] << 8) | data[1]);
    accel_temp[1] = (int16_t)(((int16_t)data[2] << 8) | data[3]);
    accel_temp[2] = (int16_t)(((int16_t)data[4] << 8) | data[5]);
    gyro_temp[0] = (int16_t)(((int16_t)data[6] << 8) | data[7]);
    gyro_temp[1] = (int16_t)(((int16_t)data[8] << 8) | data[9]);
    gyro_temp[2] = (int16_t)(((int16_t)data[10] << 8) | data[11]);

    accel_bias[0] += accel_temp[0];
    accel_bias[1] += accel_temp[1];
    accel_bias[2] += accel_temp[2];
    gyro_bias[0] += gyro_temp[0];
    gyro_bias[1] += gyro_temp[1];
    gyro_bias[2] += gyro_temp[2];
  }

  if (packet_count > 0) {
    accel_bias[0] /= (int32_t)packet_count;
    accel_bias[1] /= (int32_t)packet_count;
    accel_bias[2] /= (int32_t)packet_count;
    gyro_bias[0] /= (int32_t)packet_count;
    gyro_bias[1] /= (int32_t)packet_count;
    gyro_bias[2] /= (int32_t)packet_count;
  }

  if (accel_bias[2] > 0L) accel_bias[2] -= accelsensitivity;
  else accel_bias[2] += accelsensitivity;

  destGyroBias[0] = (float)gyro_bias[0] / gyrosensitivity;
  destGyroBias[1] = (float)gyro_bias[1] / gyrosensitivity;
  destGyroBias[2] = (float)gyro_bias[2] / gyrosensitivity;
  destAccelBias[0] = (float)accel_bias[0] / accelsensitivity;
  destAccelBias[1] = (float)accel_bias[1] / accelsensitivity;
  destAccelBias[2] = (float)accel_bias[2] / accelsensitivity;
}

void initMPU6050() {
  writeByte(MPU6050_ADDRESS, PWR_MGMT_1, 0x01);
  writeByte(MPU6050_ADDRESS, CONFIG, 0x03);
  writeByte(MPU6050_ADDRESS, SMPLRT_DIV, 0x04);

  uint8_t c = readByte(MPU6050_ADDRESS, GYRO_CONFIG);
  writeByte(MPU6050_ADDRESS, GYRO_CONFIG, (c & ~0xE0 & ~0x18) | (Gscale << 3));

  c = readByte(MPU6050_ADDRESS, ACCEL_CONFIG);
  writeByte(MPU6050_ADDRESS, ACCEL_CONFIG, (c & ~0xE0 & ~0x18) | (Ascale << 3));

  writeByte(MPU6050_ADDRESS, INT_PIN_CFG, 0x02);
  writeByte(MPU6050_ADDRESS, INT_ENABLE, 0x01);
}

bool mpu6050Begin() {
  Wire.begin();
  delay(100);

  uint8_t who = readByte(MPU6050_ADDRESS, WHO_AM_I_MPU6050);
  Serial.printf("MPU6050 WHO_AM_I = 0x%02X\n", who);
  if (who != 0x68) return false;

  float selfTest[6];
  MPU6050SelfTest(selfTest);
  Serial.printf("self-test ax/ay/az/gx/gy/gz: %.1f %.1f %.1f %.1f %.1f %.1f\n",
                selfTest[0], selfTest[1], selfTest[2], selfTest[3], selfTest[4], selfTest[5]);

  calibrateMPU6050(gyroBias, accelBias);
  Serial.printf("accel bias g: %.3f %.3f %.3f\n", accelBias[0], accelBias[1], accelBias[2]);

  initMPU6050();
  getAres();
  getGres();
  return true;
}

bool readImu(float& ax, float& ay, float& az, float& gx, float& gy, float& gz) {
  readByte(MPU6050_ADDRESS, INT_STATUS); // 인터럽트 플래그 클리어

  int16_t accelCount[3], gyroCount[3];
  readAccelData(accelCount);
  readGyroData(gyroCount);

  ax = (float)accelCount[0] * aRes - accelBias[0];
  ay = (float)accelCount[1] * aRes - accelBias[1];
  az = (float)accelCount[2] * aRes - accelBias[2];
  gx = (float)gyroCount[0] * gRes - gyroBias[0];
  gy = (float)gyroCount[1] * gRes - gyroBias[1];
  gz = (float)gyroCount[2] * gRes - gyroBias[2];
  return true;
}

void updateObjectTemp() {
  if (!mlxOk) return;
  if (millis() - lastTempReadMs < TEMP_READ_MS) return;
  lastTempReadMs = millis();
  float t = mlx.readObjectTempC();
  if (isnan(t)) return;
  lastTempC = t;
  Serial.print(F("Object : "));
  Serial.println(t);
}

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
  velX *= 0.98f;
  velY *= 0.98f;
  posX += velX * h;
  posY += velY * h;
  prevAx = ax;
  prevAy = ay;
}

#if CONNECTION_METHOD == 2
int httpJsonBody(const char* method, const String& path, const char* body, size_t bodyLen,
                 String& response) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(F("WiFi down - skip HTTP"));
    return -1;
  }
  if (!strlen(SERVER)) {
    Serial.println(F("SERVER empty"));
    return -1;
  }

  WiFiClient client;
  HTTPClient http;
  http.setTimeout(8000);
  http.setReuse(false);
  String url = String(SERVER) + path;
  if (!http.begin(client, url)) {
    Serial.println(F("HTTP begin failed"));
    return -1;
  }
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Connection", "close");
  http.addHeader("X-Device-Id", DEVICE_ID);
  http.addHeader("X-Device-Secret", DEVICE_SECRET);

  int code = -1;
  if (strcmp(method, "POST") == 0) code = http.POST((uint8_t*)body, bodyLen);
  else if (strcmp(method, "PATCH") == 0) code = http.sendRequest("PATCH", (uint8_t*)body, bodyLen);

  if (code > 0) {
    response = http.getString();
  } else {
    response = "";
    Serial.printf("HTTP %s %s -> %d %s (WiFi %d dBm)\n",
                  method, path.c_str(), code,
                  http.errorToString(code).c_str(),
                  WiFi.RSSI());
  }
  http.end();
  return code;
}
#endif

int httpJson(const char* method, const String& path, const String& body, String& response) {
#if CONNECTION_METHOD != 2
  (void)method; (void)path; (void)body; (void)response;
  return -1;
#else
  return httpJsonBody(method, path, body.c_str(), body.length(), response);
#endif
}

String extractId(const String& json) {
  int i = json.indexOf("\"id\":\"");
  if (i < 0) i = json.indexOf("\"id\": \"");
  if (i < 0) return "";
  i = json.indexOf(':', i) + 1;
  while (i < (int)json.length() && (json[i] == ' ' || json[i] == '\"')) i++;
  int j = json.indexOf('\"', i);
  if (j < 0) return "";
  return json.substring(i, j);
}

bool startSession() {
#if CONNECTION_METHOD == 1
  // Browser ble-bridge creates the HTTP session; board just needs a BLE client.
  if (!oceanBle.connected()) {
    Serial.println(F("BLE: wait for Chrome /ble-bridge.html connect"));
    return false;
  }
  if (!sessionId.length()) sessionId = "ble";
  Serial.println(F("BLE session ready (bridge owns HTTP session)"));
  return true;
#else
  if (!strlen(SERVER)) {
    Serial.println(F("SERVER is empty - set http://<PC_IP>:3000 in sketch"));
    return false;
  }
  String res;
  int code = httpJson("POST", "/api/sessions",
                      "{\"locationLabel\":\"open water\"}", res);
  sessionId = extractId(res);
  Serial.printf("session start HTTP %d id=%s\n", code, sessionId.c_str());
  if (!sessionId.length()) {
    Serial.print(F("response: "));
    if (res.length()) Serial.println(res);
    else Serial.println(F("(empty - check SERVER IP, WiFi, npm start)"));
  }
  return sessionId.length() > 0;
#endif
}

void sendTelemetry(float tempC) {
  lastTempC = tempC;

  const float PATH_LIM = 80.0f;
  if (posX > PATH_LIM || posX < -PATH_LIM || posY > PATH_LIM || posY < -PATH_LIM) {
    posX = 0;
    posY = 0;
    velX = 0;
    velY = 0;
  }

#if CONNECTION_METHOD == 1
  if (!oceanBle.connected()) {
    Serial.println(F("BLE: no client - skip telem"));
    return;
  }
  bool ok = oceanBle.notifyTelem((uint16_t)strokesDelta, 0, tempC, posX, posY);
  if (strokesDelta > 0) {
    Serial.printf("STROKE telem sent %d ok=%d\n", strokesDelta, ok);
  }
  if (ok) strokesDelta = 0;
#else
  if (!sessionId.length()) {
    Serial.println("no session - cannot send");
    return;
  }

  char buf[320];
  snprintf(buf, sizeof(buf),
           "{\"t\":\"\",\"strokesDelta\":%d,\"headingDeg\":0,\"pathDelta\":[{\"x\":%.2f,\"y\":%.2f}],\"tempC\":%.1f}",
           strokesDelta, posX, posY, tempC);
  String res;
  int code = httpJson("POST", "/api/sessions/" + sessionId + "/telemetry", String(buf), res);
  if (code < 0) {
    delay(300);
    code = httpJson("POST", "/api/sessions/" + sessionId + "/telemetry", String(buf), res);
  }
  if (strokesDelta > 0) {
    Serial.printf("STROKE telem sent %d HTTP %d\n", strokesDelta, code);
  }
  if (code > 0) strokesDelta = 0;
#endif
}

void sendAlert(const char* type, const char* /*message*/, float tempC, uint8_t bleReason) {
#if CONNECTION_METHOD == 1
  bool ok = oceanBle.notifySos(bleReason, tempC);
  Serial.printf("BLE alert type=%s ok=%d reason=%u temp=%.1f\n", type, ok, bleReason, tempC);
#else
  char buf[240];
  snprintf(buf, sizeof(buf),
           "{\"sessionId\":\"%s\",\"type\":\"%s\",\"tempC\":%.1f}",
           sessionId.c_str(), type, tempC);
  String res;
  int code = httpJson("POST", "/api/alerts", String(buf), res);
  Serial.printf("alert %s HTTP %d temp=%.1f\n", type, code, tempC);
#endif
}

void sendSos(float tempC) {
  sendAlert("sound", "sound threshold", tempC, 0);
}

void noteMotion(unsigned long now) {
  lastMotionMs = now;
  if (rescueInactiveSent) {
    rescueInactiveSent = false;
    Serial.println(F("motion resumed — inactivity alert re-armed"));
  }
}

void checkRescueConditions(float mag, float tempC, unsigned long now) {
  if (mag >= ACTIVITY_MAG_G) noteMotion(now);

  // Hypothermia: object temp stays below 35°C for 10s (ignore 0 / not ready)
  if (tempC > 0.5f && tempC < HYPO_TEMP_C) {
    if (!lowTempSinceMs) lowTempSinceMs = now;
    if (!rescueHypoSent && now - lowTempSinceMs >= HYPO_HOLD_MS) {
      sendAlert("hypothermia", "body temp below 35C for 10s", tempC, 1);
      rescueHypoSent = true;
    }
  } else {
    if (lowTempSinceMs) lowTempSinceMs = 0;
    if (rescueHypoSent && tempC >= HYPO_TEMP_C) {
      rescueHypoSent = false;
      Serial.println(F("temp recovered — hypothermia alert re-armed"));
    }
  }

  // Inactivity: no significant motion for 30s (after arming delay)
  if (now - bootMs < RESCUE_ARM_MS) return;
  if (!lastMotionMs) lastMotionMs = now;
  if (!rescueInactiveSent && now - lastMotionMs >= INACTIVITY_MS) {
    sendAlert("inactivity", "no motion for 30s", tempC, 2);
    rescueInactiveSent = true;
  }
}

// EMA(|az|) 3점 국소 극값 + 골짜기 대비 prominence — 둥근/노이즈 신호에 미분보다 안정적
void countStrokePeakAz(float az, unsigned long now) {
  if (!azStrokeReady) {
    azEma = az;
    azEmaPrev = az;
    azEmaPrev2 = az;
    azValley = fabsf(az);
    azStrokeReady = true;
    return;
  }

  azEma = AZ_EMA_ALPHA * az + (1.0f - AZ_EMA_ALPHA) * azEma;

  const float a0 = fabsf(azEmaPrev2);
  const float a1 = fabsf(azEmaPrev);
  const float a2 = fabsf(azEma);

  // 골짜기: 최근 저점 추적 (둥근 피크용 prominence)
  if (a1 < a0 && a1 <= a2) {
    azValley = a1;
  } else if (a2 < azValley) {
    azValley = a2;
  }

  const bool localMax = (a1 > a0) && (a1 >= a2);
  const float prominence = a1 - azValley;

  if (localMax && a1 >= PEAK_THRESHOLD && prominence >= MIN_PROMINENCE &&
      now - lastPeakMs > REFRACTORY_MS) {
    strokesDelta++;
    strokeTotal++;
    lastPeakMs = now;
    strokeThisSecond = true;
    azValley = a1; // 다음 스트로크는 다시 내려갔다가 올라와야 함
    noteMotion(now);
    Serial.printf("STROKE 1  |az|=%.2fg  prom=%.2fg  total=%d\n", a1, prominence, strokeTotal);
    // 거의 실시간: 스트로크 감지 즉시 TELEM → Bridge/서버 → 대시보드
    lastTelemetry = now;
    sendTelemetry(lastTempC);
  }

  azEmaPrev2 = azEmaPrev;
  azEmaPrev = azEma;

  if (now - lastStrokeHeartbeatMs >= STROKE_HEARTBEAT_MS) {
    lastStrokeHeartbeatMs = now;
    if (!strokeThisSecond) {
      Serial.println(F("STROKE 0"));
    }
    strokeThisSecond = false;
  }
}

#if CONNECTION_METHOD == 2

bool startRemoteRecording() {
  if (!strlen(SERVER)) {
    Serial.println(F("SERVER not set - serial CSV only"));
    return false;
  }
  String body = String("{\"label\":\"") + currentLabel + "\"}";
  String res;
  int code = httpJson("POST", "/api/imu/recordings", body, res);
  recordingId = extractId(res);
  Serial.printf("upload session HTTP %d id=%s\n", code, recordingId.c_str());
  if (!recordingId.length() && res.length()) Serial.println(res);
  return recordingId.length() > 0;
}

bool flushBatch() {
  if (!batchLen || !recordingId.length()) return true;
  int pos = snprintf(jsonBuf, JSON_BUF_SIZE, "{\"samples\":[");
  if (pos < 0 || pos >= JSON_BUF_SIZE - 64) return false;
  for (int i = 0; i < batchLen; i++) {
    int n = snprintf(
      jsonBuf + pos, JSON_BUF_SIZE - pos,
      "%s{\"t\":%lu,\"ax\":%.4f,\"ay\":%.4f,\"az\":%.4f,"
      "\"gx\":%.2f,\"gy\":%.2f,\"gz\":%.2f,\"label\":\"%s\"}",
      i ? "," : "",
      batch[i].t, batch[i].ax, batch[i].ay, batch[i].az,
      batch[i].gx, batch[i].gy, batch[i].gz, currentLabel.c_str());
    if (n < 0 || pos + n >= JSON_BUF_SIZE - 4) return false;
    pos += n;
  }
  jsonBuf[pos++] = ']';
  jsonBuf[pos++] = '}';
  jsonBuf[pos] = '\0';
  for (int attempt = 1; attempt <= UPLOAD_RETRIES; attempt++) {
    String res;
    int code = httpJsonBody("POST", "/api/imu/recordings/" + recordingId + "/samples",
                            jsonBuf, (size_t)pos, res);
    if (code == 200) {
      uploadedCount += batchLen;
      Serial.printf("uploaded +%d (total %lu)\n", batchLen, uploadedCount);
      batchLen = 0;
      return true;
    }
    Serial.printf("upload batch failed %d (try %d/%d)\n", code, attempt, UPLOAD_RETRIES);
    delay(200);
  }
  return false;
}

void requestFlush() {
  if (batchLen > 0) pendingFlush = true;
}

void serviceUpload() {
  if (!pendingFlush || uploadBusy || !recordingId.length()) return;
  uploadBusy = true;
  pendingFlush = false;
  flushBatch();
  uploadBusy = false;
  if (batchLen > 0) pendingFlush = true;
}

void endRemoteRecording() {
  if (!recordingId.length()) return;
  pendingFlush = true;
  serviceUpload();
  for (int i = 0; batchLen > 0 && i < UPLOAD_RETRIES; i++) serviceUpload();
  String res;
  int code = httpJson("PATCH", "/api/imu/recordings/" + recordingId + "/end", "{}", res);
  Serial.printf("recording end HTTP %d local=%lu uploaded=%lu\n", code, sampleCount, uploadedCount);
  recordingId = "";
  uploadedCount = 0;
}

bool flushLiveBatch() {
  if (!liveBatchLen || !strlen(SERVER) || WiFi.status() != WL_CONNECTED) {
    liveBatchLen = 0;
    return false;
  }
  size_t n = 0;
  n += snprintf(jsonBuf + n, JSON_BUF_SIZE - n, "{\"samples\":[");
  for (int i = 0; i < liveBatchLen; i++) {
    Sample& s = liveBatch[i];
    int wrote = snprintf(jsonBuf + n, JSON_BUF_SIZE - n,
                         "%s{\"t\":%lu,\"ax\":%.4f,\"ay\":%.4f,\"az\":%.4f}",
                         i ? "," : "", s.t, s.ax, s.ay, s.az);
    if (wrote < 0 || (size_t)wrote >= JSON_BUF_SIZE - n) {
      liveBatchLen = 0;
      return false;
    }
    n += (size_t)wrote;
  }
  n += snprintf(jsonBuf + n, JSON_BUF_SIZE - n, "]}");
  String res;
  int code = httpJsonBody("POST", "/api/imu/live", jsonBuf, n, res);
  liveBatchLen = 0;
  lastLivePostMs = millis();
  return code >= 200 && code < 300;
}

void queueLiveSample(unsigned long t, float ax, float ay, float az) {
  if (!strlen(SERVER)) return;
  if (liveBatchLen < LIVE_BATCH) liveBatch[liveBatchLen++] = {t, ax, ay, az, 0, 0, 0};
  if (liveBatchLen >= LIVE_BATCH || millis() - lastLivePostMs >= LIVE_POST_MS) flushLiveBatch();
}

#endif  // CONNECTION_METHOD == 2 IMU upload helpers

#if CONNECTION_METHOD == 1
void publishBleStatus() {
  uint8_t flags = recording ? OCEAN_BLE_FLAG_RECORDING : 0;
  oceanBle.notifyStatus(flags, OceanBle::labelIdFromName(currentLabel.c_str()));
}
#endif

void printStatus() {
#if CONNECTION_METHOD == 2
  Serial.printf("conn=WiFi recording=%s label=%s local=%lu uploaded=%lu pending=%d "
                "strokes=%d total=%d id=%s\n",
                recording ? "ON" : "OFF", currentLabel.c_str(), sampleCount, uploadedCount,
                batchLen, strokesDelta, strokeTotal,
                recordingId.length() ? recordingId.c_str() : "(none)");
#else
  Serial.printf("conn=BLE recording=%s label=%s local=%lu uploaded=%lu strokes=%d total=%d "
                "csv=%s ble=%s\n",
                recording ? "ON" : "OFF", currentLabel.c_str(), sampleCount, uploadedCount,
                strokesDelta, strokeTotal, serverCsvReady ? "server-ok" : "waiting-bridge",
                oceanBle.connected() ? "connected" : "waiting");
#endif
  Serial.printf("temp=%.1fC path=(%.2f, %.2f) session=%s\n", lastTempC, posX, posY,
                sessionId.length() ? sessionId.c_str() : "(none)");
}

void startRecording() {
  if (recording) {
    Serial.println(F("already recording"));
    return;
  }
  recording = true;
  sampleCount = 0;
  uploadedCount = 0;
#if CONNECTION_METHOD == 2
  batchLen = 0;
  pendingFlush = false;
  uploadBusy = false;
  startRemoteRecording();
  Serial.println(F("recording ON"));
#else
  serverCsvReady = false;
  publishBleStatus();
  Serial.println(F("recording ON — waiting for bridge CSV ACK"));
#endif
}

void stopRecording() {
  if (!recording) {
    Serial.println(F("not recording"));
    return;
  }
  recording = false;
#if CONNECTION_METHOD == 2
  endRemoteRecording();
  Serial.println(F("recording OFF"));
#else
  publishBleStatus();
  Serial.println(F("recording OFF — waiting for bridge end ACK"));
#endif
  printStatus();
}

void toggleRecording() {
  if (recording) stopRecording();
  else startRecording();
}

bool setLabel(const String& raw) {
  if (raw == "freestyle" || raw == "backstroke" || raw == "breaststroke" ||
      raw == "butterfly" || raw == "idle") {
    currentLabel = raw;
    Serial.print(F("label -> "));
    Serial.println(currentLabel);
#if CONNECTION_METHOD == 1
    publishBleStatus();
#endif
    return true;
  }
  return false;
}

#if CONNECTION_METHOD == 1
static uint32_t readU32le(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}

void onBleCmd(uint8_t type, const uint8_t* payload, size_t len) {
  if (type == OCEAN_BLE_CMD_RECORD_ON) {
    startRecording();
    startSession();
    return;
  }
  if (type == OCEAN_BLE_CMD_RECORD_OFF) {
    stopRecording();
    return;
  }
  if (type == OCEAN_BLE_CMD_SET_LABEL && len >= 1) {
    setLabel(String(OceanBle::labelNameFromId(payload[0])));
    return;
  }
  if (type == OCEAN_BLE_CMD_PING) {
    publishBleStatus();
    if (!sessionId.length()) startSession();
    return;
  }
  if (type == OCEAN_BLE_CMD_ACK_RECORD_START) {
    serverCsvReady = true;
    Serial.println(F("CSV OK: server recording started (bridge)"));
    printStatus();
    return;
  }
  if (type == OCEAN_BLE_CMD_ACK_SAMPLES && len >= 4) {
    uploadedCount = readU32le(payload);
    serverCsvReady = true;
    Serial.printf("CSV OK: uploaded=%lu (local=%lu)\n", uploadedCount, sampleCount);
    return;
  }
  if (type == OCEAN_BLE_CMD_ACK_RECORD_END && len >= 4) {
    uploadedCount = readU32le(payload);
    serverCsvReady = false;
    Serial.printf("CSV OK: recording end sampleCount=%lu local=%lu\n", uploadedCount,
                  sampleCount);
    Serial.println(F("download: /imu-data.html or ml/data/raw/*.csv"));
    printStatus();
    return;
  }
  if (type == OCEAN_BLE_CMD_ACK_ERROR && len >= 1) {
    uint8_t code = payload[0];
    const char* why = "unknown";
    if (code == 1) why = "start";
    else if (code == 2) why = "samples";
    else if (code == 3) why = "end";
    Serial.printf("CSV FAIL: bridge %s error (code=%u)\n", why, code);
    return;
  }
}
#endif

void logSample(unsigned long t, float ax, float ay, float az, float gx, float gy, float gz) {
#if CONNECTION_METHOD == 2
  queueLiveSample(t, ax, ay, az);
  if (recordingId.length()) {
    batch[batchLen++] = {t, ax, ay, az, gx, gy, gz};
    if (batchLen >= BATCH_SIZE) requestFlush();
  }
#else
  if (t - lastBleImuMs >= BLE_IMU_NOTIFY_MS) {
    lastBleImuMs = t;
    oceanBle.notifyImuSample(t, ax, ay, az, gx, gy, gz);
  }
#endif
  sampleCount++;
}

#if CONNECTION_METHOD == 1
void maybeNotifyImuLive(unsigned long t, float ax, float ay, float az, float gx, float gy,
                        float gz) {
  if (!oceanBle.connected()) return;
  if (t - lastBleImuMs < BLE_IMU_NOTIFY_MS) return;
  lastBleImuMs = t;
  oceanBle.notifyImuSample(t, ax, ay, az, gx, gy, gz);
}
#endif

void printHelp() {
  Serial.println(F("--- ocean pedometer (pedometer + imu logger) ---"));
#if CONNECTION_METHOD == 2
  Serial.println(F("CONNECTION_METHOD=2 WiFi"));
  Serial.println(F("Live: http://<PC_IP>:3000/imu-live.html"));
#else
  Serial.println(F("CONNECTION_METHOD=1 BLE"));
  Serial.println(F("Bridge: http://localhost:3000/ble-bridge.html"));
  Serial.println(F("CSV: bridge saves to server; Serial shows CSV OK ACKs"));
  Serial.println(F("Serial: STROKE 1 = detected, STROKE 0 = idle (1s)"));
#endif
  Serial.println(F("help / status"));
  Serial.println(F("stroke <n>     e.g. stroke 10"));
  Serial.println(F("path <x> <y>   e.g. path 1.5 0.8"));
  Serial.println(F("temp <c>       e.g. temp 31.2"));
  Serial.println(F("sos"));
  Serial.println(F("session       - retry session start"));
  Serial.println(F("send"));
  Serial.println(F("record on / record off"));
  Serial.println(F("label freestyle|backstroke|breaststroke|butterfly|idle"));
  Serial.println(F("D4: toggle record"));
  Serial.println(F("-----------------------------------------------"));
}

void handleSerialCommand(String line) {
  line.trim();
  if (!line.length()) return;
  String lower = line;
  lower.toLowerCase();

  if (lower == "help") {
    printHelp();
    return;
  }
  if (lower == "status") {
    printStatus();
    return;
  }
  if (lower == "send") {
    sendTelemetry(lastTempC);
    return;
  }
  if (lower == "session") {
    if (startSession()) Serial.println(F("session OK"));
    else Serial.println(F("session FAILED - see messages above"));
    return;
  }
  if (lower == "sos") {
    sendSos(lastTempC);
    return;
  }
  if (lower == "record on") {
    startRecording();
    return;
  }
  if (lower == "record off") {
    stopRecording();
    return;
  }
  if (lower.startsWith("label ")) {
    if (setLabel(lower.substring(6))) return;
    Serial.println(F("usage: label freestyle|backstroke|breaststroke|butterfly|idle"));
    return;
  }
  if (lower.startsWith("stroke ")) {
    int n = lower.substring(7).toInt();
    if (n <= 0) {
      Serial.println(F("usage: stroke <positive int>"));
      return;
    }
    strokesDelta += n;
    strokeTotal += n;
    Serial.printf("queued strokesDelta=%d\n", strokesDelta);
    sendTelemetry(lastTempC);
    return;
  }
  if (lower.startsWith("path ")) {
    float x = 0, y = 0;
    if (sscanf(lower.c_str() + 5, "%f %f", &x, &y) != 2) {
      Serial.println(F("usage: path <x> <y>"));
      return;
    }
    posX = x;
    posY = y;
    Serial.printf("path set to (%.2f, %.2f)\n", posX, posY);
    sendTelemetry(lastTempC);
    return;
  }
  if (lower.startsWith("temp ")) {
    float t = lower.substring(5).toFloat();
    lastTempC = t;
    Serial.printf("temp set to %.1f\n", lastTempC);
    sendTelemetry(lastTempC);
    return;
  }

  Serial.print(F("unknown: "));
  Serial.println(line);
  printHelp();
}

void pollSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      handleSerialCommand(serialLine);
      serialLine = "";
    } else {
      serialLine += c;
      if (serialLine.length() > 80) serialLine = "";
    }
  }
}

void pollRecordButton() {
  bool raw = digitalRead(RECORD_BTN_PIN);
  unsigned long now = millis();
  if (raw != btnLastRaw) {
    btnLastRaw = raw;
    btnLastChangeMs = now;
  }
  if ((now - btnLastChangeMs) < BTN_DEBOUNCE_MS) return;
  if (raw == btnStable) return;
  btnStable = raw;
  if (raw == LOW) {
    Serial.println(F("D4 press -> toggle record"));
    toggleRecording();
  }
}

void waitForSerial(unsigned long timeoutMs) {
  Serial.begin(115200);
  unsigned long start = millis();
  while (!Serial && (millis() - start) < timeoutMs) {
    delay(10);
  }
  delay(200);
}

void warnEmptyNetworkConfig() {
#if CONNECTION_METHOD != 2
  return;
#else
  bool missing = false;
  if (!strlen(WIFI_SSID)) {
    Serial.println(F("WARN: WIFI_SSID is empty"));
    missing = true;
  }
  if (!strlen(WIFI_PASS)) {
    Serial.println(F("WARN: WIFI_PASS is empty"));
    missing = true;
  }
  if (!strlen(SERVER)) {
    Serial.println(F("WARN: SERVER is empty (use http://<PC_IP>:3000)"));
    missing = true;
  }
  if (!missing) return;

  Serial.println(F("Fill WIFI_SSID / WIFI_PASS / SERVER in sketch, then re-upload."));
  Serial.println(F("HALT: network config incomplete — stopping."));
  Serial.flush();
  while (true) {
    Serial.println(F("HALT: set WIFI_SSID / WIFI_PASS / SERVER and re-upload"));
    Serial.flush();
    delay(2000);
  }
#endif
}

void setup() {
  waitForSerial(3000);
  Serial.println();
  Serial.printf("=== ocean_pedometer boot (CONNECTION_METHOD=%d) ===\n", CONNECTION_METHOD);
  Serial.flush();
  analogReadResolution(12);
  bootMs = millis();
  lastMotionMs = bootMs;

  pinMode(RECORD_BTN_PIN, INPUT_PULLUP);
  btnStable = digitalRead(RECORD_BTN_PIN);
  btnLastRaw = btnStable;
  btnLastChangeMs = millis();

#if CONNECTION_METHOD == 2
  warnEmptyNetworkConfig();
  Serial.print(F("Connecting WiFi SSID="));
  Serial.println(WIFI_SSID);
  Serial.flush();
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) {
    delay(400);
    Serial.print(".");
    Serial.flush();
  }
  Serial.println();
  Serial.print(F("WiFi IP: "));
  Serial.println(WiFi.localIP());
  Serial.print(F("SERVER: "));
  Serial.println(SERVER);
  Serial.flush();
#else
  oceanBle.begin(onBleCmd);
#endif

  if (!mpu6050Begin()) {
    Serial.println(F("MPU6050 init failed - check wiring"));
    while (true) delay(1000);
  }
  Serial.println(F("MPU6050 ready"));

  Wire.begin();
  delay(100);
  mlxOk = mlx.begin(0x5A, &Wire);
  if (mlxOk) {
    Serial.println(F("MLX90614 ready"));
    Serial.print(F("Object : "));
    Serial.println(mlx.readObjectTempC());
    lastTempC = mlx.readObjectTempC();
    lastTempReadMs = millis();
  } else {
    Serial.println(F("MLX90614 not found - temp stays 0 until 'temp' command"));
  }

#if CONNECTION_METHOD == 2
  for (int i = 0; i < 3 && !startSession(); i++) {
    Serial.printf("retry session %d/3...\n", i + 1);
    delay(2000);
  }
  if (!sessionId.length()) {
    Serial.println(F("No session - type 'session' after fixing SERVER, or check server"));
  }
#else
  Serial.println(F("BLE: open http://localhost:3000/ble-bridge.html and Connect"));
  publishBleStatus();
#endif
  printHelp();

#if FIELD_MODE
  setLabel(String(FIELD_LABEL));
  startRecording();
  Serial.printf("FIELD_MODE: recording %s for %lus\n", FIELD_LABEL, FIELD_RECORD_SEC);
#endif
}

void loop() {
  pollSerial();
  pollRecordButton();

#if CONNECTION_METHOD == 1
  oceanBle.loop();
  if (!sessionId.length() && oceanBle.connected()) startSession();
#else
  serviceUpload();
#endif

#if FIELD_MODE
  if (recording && FIELD_RECORD_SEC > 0 &&
      sampleCount >= FIELD_RECORD_SEC * (unsigned long)SAMPLE_HZ) {
    stopRecording();
    Serial.println(F("FIELD_MODE: auto stop"));
  }
#endif

  updateObjectTemp();

  float ax, ay, az, gx, gy, gz;
  float mag = 0;
  if (readImu(ax, ay, az, gx, gy, gz)) {
    unsigned long now = millis();
    mag = sqrt(ax * ax + ay * ay + az * az);
    // 스트로크 감지는 연결/기록 상태와 무관하게 항상 실행 (Serial 확인용)
    countStrokePeakAz(az, now);
    integrateSimpson(ax, ay, 1.0f / SAMPLE_HZ);

    if (recording) {
      logSample(now, ax, ay, az, gx, gy, gz);
    } else {
#if CONNECTION_METHOD == 1
      maybeNotifyImuLive(now, ax, ay, az, gx, gy, gz);
#else
      queueLiveSample(now, ax, ay, az);
#endif
    }
  }

  checkRescueConditions(mag, lastTempC, millis());

  int sound = analogRead(SOUND_PIN);
  if (sound > SOUND_THRESHOLD) {
    if (!soundStart) soundStart = millis();
    if (!sosSoundSent && millis() - soundStart >= SOUND_HOLD_MS) {
      sendSos(lastTempC);
      sosSoundSent = true;
    }
  } else {
    soundStart = 0;
    sosSoundSent = false;
  }

  if (millis() - lastTelemetry >= TELEMETRY_MS) {
    lastTelemetry = millis();
    sendTelemetry(lastTempC);
  }

  delay(1000.0f / SAMPLE_HZ);
}
