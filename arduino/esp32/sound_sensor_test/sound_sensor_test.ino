/**
 * Sound sensor (AO on A0) - scream check — Arduino Nano ESP32 (12-bit ADC)
 * Measured: scream pushes analogRead above ~2000.
 * Serial Monitor 115200.
 */

const int soundSensor = A0;
const int SCREAM_THRESHOLD = 2000;
const unsigned long HOLD_MS = 200;

void setup() {
  Serial.begin(115200);
  pinMode(soundSensor, INPUT);
  analogReadResolution(12);
  Serial.println("Sound sensor A0 - scream if val > 2000");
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
