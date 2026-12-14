/**
 * IoTSyncManager implementation
 */

#include "IoTSyncManager.h"
#include <time.h>
#include <sys/time.h>

// Anything earlier means the clock was never set (ESP32 boots at 1970)
#define IOT_VALID_EPOCH_S 1600000000L

IoTSyncManager::IoTSyncManager(IoTStorage& storage)
  : _storage(storage), _serverOnline(false), _ntpStarted(false) {}

void IoTSyncManager::begin() {}

void IoTSyncManager::syncWithNTP() {
  // UTC; the server stores Unix milliseconds
  configTime(0, 0, "pool.ntp.org", "time.google.com", "time.nist.gov");
  if (!_ntpStarted) Serial.println("[Sync] NTP time sync started");
  _ntpStarted = true;
}

void IoTSyncManager::setServerTime(uint64_t unixMs) {
  if (unixMs < (uint64_t)IOT_VALID_EPOCH_S * 1000ULL) return;
  struct timeval tv;
  tv.tv_sec = (time_t)(unixMs / 1000ULL);
  tv.tv_usec = (suseconds_t)((unixMs % 1000ULL) * 1000ULL);
  settimeofday(&tv, nullptr);
  Serial.printf("[Sync] Clock set: %llu ms\n", (unsigned long long)unixMs);
}

uint64_t IoTSyncManager::getCurrentTimestamp() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  if (tv.tv_sec < IOT_VALID_EPOCH_S) return 0;
  return (uint64_t)tv.tv_sec * 1000ULL + (uint64_t)(tv.tv_usec / 1000);
}

bool IoTSyncManager::isTimeSynced() {
  return getCurrentTimestamp() != 0;
}

void IoTSyncManager::setServerOnline(bool online) {
  if (online != _serverOnline) {
    Serial.printf("[Sync] Server %s\n", online ? "online" : "offline");
  }
  _serverOnline = online;
}
