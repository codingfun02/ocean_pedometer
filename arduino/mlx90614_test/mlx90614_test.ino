/**
 * MLX90614 object temperature test — Arduino Uno
 * Library: Adafruit MLX90614 (Library Manager)
 *
 * Wiring (I2C — 디지털 핀 아님):
 *   VIN/VCC -> 5V or 3.3V (모듈 사양 확인)
 *   GND     -> GND
 *   SDA     -> Uno SDA (A4)
 *   SCL     -> Uno SCL (A5)
 *
 * IDE: 보드 "Arduino Uno", Serial Monitor 115200
 * ESP32 copy: ../esp32/mlx90614_test/
 */

#include <Wire.h>
#include <Adafruit_MLX90614.h>

Adafruit_MLX90614 mlx = Adafruit_MLX90614();

void setup() {
  Serial.begin(115200);
  delay(500);
  if (!mlx.begin()) {
    Serial.println("MLX90614 not found");
    while (true) delay(1000);
  }
  Serial.println("MLX90614 ready");
}

void loop() {
  Serial.print("Object : ");
  Serial.println(mlx.readObjectTempC());
  delay(500);
}
