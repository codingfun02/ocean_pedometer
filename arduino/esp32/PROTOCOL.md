# Arduino Nano WiFi HTTP 프로토콜

서버와 **같은 WiFi**에 연결한 뒤 `http://<PC_IP>:3000` 으로 JSON을 보냅니다.
보드: Arduino Nano ESP32 (`WiFi.h`) 또는 Nano 33 IoT (`WiFiNINA.h`).

공통 헤더:

```
Content-Type: application/json
X-Device-Id: OCEAN-PEDO-A7F2
X-Device-Secret: ocean-proto-secret
```

`DEVICE_SECRET`은 서버 `.env`와 같아야 합니다.

## 1. 세션 시작

`POST /api/sessions`

```json
{ "startedAt": "2026-06-19T04:49:42.000Z", "locationLabel": "해운대 해변", "tempC": 31.2 }
```

응답 `id`를 이후 요청에 사용합니다.

## 2. 텔레메트리 (2~5초마다)

`POST /api/sessions/:id/telemetry`

```json
{
  "deviceId": "OCEAN-PEDO-A7F2",
  "t": "2026-06-19T05:10:00.000Z",
  "strokesDelta": 12,
  "headingDeg": 214,
  "pathDelta": [{ "x": 1.2, "y": 0.4 }],
  "tempC": 31.2
}
```

- `strokesDelta`: 이번 구간에서 센 스트로크 수(**az**의 `d(az)/dt` 부호 +→− 극댓값).
- `pathDelta`: Simpson 이중적분으로 구한 **상대 좌표(m)**. 드리프트가 크므로 거리의 주 값은 서버의 `스트로크 × 스트로크 길이`입니다.
- 원시 IMU(50~100Hz)는 올리지 않습니다.

## 3. 세션 종료

`PATCH /api/sessions/:id/end`

```json
{ "endedAt": "2026-06-19T05:32:00.000Z", "tempC": 31.4 }
```

## 4. SOS / 구조 요청

- **sound**: 사운드 임계 즉시
- **hypothermia**: 체온 &lt; 35°C 가 10초 이상
- **inactivity**: 유의미한 동작 없음 30초 이상

`POST /api/alerts`

```json
{
  "sessionId": "<id>",
  "type": "sound",
  "t": "2026-06-19T05:12:00.000Z",
  "tempC": 31.2,
  "message": "사운드 센서 임계 초과"
}
```

서버가 프로필의 비상 연락처로 SMS를 보냅니다. 키가 없으면 목업으로 기록만 남깁니다.

## 보드 측 처리

1. MPU6050 50~100Hz 샘플 → `|a|` 피크 + 불응기(0.4s) = 스트로크. Kris Winer 초기화·캘리브레이션 사용.
2. 짧은 구간에 Simpson 규칙으로 속도·위치 적분 후 `pathDelta`만 업로드.
3. MLX90614 `readObjectTempC()`로 물체/피부 온도(`tempC`)를 올린다. MPU6050과 I2C(SDA/SCL)를 공유한다.
4. 마이크 아날로그 값이 `SOUND_THRESHOLD`를 `SOUND_HOLD_MS` 이상 넘으면 SOS.

---

# Shared BLE protocol (Nano ESP32 ↔ Chrome Web Bluetooth)

Board advertises as **OceanPedo**. Laptop Chrome connects via Web Bluetooth
(`public/ble-bridge.html`); the page parses binary frames and POSTs to localhost
Express (`/api/imu/*`, `/api/sessions/*`, `/api/alerts`).

WiFi HTTP (sections above) remains available when `CONNECTION_METHOD` is `2`.
BLE is used when `CONNECTION_METHOD` is `1` in `imu_logger.ino` / `ocean_pedometer.ino`.

## GATT

| Role | UUID |
|------|------|
| Device name | `OceanPedo` |
| Service | `12345678-1234-1234-1234-123456789abc` |
| TX Notify (board → laptop) | `abcd1234-ab12-cd34-ef56-123456789abc` |
| RX Write (laptop → board) | `abcd1234-ab12-cd34-ef56-123456789abd` |

## Frame header (little-endian)

```
u8  magic = 0x4F ('O')
u8  type
u16 seq
u32 t_ms
…payload…
```

| type | name | payload |
|------|------|---------|
| `0x01` | IMU_SAMPLE | `i16 ax,ay,az` (g×1000), `i16 gx,gy,gz` (°/s×10) |
| `0x02` | IMU_BATCH | `u8 n` + n × (`u8 dt_ms` + 6×i16 as above) |
| `0x10` | TELEM | `u16 strokesDelta`, `i16 headingDeg`, `i16 tempC×10`, `i16 pathX×100`, `i16 pathY×100` |
| `0x11` | SOS | `u8 reason`, `i16 tempC×10` — reason: 0=sound, 1=hypothermia, 2=inactivity |
| `0x20` | STATUS | `u8 flags`, `u8 labelId` |

**STATUS flags:** bit0 = recording

**labelId:** 0=idle, 1=freestyle, 2=backstroke, 3=breaststroke, 4=butterfly

## RX commands (Write / Write Without Response)

| type | payload | meaning |
|------|---------|---------|
| `0x01` | — | record / session start |
| `0x02` | — | record / session end |
| `0x03` | `u8 labelId` | set stroke label |
| `0x04` | — | request STATUS notify |
| `0x10` | — | ACK: CSV recording created on server |
| `0x11` | `u32 LE uploaded` | ACK: samples appended to CSV (running total) |
| `0x12` | `u32 LE sampleCount` | ACK: recording ended, CSV finalized |
| `0x13` | `u8 code` | ACK error (1=start, 2=samples, 3=end) |

## Library

`arduino/libraries/OceanBle` — symlink into sketchbook libraries:

```bash
ln -sf "$(pwd)/arduino/libraries/OceanBle" ~/Documents/Arduino/libraries/OceanBle
```

## Chrome

Use **Chrome or Edge** on macOS/Windows. Open `http://localhost:3000/ble-bridge.html`,
click Connect, select **OceanPedo**.
