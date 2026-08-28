// ble_manager.cpp — BLE subsystem (VESC-Tool NUS bridge + remote lock service)

#include "ble_manager.h"
#include "telemetry_types.h"
#include <Arduino.h>

// ---------------------------------------------------------------------------
//  External symbols from the main sketch (vesc-cyd.ino)
// ---------------------------------------------------------------------------
extern HardwareSerial VESCSerial;

extern bool                isLocked;
extern volatile bool       vescThrottleLockDesired;
extern String              savedPin;
extern String              inputPin;
extern int                 currentScreen;
extern int                 numpadMode;
extern bool                screenNeedsRedraw;
extern bool                hasRunStartupAnim;
extern bool                animationDone;
extern unsigned long       precisionTimer;
extern volatile bool       autoLockKick;
extern bool                webDashActive;
extern volatile bool       vescTaskPauseRequested;
extern volatile bool       vescTaskPaused;
extern bool                vesc_online;

// Functions from the main sketch needed here.
void stopWebDash();
void releaseStatsSprites();
void releaseGaugeCenterSprite();
void releaseGaugeBatterySprite();
void releaseGaugePowerSprite();
void requestSettingsSaveNow();
void flushOdometer();
bool isValidPinText(const String& pin);

// ScreenId values used by the lock command handler.
// Keep in sync with the enum in vesc-cyd.ino.
static const int SCREEN_HOME   = 0;
static const int SCREEN_NUMPAD = 4;
static const int NUMPAD_UNLOCK = 2;

// ---------------------------------------------------------------------------
//  BLE constants
// ---------------------------------------------------------------------------

const char* const kBtDeviceName = "VESC-Tool";

static const char* const kNusServiceUuid = "6e400001-b5a3-f393-e0a9-e50e24dcca9e";
static const char* const kNusRxCharUuid  = "6e400002-b5a3-f393-e0a9-e50e24dcca9e";
static const char* const kNusTxCharUuid  = "6e400003-b5a3-f393-e0a9-e50e24dcca9e";

static const char* const kLockBleDeviceName  = "VESC-Lock";
static const char* const kLockServiceUuid    = "a1b2c3d4-0001-4a5b-8c6d-1234567890ab";
static const char* const kLockCmdCharUuid    = "a1b2c3d4-0002-4a5b-8c6d-1234567890ab";
static const char* const kLockStatusCharUuid = "a1b2c3d4-0003-4a5b-8c6d-1234567890ab";

// ---------------------------------------------------------------------------
//  BLE state variables
// ---------------------------------------------------------------------------

BLEServer*         bleServer         = nullptr;
BLECharacteristic* bleTxChar         = nullptr;
BLECharacteristic* bleRxChar         = nullptr;
bool               btBridgeActive    = false;
volatile bool      btClientConnected = false;
volatile uint16_t  bleMtuPayload     = 20;
TaskHandle_t       btBridgeTaskHandle = nullptr;
volatile bool      btBridgeStop      = false;

StreamBufferHandle_t bleRxStream = nullptr;
static const size_t  BLE_RX_STREAM_SIZE = 2048;

BLEServer*         lockBleServer      = nullptr;
BLECharacteristic* lockStatusChar     = nullptr;
bool               lockBleActive      = false;
volatile bool      lockBleConnected   = false;
volatile bool      lockBleCmdPending  = false;
volatile uint8_t   lockBleCmdData[8]  = {0};
volatile uint8_t   lockBleCmdLen      = 0;

// ---------------------------------------------------------------------------
//  Android lock remote BLE service
// ---------------------------------------------------------------------------

static uint8_t currentLockBleStatus() {
  return isLocked ? LOCK_STATUS_LOCKED : LOCK_STATUS_UNLOCKED;
}

static bool lockBlePinMatches(const uint8_t* data, size_t len) {
  if (savedPin.length() != 4 || !isValidPinText(savedPin)) return false;
  if (data == nullptr || len < 5) return false;
  for (int i = 0; i < 4; ++i) {
    char c = (char)data[1 + i];
    if (c < '0' || c > '9' || c != savedPin.charAt(i)) return false;
  }
  return true;
}

void notifyLockBleStatus(uint8_t status) {
  if (lockStatusChar == nullptr) return;
  lockStatusChar->setValue(&status, 1);
  if (lockBleConnected) lockStatusChar->notify();
}

class LockBleServerCallbacks : public BLEServerCallbacks {
 public:
  void onConnect(BLEServer* server) override {
    (void)server;
    lockBleConnected = true;
    notifyLockBleStatus(currentLockBleStatus());
  }

  void onDisconnect(BLEServer* server) override {
    (void)server;
    lockBleConnected = false;
    if (lockBleActive) BLEDevice::startAdvertising();
  }
};

class LockBleCmdCallbacks : public BLECharacteristicCallbacks {
 public:
  void onWrite(BLECharacteristic* ch) override {
    if (ch == nullptr) return;
    const uint8_t* data = ch->getData();
    const size_t len = ch->getLength();
    if (data == nullptr || len == 0) return;

    uint8_t n = (len > sizeof(lockBleCmdData)) ? (uint8_t)sizeof(lockBleCmdData)
                                               : (uint8_t)len;
    for (uint8_t i = 0; i < n; ++i) lockBleCmdData[i] = data[i];
    lockBleCmdLen = n;
    lockBleCmdPending = true;
  }
};

static LockBleServerCallbacks lockBleServerCallbacks;
static LockBleCmdCallbacks    lockBleCmdCallbacks;

void processLockBleCommand() {
  if (!lockBleCmdPending) return;

  uint8_t data[8];
  uint8_t len = lockBleCmdLen;
  if (len > sizeof(data)) len = sizeof(data);
  for (uint8_t i = 0; i < len; ++i) data[i] = lockBleCmdData[i];
  lockBleCmdPending = false;

  if (len == 0) return;

  static uint8_t       bleFailedCount  = 0;
  static unsigned long bleLockoutUntil = 0;
  if (bleLockoutUntil != 0 && bleLockoutUntil > millis()) {
    notifyLockBleStatus(LOCK_STATUS_BAD_PIN);
    return;
  }

  if (savedPin.length() != 4 || !isValidPinText(savedPin)) {
    notifyLockBleStatus(LOCK_STATUS_NO_PIN);
    return;
  }
  if (!lockBlePinMatches(data, len)) {
    if (bleFailedCount < 255) ++bleFailedCount;
    if (bleFailedCount >= 3) {
      unsigned long d = (unsigned long)(bleFailedCount - 2) * 3000UL;
      if (d > 30000UL) d = 30000UL;
      bleLockoutUntil = millis() + d;
    }
    notifyLockBleStatus(LOCK_STATUS_BAD_PIN);
    return;
  }
  bleFailedCount  = 0;
  bleLockoutUntil = 0;

  const char cmd = (char)data[0];
  if (cmd == 'L') {
    isLocked = true;
    vescThrottleLockDesired = true;
    requestSettingsSaveNow();
    flushOdometer();
    inputPin = "";
    currentScreen = SCREEN_NUMPAD;
    numpadMode = NUMPAD_UNLOCK;
    screenNeedsRedraw = true;
    notifyLockBleStatus(LOCK_STATUS_LOCKED);
  } else if (cmd == 'U') {
    isLocked = false;
    vescThrottleLockDesired = false;
    autoLockKick = true;
    requestSettingsSaveNow();
    inputPin = "";
    if (currentScreen == SCREEN_NUMPAD) {
      currentScreen = SCREEN_HOME;
      screenNeedsRedraw = true;
    }
    if (!hasRunStartupAnim) {
      hasRunStartupAnim = true;
      animationDone = true;
      precisionTimer = millis();
    }
    notifyLockBleStatus(LOCK_STATUS_UNLOCKED);
  } else {
    notifyLockBleStatus(currentLockBleStatus());
  }
}

void startLockBleService() {
  if (lockBleActive || btBridgeActive) return;

  BLEDevice::init(kLockBleDeviceName);
  lockBleServer = BLEDevice::createServer();
  if (lockBleServer == nullptr) {
    Serial.println("Lock BLE: createServer() failed");
    return;
  }
  lockBleServer->setCallbacks(&lockBleServerCallbacks);

  BLEService* svc = lockBleServer->createService(kLockServiceUuid);
  if (svc == nullptr) {
    Serial.println("Lock BLE: createService() failed");
    BLEDevice::deinit(false);
    lockBleServer = nullptr;
    return;
  }

  BLECharacteristic* cmdChar = svc->createCharacteristic(
      kLockCmdCharUuid,
      BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  if (cmdChar == nullptr) {
    Serial.println("Lock BLE: create command characteristic failed");
    BLEDevice::deinit(false);
    lockBleServer = nullptr;
    return;
  }
  cmdChar->setCallbacks(&lockBleCmdCallbacks);

  lockStatusChar = svc->createCharacteristic(
      kLockStatusCharUuid,
      BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
  if (lockStatusChar == nullptr) {
    Serial.println("Lock BLE: create status characteristic failed");
    BLEDevice::deinit(false);
    lockBleServer = nullptr;
    return;
  }
  lockStatusChar->addDescriptor(new BLE2902());
  uint8_t st = currentLockBleStatus();
  lockStatusChar->setValue(&st, 1);

  svc->start();
  BLEAdvertising* adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(kLockServiceUuid);
  adv->setScanResponse(true);
  adv->setMinPreferred(0x06);
  adv->setMinPreferred(0x12);
  BLEDevice::startAdvertising();

  lockBleActive = true;
  lockBleConnected = false;
  Serial.println("Lock BLE service started as 'VESC-Lock'");
}

void stopLockBleService() {
  if (!lockBleActive && lockBleServer == nullptr) return;
  BLEDevice::stopAdvertising();
  if (lockBleServer != nullptr && lockBleConnected) lockBleServer->disconnect(0);
  BLEDevice::deinit(false);
  lockBleServer = nullptr;
  lockStatusChar = nullptr;
  lockBleActive = false;
  lockBleConnected = false;
  Serial.println("Lock BLE service stopped");
}

// ---------------------------------------------------------------------------
//  VESC Tool BT bridge
// ---------------------------------------------------------------------------

class BtServerCallbacks : public BLEServerCallbacks {
 public:
  void onConnect(BLEServer* server) override {
    (void)server;
    btClientConnected = true;
  }

  void onDisconnect(BLEServer* server) override {
    (void)server;
    btClientConnected = false;
    BLEDevice::startAdvertising();
  }

  void onMtuChanged(BLEServer* server, esp_ble_gatts_cb_param_t* param) override {
    (void)server;
    if (param != nullptr) {
      uint16_t mtu = param->mtu.mtu;
      uint16_t payload = (mtu > 3) ? (mtu - 3) : 20;
      if (payload > 244) payload = 244;
      bleMtuPayload = payload;
    }
  }
};

class BtRxCallbacks : public BLECharacteristicCallbacks {
 public:
  void onWrite(BLECharacteristic* ch) override {
    if (ch == nullptr || bleRxStream == nullptr) return;
    const uint8_t* data = ch->getData();
    size_t len = ch->getLength();
    if (data == nullptr || len == 0) return;
    xStreamBufferSend(bleRxStream, data, len, 0);
  }
};

static BtServerCallbacks bleServerCallbacks;
static BtRxCallbacks     bleRxCallbacks;

static void btBridgeTask(void* param) {
  (void)param;
  uint8_t rxBuf[256];
  uint8_t uartBuf[256];

  VESCSerial.setTimeout(5);

  while (!btBridgeStop) {
    if (bleRxStream != nullptr) {
      size_t got = xStreamBufferReceive(bleRxStream, rxBuf, sizeof(rxBuf),
                                        pdMS_TO_TICKS(2));
      if (got > 0) {
        VESCSerial.write(rxBuf, got);
      }
    } else {
      vTaskDelay(pdMS_TO_TICKS(2));
    }

    int availV = VESCSerial.available();
    if (availV > 0 && btClientConnected && bleTxChar != nullptr) {
      uint16_t chunk = bleMtuPayload;
      if (chunk < 20)  chunk = 20;
      if (chunk > (uint16_t)sizeof(uartBuf)) chunk = sizeof(uartBuf);

      int toRead = (availV > (int)chunk) ? (int)chunk : availV;
      int n = VESCSerial.readBytes(uartBuf, toRead);
      if (n > 0) {
        bleTxChar->setValue(uartBuf, n);
        bleTxChar->notify();
        vTaskDelay(pdMS_TO_TICKS(1));
      }
    } else if (availV == 0 && bleRxStream == nullptr) {
      vTaskDelay(pdMS_TO_TICKS(2));
    }
  }

  btBridgeTaskHandle = nullptr;
  vTaskDelete(nullptr);
}

void startBtBridge() {
  if (btBridgeActive) return;

  if (webDashActive) stopWebDash();

  if (lockBleActive) stopLockBleService();

  auto abortStartup = [&]() {
    if (bleRxStream != nullptr) {
      vStreamBufferDelete(bleRxStream);
      bleRxStream = nullptr;
    }
    BLEDevice::deinit(false);
    bleServer = nullptr;
    bleTxChar = nullptr;
    bleRxChar = nullptr;
    bleMtuPayload = 20;
    vescTaskPauseRequested = false;
  };

  vescTaskPauseRequested = true;
  for (int i = 0; i < 20 && !vescTaskPaused; ++i) {
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  while (VESCSerial.available()) VESCSerial.read();

  if (telemetryMutex && xSemaphoreTake(telemetryMutex, portMAX_DELAY) == pdTRUE) {
    telemetry.vesc_online = false;
    xSemaphoreGive(telemetryMutex);
  }
  vesc_online = false;

  if (bleRxStream == nullptr) {
    bleRxStream = xStreamBufferCreate(BLE_RX_STREAM_SIZE, 1);
    if (bleRxStream == nullptr) {
      Serial.println("BLE: failed to create RX stream buffer");
      vescTaskPauseRequested = false;
      return;
    }
  } else {
    xStreamBufferReset(bleRxStream);
  }

  releaseStatsSprites();
  releaseGaugeCenterSprite();
  releaseGaugeBatterySprite();
  releaseGaugePowerSprite();

  BLEDevice::init(kBtDeviceName);
  BLEDevice::setMTU(247);

  bleServer = BLEDevice::createServer();
  if (bleServer == nullptr) {
    Serial.println("BLE: createServer() failed");
    abortStartup();
    return;
  }
  bleServer->setCallbacks(&bleServerCallbacks);

  BLEService* svc = bleServer->createService(kNusServiceUuid);
  if (svc == nullptr) {
    Serial.println("BLE: createService() failed");
    abortStartup();
    return;
  }

  bleTxChar = svc->createCharacteristic(
      kNusTxCharUuid,
      BLECharacteristic::PROPERTY_NOTIFY);
  if (bleTxChar == nullptr) {
    Serial.println("BLE: create TX characteristic failed");
    abortStartup();
    return;
  }
  bleTxChar->addDescriptor(new BLE2902());

  bleRxChar = svc->createCharacteristic(
      kNusRxCharUuid,
      BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  if (bleRxChar == nullptr) {
    Serial.println("BLE: create RX characteristic failed");
    abortStartup();
    return;
  }
  bleRxChar->setCallbacks(&bleRxCallbacks);

  svc->start();

  BLEAdvertising* adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(kNusServiceUuid);
  adv->setScanResponse(true);
  adv->setMinPreferred(0x06);
  adv->setMinPreferred(0x12);
  BLEDevice::startAdvertising();

  btBridgeStop = false;
  btClientConnected = false;
  btBridgeActive = true;

  if (btBridgeTaskHandle == nullptr) {
    xTaskCreatePinnedToCore(
        btBridgeTask, "btBridge", 4096, nullptr, 1, &btBridgeTaskHandle, 0);
  }
  Serial.println("BLE bridge started (NUS) as 'VESC-Tool'");
}

void stopBtBridge() {
  if (!btBridgeActive) return;

  btBridgeStop = true;

  const int waitIter = 50;
  for (int i = 0; i < waitIter && btBridgeTaskHandle != nullptr; ++i) {
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  if (btBridgeTaskHandle != nullptr) {
    TaskHandle_t h = btBridgeTaskHandle;
    btBridgeTaskHandle = nullptr;
    vTaskDelete(h);
    Serial.println("BLE bridge task killed by timeout");
  }

  if (bleServer != nullptr) {
    BLEDevice::stopAdvertising();
    if (btClientConnected) {
      bleServer->disconnect(0);
    }
  }
  BLEDevice::deinit(false);
  bleServer = nullptr;
  bleTxChar = nullptr;
  bleRxChar = nullptr;
  bleMtuPayload = 20;

  if (bleRxStream != nullptr) {
    vStreamBufferDelete(bleRxStream);
    bleRxStream = nullptr;
  }

  btBridgeActive    = false;
  btClientConnected = false;

  while (VESCSerial.available()) VESCSerial.read();

  vescTaskPauseRequested = false;
  Serial.println("BLE bridge stopped");
  startLockBleService();
}
