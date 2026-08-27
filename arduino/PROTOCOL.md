# Arduino — Nano + HC-06

보드: **Arduino Nano (ATmega328P)** + **HC-06** (Bluetooth Classic SPP, **9600 baud**).

ESP32 구버전: [`esp32/`](esp32/)

## 스케치 구분 (용량)

ATmega328P 플래시가 작아서 **제품 / 학습 / 테스트**를 나눕니다. 동시에 올리지 말고 목적에 맞는 하나만 업로드하세요.

| 스케치 | 용도 | 보내는 것 |
|--------|------|-----------|
| [`ocean_pedometer.ino`](ocean_pedometer.ino) | **제품** (수영·구조) | TELEM, SOS |
| [`imu_logger/`](imu_logger/) | **학습** (CSV·영법) | IMU, STATUS |
| [`hc06_test/`](hc06_test/) | BT 연결만 | 텍스트 `tick` |
| `mlx90614_test/` `sound_sensor_test/` | 센서 단독 확인 | Serial만 |

제품 스케치는 Adafruit 라이브러리·IMU 스트림·녹화·Simpson 경로·USB 명령 파서를 빼고 용량을 줄였습니다. 체온은 MLX90614 레지스터를 직접 읽습니다.

## 배선

| HC-06 | Nano |
|-------|------|
| VCC | 5V |
| GND | GND |
| TX | **D10** |
| RX | **D11** (5V→3.3V 분압 권장) |

I2C: MPU6050 (+ 제품이면 MLX90614) → **A4/A5**. 사운드 **A0**. 학습 녹화 버튼 **D4**.

Chrome: HC-06 페어링 후 [`/serial-bridge.html`](http://localhost:3000/serial-bridge.html) (제품·학습) 또는 [`/hc06-test.html`](http://localhost:3000/hc06-test.html) (연결만).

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
