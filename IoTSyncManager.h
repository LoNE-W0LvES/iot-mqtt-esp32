/**
 * IoTSyncManager: device clock and server reachability
 *
 * Every value the device stores carries a Unix-millisecond timestamp so the
 * newest change wins (server, device or local web app). This class keeps the
 * clock: NTP when online, or a time pushed by the local app
 * (POST /timestamp) when there is no internet. Both set the ESP32 system
 * clock, so IoTMQTT::getTimestamp() and this class always agree.
 */

#ifndef IOT_SYNC_MANAGER_H
#define IOT_SYNC_MANAGER_H

#include <Arduino.h>
#include "IoTStorage.h"

class IoTSyncManager {
public:
  explicit IoTSyncManager(IoTStorage& storage);

  void begin();

  /** Start NTP sync (WiFiManager calls this when WiFi connects) */
  void syncWithNTP();

  /** Set the clock from a trusted source (Unix ms), e.g. the local app */
  void setServerTime(uint64_t unixMs);

  /** Unix time in ms, or 0 when the clock has never been set */
  uint64_t getCurrentTimestamp();
  bool isTimeSynced();

  /** Server reachability (set from MQTT connect/disconnect) */
  void setServerOnline(bool online = true);
  void setServerOffline() { setServerOnline(false); }
  bool isServerOnline() const { return _serverOnline; }

  /** Kept for older sketches; nothing to do */
  void update() {}

private:
  IoTStorage& _storage;
  bool _serverOnline;
  bool _ntpStarted;
};

#endif  // IOT_SYNC_MANAGER_H
