/**
 * Sound sensor (AO on A0) — Arduino Uno (10-bit ADC)
 * IDE: 보드 "Arduino Uno", Serial Monitor 115200.
 *
 * ESP32 (12-bit, threshold ~2000) copy: ../esp32/sound_sensor_test/
 */

const int soundSensor = A0;
const int SCREAM_THRESHOLD = 500;
const unsigned long HOLD_MS = 200;

void setup() {
  Serial.begin(115200);
  pinMode(soundSensor, INPUT);
  Serial.println("Sound sensor A0 - scream if val > 500");
}

void loop() {
  static unsigned long loudStart = 0;
  static bool latched = false;

  int val = analogRead(soundSensor);
  Serial.println(val);

  if (val > SCREAM_THRESHOLD) {
    if (!loudStart) loudStart = millis();
    if (!latched && millis() - loudStart >= HOLD_MS) {
      latched = true;
      Serial.println("*** SCREAM ***");
    }
  } else {
    loudStart = 0;
    latched = false;
  }

  delay(20);
}
