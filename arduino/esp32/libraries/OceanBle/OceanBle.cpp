#include "OceanBle.h"

OceanBle oceanBle;

namespace {

class OceanServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* /*pServer*/) override {
    oceanBle._setConnected(true);
    Serial.println(F("BLE client connected"));
  }
  void onDisconnect(BLEServer* /*pServer*/) override {
    oceanBle._setConnected(false);
    Serial.println(F("BLE client disconnected"));
    BLEDevice::startAdvertising();
  }
};

class OceanRxCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* pCharacteristic) override {
    uint8_t* data = pCharacteristic->getData();
    size_t len = pCharacteristic->getLength();
    if (!data || !len) return;
    oceanBle._onRx(data, len);
  }
};

OceanServerCallbacks serverCbs;
OceanRxCallbacks rxCbs;

}  // namespace

void OceanBle::writeU16(uint8_t* p, uint16_t v) {
  p[0] = (uint8_t)(v & 0xFF);
  p[1] = (uint8_t)((v >> 8) & 0xFF);
}

void OceanBle::writeU32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)(v & 0xFF);
  p[1] = (uint8_t)((v >> 8) & 0xFF);
  p[2] = (uint8_t)((v >> 16) & 0xFF);
  p[3] = (uint8_t)((v >> 24) & 0xFF);
}

void OceanBle::writeI16(uint8_t* p, int16_t v) { writeU16(p, (uint16_t)v); }

int16_t OceanBle::scaleG(float g) {
  long v = lroundf(g * 1000.0f);
  if (v > 32767) v = 32767;
  if (v < -32768) v = -32768;
  return (int16_t)v;
}

int16_t OceanBle::scaleDps(float dps) {
  long v = lroundf(dps * 10.0f);
  if (v > 32767) v = 32767;
  if (v < -32768) v = -32768;
  return (int16_t)v;
}

uint8_t OceanBle::labelIdFromName(const char* name) {
  if (!name) return 0;
  if (!strcmp(name, "freestyle")) return 1;
  if (!strcmp(name, "backstroke")) return 2;
  if (!strcmp(name, "breaststroke")) return 3;
  if (!strcmp(name, "butterfly")) return 4;
  return 0;
}

const char* OceanBle::labelNameFromId(uint8_t id) {
  switch (id) {
    case 1: return "freestyle";
    case 2: return "backstroke";
    case 3: return "breaststroke";
    case 4: return "butterfly";
    default: return "idle";
  }
}

void OceanBle::_setConnected(bool v) { _connected = v; }

void OceanBle::_onRx(const uint8_t* data, size_t len) {
  if (!data || !len) return;
  uint8_t type = data[0];
  const uint8_t* payload = (len > 1) ? data + 1 : nullptr;
  size_t plen = (len > 1) ? len - 1 : 0;
  if (_handler) {
    _handler(type, payload, plen);
  }
}

void OceanBle::begin(OceanBleCmdHandler handler) {
  _handler = handler;
  BLEDevice::init(OCEAN_BLE_DEVICE_NAME);
  _server = BLEDevice::createServer();
  _server->setCallbacks(&serverCbs);

  BLEService* service = _server->createService(OCEAN_BLE_SERVICE_UUID);

  _tx = service->createCharacteristic(
      OCEAN_BLE_TX_UUID,
      BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
  _tx->addDescriptor(new BLE2902());

  _rx = service->createCharacteristic(
      OCEAN_BLE_RX_UUID,
      BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  _rx->setCallbacks(&rxCbs);

  service->start();

  BLEAdvertising* advertising = BLEDevice::getAdvertising();
  advertising->addServiceUUID(OCEAN_BLE_SERVICE_UUID);
  advertising->setScanResponse(true);
  BLEDevice::startAdvertising();

  Serial.print(F("BLE advertising as "));
  Serial.println(OCEAN_BLE_DEVICE_NAME);
}

void OceanBle::loop() {
  // Advertising restart handled in onDisconnect.
}

bool OceanBle::notifyRaw(const uint8_t* data, size_t len) {
  if (!_connected || !_tx || !data || !len) return false;
  _tx->setValue(const_cast<uint8_t*>(data), len);
  _tx->notify();
  return true;
}

bool OceanBle::notifyImuSample(uint32_t tMs, float ax, float ay, float az, float gx,
                               float gy, float gz) {
  uint8_t buf[8 + 12];
  buf[0] = OCEAN_BLE_MAGIC;
  buf[1] = OCEAN_BLE_IMU_SAMPLE;
  writeU16(buf + 2, _seq++);
  writeU32(buf + 4, tMs);
  writeI16(buf + 8, scaleG(ax));
  writeI16(buf + 10, scaleG(ay));
  writeI16(buf + 12, scaleG(az));
  writeI16(buf + 14, scaleDps(gx));
  writeI16(buf + 16, scaleDps(gy));
  writeI16(buf + 18, scaleDps(gz));
  return notifyRaw(buf, sizeof(buf));
}

bool OceanBle::notifyTelem(uint16_t strokesDelta, int16_t headingDeg, float tempC,
                           float pathX, float pathY) {
  uint8_t buf[8 + 10];
  buf[0] = OCEAN_BLE_MAGIC;
  buf[1] = OCEAN_BLE_TELEM;
  writeU16(buf + 2, _seq++);
  writeU32(buf + 4, millis());
  writeU16(buf + 8, strokesDelta);
  writeI16(buf + 10, headingDeg);
  writeI16(buf + 12, (int16_t)lroundf(tempC * 10.0f));
  writeI16(buf + 14, (int16_t)lroundf(pathX * 100.0f));
  writeI16(buf + 16, (int16_t)lroundf(pathY * 100.0f));
  return notifyRaw(buf, sizeof(buf));
}

bool OceanBle::notifySos(uint8_t reason, float tempC) {
  uint8_t buf[8 + 3];
  buf[0] = OCEAN_BLE_MAGIC;
  buf[1] = OCEAN_BLE_SOS;
  writeU16(buf + 2, _seq++);
  writeU32(buf + 4, millis());
  buf[8] = reason;
  writeI16(buf + 9, (int16_t)lroundf(tempC * 10.0f));
  return notifyRaw(buf, sizeof(buf));
}

bool OceanBle::notifyStatus(uint8_t flags, uint8_t labelId) {
  uint8_t buf[8 + 2];
  buf[0] = OCEAN_BLE_MAGIC;
  buf[1] = OCEAN_BLE_STATUS;
  writeU16(buf + 2, _seq++);
  writeU32(buf + 4, millis());
  buf[8] = flags;
  buf[9] = labelId;
  return notifyRaw(buf, sizeof(buf));
}
