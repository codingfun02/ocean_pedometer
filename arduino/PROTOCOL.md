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

- `strokesDelta`: 이번 구간에서 센 스트로크 수(가속도 피크).
- `pathDelta`: Simpson 이중적분으로 구한 **상대 좌표(m)**. 드리프트가 크므로 거리의 주 값은 서버의 `스트로크 × 스트로크 길이`입니다.
- 원시 IMU(50~100Hz)는 올리지 않습니다.

## 3. 세션 종료

`PATCH /api/sessions/:id/end`

```json
{ "endedAt": "2026-06-19T05:32:00.000Z", "tempC": 31.4 }
```

## 4. SOS (사운드 임계 즉시)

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

1. MPU9250 50~100Hz 샘플 → `|a|` 저역 통과 → 피크 + 불응기(0.4s) = 스트로크.
2. 짧은 구간에 Simpson 규칙으로 속도·위치 적분 후 `pathDelta`만 업로드.
3. MPU9250 온도는 칩 온도입니다. 피부 온도는 별도 NTC/DS18B20.
4. 마이크 아날로그 값이 `SOUND_THRESHOLD`를 `SOUND_HOLD_MS` 이상 넘으면 SOS.
