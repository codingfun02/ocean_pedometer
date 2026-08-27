/**
 * BLE 테스트 — Arduino Nano ESP32
 *
 * 1초마다 카운터 값을 BLE Notify로 전송한다.
 * 스마트폰 Chrome에서 Web Bluetooth로 연결하여 확인.
 *
 * Service UUID:  12345678-1234-1234-1234-123456789abc
 * Char UUID:     abcd1234-ab12-cd34-ef56-123456789abc
 */

#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

#define SERVICE_UUID        "12345678-1234-1234-1234-123456789abc"
#define CHARACTERISTIC_UUID "abcd1234-ab12-cd34-ef56-123456789abc"
#define DEVICE_NAME         "OceanPedo"

BLECharacteristic* pCharacteristic = nullptr;
bool deviceConnected = false;
uint32_t counter = 0;

class MyServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* pServer) override {
    deviceConnected = true;
    Serial.println("BLE client connected");
  }
  void onDisconnect(BLEServer* pServer) override {
    deviceConnected = false;
    Serial.println("BLE client disconnected");
    BLEDevice::startAdvertising();
  }
};

void setup() {
  Serial.begin(115200);
  Serial.println("=== BLE Test ===");

  BLEDevice::init(DEVICE_NAME);
  BLEServer* pServer = BLEDevice::createServer();
  pServer->setCallbacks(new MyServerCallbacks());

  BLEService* pService = pServer->createService(SERVICE_UUID);

  pCharacteristic = pService->createCharacteristic(
    CHARACTERISTIC_UUID,
    BLECharacteristic::PROPERTY_READ |
    BLECharacteristic::PROPERTY_NOTIFY
  );
  pCharacteristic->addDescriptor(new BLE2902());
  pCharacteristic->setValue("0");

  pService->start();

  BLEAdvertising* pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  BLEDevice::startAdvertising();

  Serial.println("BLE advertising as: " DEVICE_NAME);
  Serial.println("Waiting for connection...");
}

void loop() {
  if (deviceConnected) {
    String data = String(counter++);
    pCharacteristic->setValue(data.c_str());
    pCharacteristic->notify();
    Serial.print("Sent: ");
    Serial.println(data);
  }
  delay(1000);
}
