#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// Shared telemetry structure exchanged between the VESC task and the UI task.
struct SharedTelemetry {
  bool vesc_online;
  unsigned long lastVescUpdate;

  float disp_voltage;

  float disp_currentA;
  float disp_powerW;
  float disp_speedKmh;
  float start_ah;
  float start_wh;
  float disp_trip_km;
  int   disp_batPercent;

  int   disp_tempMosfet;
  int   disp_tempMotor;

  float disp_ampHours;
  float disp_wattHours;

  float trip_km;
  float tripMaxSpeedKmh;
  float tripMaxPowerW;
  float tripMaxCurrentA;

  float allTimeSpeed;
  float allTimePower;
  float allTimeCurrent;
  float allTimeFetTemp;
  float allTimeMotTemp;
  float allTimeOdoKm;

  int primaryFault;
  int secondaryFault;
  float primaryTempMotor;
  float primaryTempMosfet;
  float secondaryTempMotor;
  float secondaryTempMosfet;
  bool secondaryOnline;
  int secondaryCanId;

  unsigned long lastRecordSave;
  bool pendingRecordSave;
  int32_t start_tachometer;
};

extern SemaphoreHandle_t telemetryMutex;
extern SharedTelemetry   telemetry;
