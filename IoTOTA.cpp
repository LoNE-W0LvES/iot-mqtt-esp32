/**
 * IoTOTA implementation (ESP32: HTTPClient + Update)
 */

#include "IoTOTA.h"

#if defined(ESP32)
#include <HTTPClient.h>
#include <Update.h>
#include <WiFi.h>

#define OTA_DEFAULT_INTERVAL_MS (6UL * 60UL * 60UL * 1000UL)
#define OTA_FIRST_CHECK_DELAY_MS 15000UL  // let MQTT settle after connecting

IoTOTA::IoTOTA(IoTMQTT& mqtt)
  : _mqtt(mqtt), _interval(OTA_DEFAULT_INTERVAL_MS), _lastCheck(0),
    _checkedSinceConnect(false), _wasConnected(false) {
  _current[0] = '\0';
}

void IoTOTA::begin(const char* currentVersion) {
  const char* v = currentVersion;
#ifdef FIRMWARE_VERSION
  if (!v || !v[0]) v = FIRMWARE_VERSION;
#endif
  if (!v || !v[0]) v = _mqtt.getFirmwareVersion();
  strncpy(_current, v ? v : "", sizeof(_current) - 1);
  _current[sizeof(_current) - 1] = '\0';
  if (_current[0]) _mqtt.setFirmwareVersion(_current);
  Serial.printf("[OTA] Running firmware %s\n", _current[0] ? _current : "(unknown version)");
}

void IoTOTA::loop() {
  bool connected = _mqtt.isConnected();
  if (connected && !_wasConnected) {
    _checkedSinceConnect = false;
    _lastCheck = millis();  // first check a little after connecting
  }
  _wasConnected = connected;
  if (!connected) return;

  bool ping = _mqtt.takeUpdateRequest();
  bool firstDue = !_checkedSinceConnect && millis() - _lastCheck >= OTA_FIRST_CHECK_DELAY_MS;
  bool periodicDue = _checkedSinceConnect && millis() - _lastCheck >= _interval;
  if (!(ping || firstDue || periodicDue)) return;

  _checkedSinceConnect = true;
  _lastCheck = millis();
  checkNow();
}

bool IoTOTA::checkNow() {
  if (WiFi.status() != WL_CONNECTED) {
    _lastResult = "no WiFi";
    return false;
  }

  String url = String(_mqtt.getServerUrl()) + "/api/device/firmware/latest?deviceId=" + _mqtt.getDeviceId();
  HTTPClient http;
  _mqtt.httpBegin(http, url);
  http.setTimeout(10000);
  const char* token = _mqtt.getToken();
  if (token && token[0]) http.addHeader("Authorization", String("Bearer ") + token);
  int code = http.GET();
  String body = code > 0 ? http.getString() : String();
  http.end();

  if (code != 200) {
    _lastResult = "check failed (HTTP " + String(code) + ")";
    Serial.printf("[OTA] %s\n", _lastResult.c_str());
    return false;
  }

  IOT_JSON_DOC(doc);
  if (deserializeJson(doc, body)) {
    _lastResult = "bad reply";
    return false;
  }

  bool available = doc["updateAvailable"] | false;
  bool should = (doc["shouldUpdate"] | false) || (doc["forceUpdate"] | false);
  String version = doc["firmware"]["version"] | "";
  String download = doc["firmware"]["downloadUrl"] | "";
  size_t size = doc["firmware"]["fileSize"] | 0;

  if (!available || !version.length() || version == _current) {
    _lastResult = "up to date";
    return false;
  }
  if (!should) {
    _lastResult = "update " + version + " available (auto-update is off for this device)";
    Serial.printf("[OTA] %s\n", _lastResult.c_str());
    return false;
  }
  if (_before && !_before(version)) {
    _lastResult = "update " + version + " postponed by the sketch";
    Serial.printf("[OTA] %s\n", _lastResult.c_str());
    return false;
  }

  if (download.startsWith("/")) download = String(_mqtt.getServerUrl()) + download;
  return install(download, size, version);
}

bool IoTOTA::install(const String& url, size_t expectedSize, const String& version) {
  Serial.printf("[OTA] Installing %s -> %s\n", _current, version.c_str());

  HTTPClient http;
  _mqtt.httpBegin(http, url);
  http.setTimeout(30000);
  const char* token = _mqtt.getToken();
  if (token && token[0]) http.addHeader("Authorization", String("Bearer ") + token);
  int code = http.GET();
  if (code != 200) {
    _lastResult = "download failed (HTTP " + String(code) + ")";
    Serial.printf("[OTA] %s\n", _lastResult.c_str());
    http.end();
    return false;
  }

  int len = http.getSize();
  size_t total = len > 0 ? (size_t)len : expectedSize;
  if (!Update.begin(total > 0 ? total : UPDATE_SIZE_UNKNOWN)) {
    _lastResult = String("not enough space: ") + Update.errorString();
    Serial.printf("[OTA] %s\n", _lastResult.c_str());
    http.end();
    return false;
  }

  WiFiClient* stream = http.getStreamPtr();
  uint8_t buf[1024];
  size_t written = 0;
  unsigned long lastData = millis();
  while (http.connected() && (total == 0 || written < total)) {
    size_t avail = stream->available();
    if (avail) {
      int n = stream->readBytes(buf, avail > sizeof(buf) ? sizeof(buf) : avail);
      if (n <= 0) break;
      if (Update.write(buf, n) != (size_t)n) break;
      written += n;
      lastData = millis();
      if (_progress) _progress(written, total);
    } else if (millis() - lastData > 20000) {
      break;  // stalled
    } else {
      delay(1);
    }
  }
  http.end();

  if (!Update.end(true) || (total && written != total)) {
    _lastResult = String("install failed: ") + Update.errorString();
    Serial.printf("[OTA] %s (%u of %u bytes)\n", _lastResult.c_str(), (unsigned)written, (unsigned)total);
    return false;
  }

  Serial.printf("[OTA] Installed %s (%u bytes), restarting\n", version.c_str(), (unsigned)written);
  _lastResult = "installed " + version;
  delay(500);
  ESP.restart();
  return true;
}

#endif  // ESP32
