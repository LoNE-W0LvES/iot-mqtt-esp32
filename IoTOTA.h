/**
 * IoTOTA: firmware updates from the IoT Hub server
 *
 * The website builds and releases firmware (Project -> Firmware). This class
 * checks GET /api/device/firmware/latest and installs a newer build:
 *   - once after MQTT connects,
 *   - every checkInterval (6 h by default),
 *   - right away when the server pings devices/<deviceId>/ota (on release).
 *
 * The server decides whether this device should update (auto-update enabled
 * on the device, or a forced update). Beta firmware only reaches devices in
 * beta mode. onBeforeUpdate lets the sketch postpone an install, for example
 * while a pump is running.
 *
 *   IoTOTA ota(mqtt);
 *   setup(): ota.begin();                       // version from FIRMWARE_VERSION
 *   loop():  ota.loop();
 */

#ifndef IOT_OTA_H
#define IOT_OTA_H

#include <Arduino.h>
#include <functional>
#include "IoTMQTT.h"

class IoTOTA {
public:
  /** return false to postpone (checked again at the next check) */
  typedef std::function<bool(const String& newVersion)> BeforeUpdateCallback;
  typedef std::function<void(size_t done, size_t total)> ProgressCallback;

  explicit IoTOTA(IoTMQTT& mqtt);

  /** @param currentVersion defaults to FIRMWARE_VERSION (set by the website build) */
  void begin(const char* currentVersion = nullptr);

  void setCheckInterval(unsigned long ms) { _interval = ms; }
  void onBeforeUpdate(BeforeUpdateCallback cb) { _before = cb; }
  void onProgress(ProgressCallback cb) { _progress = cb; }

  /** Call every loop(); does nothing until a check is due */
  void loop();

  /** Check now and install if the server says so. Returns true if an update was installed (then restarts). */
  bool checkNow();

  const String& lastResult() const { return _lastResult; }
  const char* currentVersion() const { return _current; }

private:
  IoTMQTT& _mqtt;
  char _current[24];
  unsigned long _interval;
  unsigned long _lastCheck;
  bool _checkedSinceConnect;
  bool _wasConnected;
  String _lastResult;
  BeforeUpdateCallback _before;
  ProgressCallback _progress;

  bool install(const String& url, size_t expectedSize, const String& version);
};

#endif  // IOT_OTA_H
