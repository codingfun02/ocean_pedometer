# Arduino — Uno + HC-06

보드: **Arduino Uno** + **HC-06** (Bluetooth Classic SPP, **115200 baud**).
`SoftwareSerial bluetooth(2, 3)` — RX=**D2**, TX=**D3**.

이전 보드 스냅샷:
- Nano+HC-06: git 커밋 `Save Nano+HC-06 stack before Uno migration` (`main`)
- Nano ESP32(WiFi/BLE): [`esp32/`](esp32/)

## 스케치 구분 (용량)

Uno(ATmega328P) 플래시가 작아서 **제품 / 학습 / 테스트**를 나눕니다. 동시에 올리지 말고 목적에 맞는 하나만 업로드하세요.

| 스케치 | 용도 | 보내는 것 |
|--------|------|-----------|
| [`ocean_pedometer.ino`](ocean_pedometer.ino) | **제품** (수영·구조) | TELEM, SOS |
| [`imu_logger/`](imu_logger/) | **학습** (CSV·영법) | IMU, STATUS |
| [`imu_bt_debug/`](imu_bt_debug/) | **디버그** MPU→USB / HC-06 텍스트 | 텍스트 `AX=` |
| [`hc06_test/`](hc06_test/) | BT 연결만 | 텍스트 `tick` |
| `mlx90614_test/` `sound_sensor_test/` | 센서 단독 확인 | Serial만 |

제품 스케치는 Adafruit 라이브러리·IMU 스트림·녹화·경로 적분·USB 명령 파서를 빼고 용량을 줄였습니다. 체온은 MLX90614 레지스터를 직접 읽습니다.

## 배선 (전체)

브라우저에서 보기: [`/wiring.html`](http://localhost:3000/wiring.html)

| 모듈 | 모듈 핀 | Uno | 비고 |
|------|---------|-----|------|
| **HC-06** | VCC | 5V | 3.3V 전용 모듈이면 3.3V |
| | GND | GND | 공통 |
| | TX | **D2** | → SoftwareSerial RX |
| | RX | **D3** | ← TX, **5V→3.3V 분압 권장** |
| **MPU6050** | VCC | 5V/3.3V | 모듈 표기 |
| | GND | GND | |
| | SDA | **SDA** (A4) | I2C · **디지털 핀 아님** |
| | SCL | **SCL** (A5) | I2C · Uno 보드의 SCL/SDA 핀 |
| **MLX90614** (제품) | VIN | 3.3V 권장 | MPU와 I2C 병렬 |
| | GND | GND | |
| | SDA | **SDA** (A4) | |
| | SCL | **SCL** (A5) | |
| **사운드** (제품) | VCC | 5V | |
| | GND | GND | |
| | AO | **A0** | DO 사용 안 함 |
| **녹화 버튼** (학습) | — | **D4** ↔ GND | INPUT_PULLUP |

분압 예: `D3 — 1kΩ — HC-06 RX — 2kΩ — GND`

### 스케치별

| 스케치 | HC-06 | MPU | MLX | 사운드 | D4 |
|--------|:-----:|:---:|:---:|:------:|:--:|
| `hc06_test` | ○ | | | | |
| `imu_logger` | ○ | ○ | | | ○ |
| `ocean_pedometer` | ○ | ○ | ○ | ○ | |

Chrome: HC-06 페어링 후 [`/serial-bridge.html`](http://localhost:3000/serial-bridge.html) (제품·학습) 또는 [`/hc06-test.html`](http://localhost:3000/hc06-test.html) (연결만). 배선 UI: [`/wiring.html`](http://localhost:3000/wiring.html).

## 바이너리 프레임 (보드 → PC)

```
u8  magic = 0x4F
u8  type
u16 seq  (LE)
u32 t_ms (LE)
…payload…
```

| type | name | payload | 누가 |
|------|------|---------|------|
| `0x01` | IMU_SAMPLE | `i16 ax,ay,az` (g×1000), `i16 gx,gy,gz` (°/s×10) | imu_logger |
| `0x10` | TELEM | `u16 strokesDelta`, `i16 heading`, `i16 temp×10`, `i16 x×100`, `i16 y×100` | product |
| `0x11` | SOS | `u8 reason`, `i16 temp×10` — 0 sound / 1 hypo / 2 inactive | product |
| `0x20` | STATUS | `u8 flags` (bit0=recording), `u8 labelId` | imu_logger |

제품 TELEM의 경로(x,y)는 용량상 항상 0입니다. 거리는 대시보드에서 스트로크×SL로 계산합니다.

## PC → 보드 (학습용)

| type | payload | meaning |
|------|---------|---------|
| `0x01` | — | record on |
| `0x02` | — | record off |
| `0x03` | `u8 labelId` | 0 idle … 4 butterfly |
| `0x04` | — | STATUS 요청 |

## 서버 API

공통 헤더: `X-Device-Id`, `X-Device-Secret`.

- `POST /api/sessions` · `POST /api/sessions/:id/telemetry`
- `POST /api/alerts`
- `POST /api/imu/live` · `/api/imu/recordings`
