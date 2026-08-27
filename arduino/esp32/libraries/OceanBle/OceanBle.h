#pragma once

#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include <math.h>

#ifndef OCEAN_BLE_DEVICE_NAME
#define OCEAN_BLE_DEVICE_NAME "OceanPedo"
#endif

#define OCEAN_BLE_SERVICE_UUID "12345678-1234-1234-1234-123456789abc"
#define OCEAN_BLE_TX_UUID      "abcd1234-ab12-cd34-ef56-123456789abc"
#define OCEAN_BLE_RX_UUID      "abcd1234-ab12-cd34-ef56-123456789abd"

#define OCEAN_BLE_MAGIC        0x4F
#define OCEAN_BLE_IMU_SAMPLE   0x01
#define OCEAN_BLE_IMU_BATCH    0x02
#define OCEAN_BLE_TELEM        0x10
#define OCEAN_BLE_SOS          0x11
#define OCEAN_BLE_STATUS       0x20

#define OCEAN_BLE_CMD_RECORD_ON  0x01
#define OCEAN_BLE_CMD_RECORD_OFF 0x02
#define OCEAN_BLE_CMD_SET_LABEL  0x03
#define OCEAN_BLE_CMD_PING       0x04
#define OCEAN_BLE_CMD_ACK_RECORD_START 0x10
#define OCEAN_BLE_CMD_ACK_SAMPLES      0x11 /* payload: u32 LE uploaded total */
#define OCEAN_BLE_CMD_ACK_RECORD_END   0x12 /* payload: u32 LE server sampleCount */
#define OCEAN_BLE_CMD_ACK_ERROR        0x13 /* payload: u8 code */

#define OCEAN_BLE_FLAG_RECORDING 0x01

typedef void (*OceanBleCmdHandler)(uint8_t type, const uint8_t* payload, size_t len);

class OceanBle {
 public:
  void begin(OceanBleCmdHandler handler = nullptr);
  void loop();
  bool connected() const { return _connected; }

  bool notifyImuSample(uint32_t tMs, float ax, float ay, float az, float gx, float gy,
                       float gz);
  bool notifyTelem(uint16_t strokesDelta, int16_t headingDeg, float tempC, float pathX,
                   float pathY);
  bool notifySos(uint8_t reason = 0, float tempC = 0);
  bool notifyStatus(uint8_t flags, uint8_t labelId);

  uint16_t seq() const { return _seq; }

  static uint8_t labelIdFromName(const char* name);
  static const char* labelNameFromId(uint8_t id);

  // Used by BLE callbacks
  void _setConnected(bool v);
  void _onRx(const uint8_t* data, size_t len);

 private:
  bool notifyRaw(const uint8_t* data, size_t len);
  void writeU16(uint8_t* p, uint16_t v);
  void writeU32(uint8_t* p, uint32_t v);
  void writeI16(uint8_t* p, int16_t v);
  int16_t scaleG(float g);
  int16_t scaleDps(float dps);

  BLEServer* _server = nullptr;
  BLECharacteristic* _tx = nullptr;
  BLECharacteristic* _rx = nullptr;
  OceanBleCmdHandler _handler = nullptr;
  bool _connected = false;
  uint16_t _seq = 0;
};

extern OceanBle oceanBle;
