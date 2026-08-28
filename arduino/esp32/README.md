# Arduino Nano ESP32 archive

이전 **Nano ESP32** 펌웨어·테스트 스케치 (WiFi HTTP, BLE GATT / OceanBle).

현재 하드웨어는 **Arduino Uno + HC-06** 입니다.
(Nano+HC-06 스냅샷은 git `main`에 커밋되어 있습니다.)

- 활성 스케치: [`../ocean_pedometer.ino`](../ocean_pedometer.ino)
- Chrome 브리지: `/serial-bridge.html` (Web Serial, Bluetooth Classic SPP)
- 프로토콜: [`../PROTOCOL.md`](../PROTOCOL.md)

이 폴더에 있는 것:

| 경로 | 내용 |
|------|------|
| `ocean_pedometer.ino` | 통합 ESP32 스케치 (BLE 또는 WiFi) |
| `imu_logger/` | IMU CSV 로거 |
| `libraries/OceanBle/` | BLE GATT 라이브러리 |
| `ble_test/` `wifi_test/` | 연결 테스트 |
| `sound_sensor_test/` `mlx90614_test/` | 센서 테스트 (ESP32 ADC/I2C) |
| `PROTOCOL.md` `ble-bridge.html` | ESP32 전송 규격·Web Bluetooth 페이지 사본 |
