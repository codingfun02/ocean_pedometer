# 바다 만보기 대시보드

Arduino Uno + HC-06에서 Bluetooth SPP로 올린 수영 세션을 Node.js + MongoDB 대시보드에서 보고, 사운드·저체온·무동작 구조 요청 시 가족과 웹 앱에 알림을 보냅니다.

**이전 보드:** Nano+HC-06은 git `main`에 커밋되어 있고, Nano ESP32(WiFi/BLE)는 [`arduino/esp32/`](arduino/esp32/) 에 있습니다.

## 실행

이 컴퓨터에서 서버를 돌립니다. MongoDB는 Atlas(`atlas-credentials.env`)를 사용합니다.

```bash
npm install
npm start
```

브라우저: [http://localhost:3000](http://localhost:3000)

연결 문자열은 **`atlas-credentials.env`의 `MONGODB_URI`** 에 넣습니다. 사용자 이름·비밀번호는 같은 파일의 `MONGODB_USERNAME`, `MONGODB_PASSWORD`입니다. 이 파일은 Git에 올리지 않습니다.

아두이노는 **HC-06**으로 노트북과 붙고, Chrome [`/serial-bridge.html`](http://localhost:3000/serial-bridge.html)이 프레임을 `http://localhost:3000` API로 중계합니다. 배선·바이너리 포맷은 [arduino/PROTOCOL.md](arduino/PROTOCOL.md), 스케치는 [arduino/ocean_pedometer.ino](arduino/ocean_pedometer.ino).

`atlas-credentials.env`가 없으면 로컬 MongoDB, 그것도 없으면 in-memory MongoDB로 기동합니다.

## 하드웨어

- **Arduino Uno** — IDE에서 보드 `Arduino Uno` 선택
- **HC-06** — **115200 baud**, 페어링 PIN 보통 `1234`
  - TX → Uno **D2**, RX ← **D3** (`SoftwareSerial bluetooth(2, 3)`, 5V→3.3V 분압 권장)
- MPU6050 (+ 제품: MLX90614) → Uno **SDA / SCL** (A4/A5와 동일, 디지털 핀 아님), 사운드 **A0**

플래시 용량 때문에 스케치를 나눕니다.

| 업로드할 파일 | 용도 |
|---------------|------|
| [`arduino/ocean_pedometer.ino`](arduino/ocean_pedometer.ino) | 제품 (스트로크·체온·SOS) |
| [`arduino/imu_logger/`](arduino/imu_logger/) | 학습용 IMU CSV |
| [`arduino/hc06_test/`](arduino/hc06_test/) | 블루투스 연결만 |

Chrome에서 HC-06 페어링 후 [Serial Bridge](http://localhost:3000/serial-bridge.html) 또는 [HC-06 테스트](http://localhost:3000/hc06-test.html).  
**모듈·센서 전체 배선:** [wiring.html](http://localhost:3000/wiring.html) · [arduino/PROTOCOL.md](arduino/PROTOCOL.md).

## 거리

`스트로크 길이 SL(m) = Arm Span(m) × C`  
양팔 길이 추정: `Arm Span ≈ 키`  
효율성 계수 C: 초급 0.50~0.55 · 중급 0.55~0.70 · 엘리트 0.70+  
`이동 거리 = 스트로크 수 × SL`

설정 화면에서 키·C를 바꿀 수 있습니다. Simpson 적분 좌표는 경로 스케치용입니다.

## SMS

`.env`에 Solapi(`SOLAPI_API_KEY`, `SOLAPI_API_SECRET`, `SOLAPI_SENDER`) 또는 Twilio를 넣습니다. 키가 없으면 문자는 콘솔 목업으로 남고, 대시보드 경고에는 **목업 발송**으로 표시됩니다.

## API

| 메서드 | 경로 | 용도 |
| --- | --- | --- |
| POST | `/api/sessions` | 세션 시작 (장치) |
| POST | `/api/sessions/:id/telemetry` | 스트로크·경로 요약 |
| PATCH | `/api/sessions/:id/end` | 세션 종료 |
| POST | `/api/alerts` | 구조 요청 (sound / hypothermia / inactivity) → SMS + 대시보드 |
| GET | `/api/sessions` | 대시보드 목록 |
| GET/PUT | `/api/profile` | 신체 데이터·연락처 |
