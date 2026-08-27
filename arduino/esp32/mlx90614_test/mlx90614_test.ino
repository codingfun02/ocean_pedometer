/**
 * MLX90614 object temperature test — Arduino Nano ESP32 (archive)
 * Library: Adafruit MLX90614 (Library Manager)
 *
 * Wiring (I2C):
 *   VIN/VCC -> 3.3V
 *   GND     -> GND
 *   SDA     -> SDA
 *   SCL     -> SCL
 *
 * Serial Monitor 115200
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
