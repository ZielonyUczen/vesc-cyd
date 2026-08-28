#pragma once

#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include <freertos/FreeRTOS.h>
#include <freertos/stream_buffer.h>

// Lock-service status codes sent to the BLE remote client.
static const uint8_t LOCK_STATUS_UNLOCKED = 0;
static const uint8_t LOCK_STATUS_LOCKED   = 1;
static const uint8_t LOCK_STATUS_BAD_PIN  = 2;
static const uint8_t LOCK_STATUS_NO_PIN   = 3;

// BLE device name exposed by the VESC-Tool NUS bridge.
extern const char* const kBtDeviceName;

// Runtime state readable from other translation units.
extern bool               btBridgeActive;
extern volatile bool      btClientConnected;
extern bool               lockBleActive;

// Public API ----------------------------------------------------------------

// Start / stop the VESC Tool NUS bridge (BLE).
void startBtBridge();
void stopBtBridge();

// Start / stop the remote lock BLE service.
void startLockBleService();
void stopLockBleService();

// Send (and optionally notify) the current lock status to a connected client.
void notifyLockBleStatus(uint8_t status);

// Process any pending BLE lock command received from a remote client.
// Must be called from the main loop / UI task.
void processLockBleCommand();
