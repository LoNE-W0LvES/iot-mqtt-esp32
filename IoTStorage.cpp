/**
 * IoTStorage implementation (ESP32 Preferences / NVS)
 */

#include "IoTStorage.h"

#if defined(ESP32)
#include <Preferences.h>
#include <WiFi.h>
#include <bootloader_random.h>
#include <esp_random.h>
#include <sys/time.h>

// Key names (kept from the earlier arduino-iot-device library so saved
// WiFi settings survive the upgrade)
#define K_WIFI_SET  "wifi_configured"
#define K_WIFI_SSID "wifi_ssid"
#define K_WIFI_PASS "wifi_pass"
#define K_DEV_SET   "dev_configured"
#define K_DEV_ID    "dev_id"
#define K_HW_ID     "hw_id"
#define K_DASH_USER "dash_user"
#define K_DASH_PASS "dash_pass"
// Written by the website's starter firmware. Read-only here.
#define K_DEV_KEY   "dev_key"
#define K_SRV_URL   "srv_url"
#define K_MQTT_HOST "mqtt_host"
// Factory reset the server hasn't confirmed yet; "" = nothing to report
#define K_RESET_ID  "reset_id"
#define K_MQTT_PORT "mqtt_port"  // int
#define K_LOCAL_REV "local_rev"  // uint32
#define K_RESET_AT  "reset_at"   // uint64
#define K_CLAIM_ID  "claim_id"
#define K_CLAIM_KEY "claim_key"
#define K_CLAIM_MAIL "claim_email"
#define K_INTERIM   "loc_tmp"    // random local key between a factory reset and its confirmation
#define K_LAST_TIME "last_time"  // uint32, see IoTLocalAuth::noteTime
#define NS_SECTIONS "iot_sec"    // IoTHandler's saved settings

// The device key is never written or erased by project firmware
static bool isProtectedKey(const char* key) {
  return key && strcmp(key, K_DEV_KEY) == 0;
}

IoTStorage::IoTStorage(const char* namespaceName) : _ready(false) {
  strncpy(_ns, namespaceName && namespaceName[0] ? namespaceName : "iot_device", sizeof(_ns) - 1);
  _ns[sizeof(_ns) - 1] = '\0';
}

bool IoTStorage::begin() {
  Preferences p;
  _ready = p.begin(_ns, false);  // creates the namespace on first boot
  if (_ready) {
    if (!p.isKey(K_RESET_ID)) {
      // First start with this key: a device already in use was only updated
      bool inUse = p.isKey(K_WIFI_SET) || p.isKey(K_DEV_SET) || p.isKey(K_DEV_KEY);
      p.putString(K_RESET_ID, inUse ? String("") : newResetId());
    }
    p.end();
  }
  else Serial.println("[Storage] NVS could not be opened");
  return _ready;
}

void IoTStorage::clearAll() {
  // Keeps what the starter firmware provisioned (key, ids, server); erases the rest
  static const char* keep[] = {K_DEV_KEY, K_DEV_ID, K_HW_ID, K_SRV_URL, K_MQTT_HOST};
  const size_t n = sizeof(keep) / sizeof(keep[0]);
  Preferences p;
  if (!p.begin(_ns, false)) return;
  bool hasKey = p.isKey(K_DEV_KEY);
  String saved[n];
  bool present[n];
  int port = hasKey && p.isKey(K_MQTT_PORT) ? p.getInt(K_MQTT_PORT, 0) : 0;
  uint32_t rev = hasKey && p.isKey(K_LOCAL_REV) ? p.getUInt(K_LOCAL_REV, 0) : 0;
  for (size_t i = 0; i < n; i++) {
    present[i] = hasKey && p.isKey(keep[i]);
    if (present[i]) saved[i] = p.getString(keep[i], "");
  }
  uint32_t lastTime = p.isKey(K_LAST_TIME) ? p.getUInt(K_LAST_TIME, 0) : 0;
  p.clear();
  if (hasKey) p.putString(K_INTERIM, newResetId() + newResetId());
  if (lastTime) p.putUInt(K_LAST_TIME, lastTime);
  for (size_t i = 0; i < n; i++) {
    if (present[i]) p.putString(keep[i], saved[i]);
  }
  if (port > 0) p.putInt(K_MQTT_PORT, port);
  if (rev) p.putUInt(K_LOCAL_REV, rev);
  p.putString(K_RESET_ID, newResetId());
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  p.putULong64(K_RESET_AT, tv.tv_sec > 1600000000L
      ? (uint64_t)tv.tv_sec * 1000ULL + tv.tv_usec / 1000 : RESET_TIME_UNKNOWN);
  p.end();
  if (p.begin(NS_SECTIONS, false)) {
    p.clear();
    p.end();
  }
}

// ----- Factory reset time -----

uint64_t IoTStorage::resetTime() {
  Preferences p;
  if (!p.begin(_ns, true)) return 0;
  uint64_t t = p.isKey(K_RESET_AT) ? p.getULong64(K_RESET_AT, 0) : 0;
  p.end();
  return t;
}

void IoTStorage::saveResetTime(uint64_t unixMs) { saveUInt64(K_RESET_AT, unixMs); }

uint32_t IoTStorage::lastTime() {
  Preferences p;
  if (!p.begin(_ns, true)) return 0;
  uint32_t t = p.isKey(K_LAST_TIME) ? p.getUInt(K_LAST_TIME, 0) : 0;
  p.end();
  return t;
}

void IoTStorage::saveLastTime(uint32_t unixSeconds) {
  Preferences p;
  if (!p.begin(_ns, false)) return;
  p.putUInt(K_LAST_TIME, unixSeconds);
  p.end();
}

// ----- Offline claim -----

bool IoTStorage::saveClaim(const String& id, const String& key, const String& email) {
  Preferences p;
  if (!p.begin(_ns, false)) return false;
  // The key goes last: without it there is no claim (power cut halfway)
  bool ok = p.putString(K_CLAIM_MAIL, email) == email.length()
         && p.putString(K_CLAIM_ID, id) == id.length()
         && p.putString(K_CLAIM_KEY, key) == key.length();
  p.end();
  return ok;
}

bool IoTStorage::loadClaim(String& id, String& key, String& email) {
  Preferences p;
  if (!p.begin(_ns, true)) return false;
  bool has = p.isKey(K_CLAIM_KEY) && p.isKey(K_CLAIM_ID) && p.isKey(K_CLAIM_MAIL);
  if (has) {
    id = p.getString(K_CLAIM_ID, "");
    key = p.getString(K_CLAIM_KEY, "");
    email = p.getString(K_CLAIM_MAIL, "");
  }
  p.end();
  return has && id.length() && key.length() && email.length();
}

void IoTStorage::clearClaim() {
  static const char* keys[] = {K_CLAIM_KEY, K_CLAIM_ID, K_CLAIM_MAIL};
  Preferences p;
  if (!p.begin(_ns, false)) return;
  for (const char* k : keys) if (p.isKey(k)) p.remove(k);
  p.end();
}

// ----- Local token number -----

uint32_t IoTStorage::localRev() {
  Preferences p;
  if (!p.begin(_ns, true)) return 0;
  uint32_t rev = p.isKey(K_LOCAL_REV) ? p.getUInt(K_LOCAL_REV, 0) : 0;
  p.end();
  return rev <= LOCAL_REV_MAX ? rev : 0;
}

bool IoTStorage::saveLocalRev(uint32_t rev) {
  if (!rev || rev > LOCAL_REV_MAX) return false;
  Preferences p;
  if (!p.begin(_ns, false)) return false;
  bool ok = p.putUInt(K_LOCAL_REV, rev) == sizeof(uint32_t);
  p.end();
  return ok;
}

// The hardware RNG only has full entropy while WiFi/BT runs or the bootloader
// entropy source is on, so turn that source on when WiFi is off
void IoTStorage::fillRandom(uint8_t* buf, size_t len) {
  bool wifiOn = WiFi.getMode() != WIFI_OFF;
  if (!wifiOn) bootloader_random_enable();
  esp_fill_random(buf, len);
  if (!wifiOn) bootloader_random_disable();
}

// ----- Factory reset report -----

String IoTStorage::newResetId() {
  // Must not repeat: the server ignores an id it has seen before
  uint32_t r[2];
  fillRandom((uint8_t*)r, sizeof(r));
  char id[17];
  snprintf(id, sizeof(id), "%08lx%08lx", (unsigned long)r[0], (unsigned long)r[1]);
  return String(id);
}

String IoTStorage::pendingReset(const char* namespaceName) {
  Preferences p;
  if (!p.begin(namespaceName, true)) return "";
  String id = p.isKey(K_RESET_ID) ? p.getString(K_RESET_ID, "") : String("");
  p.end();
  return id;
}

bool IoTStorage::resetReported(const String& id, const char* namespaceName) {
  if (!id.length() || pendingReset(namespaceName) != id) return false;
  Preferences p;
  if (!p.begin(namespaceName, false)) return false;
  p.putString(K_RESET_ID, "");
  if (p.isKey(K_INTERIM)) p.remove(K_INTERIM);
  p.end();
  return true;
}

// ----- Provisioning from the starter firmware (read-only) -----

String IoTStorage::loadDeviceKey() { return loadString(K_DEV_KEY, ""); }
bool IoTStorage::hasDeviceKey() { return loadDeviceKey().length() > 0; }
String IoTStorage::loadServerUrl() { return loadString(K_SRV_URL, ""); }
String IoTStorage::loadMqttHost() { return loadString(K_MQTT_HOST, ""); }

// ----- WiFi -----

void IoTStorage::saveWiFiCredentials(const String& ssid, const String& password) {
  Preferences p;
  if (!p.begin(_ns, false)) return;
  p.putString(K_WIFI_SSID, ssid);
  p.putString(K_WIFI_PASS, password);
  p.putBool(K_WIFI_SET, ssid.length() > 0);
  p.end();
}

bool IoTStorage::loadWiFiCredentials(String& ssid, String& password) {
  Preferences p;
  if (!p.begin(_ns, true)) return false;
  bool set = p.getBool(K_WIFI_SET, false);
  if (set) {
    ssid = p.getString(K_WIFI_SSID, "");
    password = p.getString(K_WIFI_PASS, "");
  }
  p.end();
  return set && ssid.length() > 0;
}

bool IoTStorage::hasWiFiCredentials() {
  String ssid, password;
  return loadWiFiCredentials(ssid, password);
}

void IoTStorage::clearWiFiCredentials() {
  Preferences p;
  if (!p.begin(_ns, false)) return;
  p.remove(K_WIFI_SSID);
  p.remove(K_WIFI_PASS);
  p.putBool(K_WIFI_SET, false);
  p.end();
}

// ----- Device credentials -----

void IoTStorage::saveDeviceCredentials(const String& deviceId, const String& hardwareId,
                                       const String& username, const String& password) {
  Preferences p;
  if (!p.begin(_ns, false)) return;
  // With a device key, dev_id and hw_id belong to the key: changing hw_id
  // would make the server refuse the key login (HTTP 409)
  if (!p.isKey(K_DEV_KEY)) {
    p.putString(K_DEV_ID, deviceId);
    p.putString(K_HW_ID, hardwareId);
  }
  p.putString(K_DASH_USER, username);
  p.putString(K_DASH_PASS, password);
  p.putBool(K_DEV_SET, deviceId.length() > 0 && username.length() > 0);
  p.end();
}

bool IoTStorage::loadDeviceCredentials(String& deviceId, String& hardwareId,
                                       String& username, String& password) {
  Preferences p;
  if (!p.begin(_ns, true)) return false;
  deviceId = p.getString(K_DEV_ID, "");
  hardwareId = p.getString(K_HW_ID, "");
  username = p.getString(K_DASH_USER, "");
  password = p.getString(K_DASH_PASS, "");
  p.end();
  return deviceId.length() > 0 && username.length() > 0;
}

bool IoTStorage::hasDeviceCredentials() {
  String d, h, u, pw;
  return loadDeviceCredentials(d, h, u, pw);
}

void IoTStorage::clearDeviceCredentials() {
  Preferences p;
  if (!p.begin(_ns, false)) return;
  if (!p.isKey(K_DEV_KEY)) {  // key-bound ids stay (see saveDeviceCredentials)
    p.remove(K_DEV_ID);
    p.remove(K_HW_ID);
  }
  p.remove(K_DASH_USER);
  p.remove(K_DASH_PASS);
  p.putBool(K_DEV_SET, false);
  p.end();
}

// ----- Generic -----

bool IoTStorage::saveString(const char* key, const String& value) {
  if (isProtectedKey(key)) return false;
  Preferences p;
  if (!p.begin(_ns, false)) return false;
  size_t n = p.putString(key, value);
  p.end();
  return n == value.length();
}

String IoTStorage::loadString(const char* key, const String& defaultValue) {
  Preferences p;
  if (!p.begin(_ns, true)) return defaultValue;
  String v = p.isKey(key) ? p.getString(key, defaultValue) : defaultValue;
  p.end();
  return v;
}

void IoTStorage::saveBool(const char* key, bool value) {
  Preferences p;
  if (!p.begin(_ns, false)) return;
  p.putBool(key, value);
  p.end();
}

bool IoTStorage::loadBool(const char* key, bool defaultValue) {
  Preferences p;
  if (!p.begin(_ns, true)) return defaultValue;
  bool v = p.getBool(key, defaultValue);
  p.end();
  return v;
}

void IoTStorage::saveUInt64(const char* key, uint64_t value) {
  Preferences p;
  if (!p.begin(_ns, false)) return;
  p.putULong64(key, value);
  p.end();
}

uint64_t IoTStorage::loadUInt64(const char* key, uint64_t defaultValue) {
  Preferences p;
  if (!p.begin(_ns, true)) return defaultValue;
  uint64_t v = p.getULong64(key, defaultValue);
  p.end();
  return v;
}

bool IoTStorage::hasKey(const char* key) {
  Preferences p;
  if (!p.begin(_ns, true)) return false;
  bool v = p.isKey(key);
  p.end();
  return v;
}

void IoTStorage::remove(const char* key) {
  if (isProtectedKey(key)) return;
  Preferences p;
  if (!p.begin(_ns, false)) return;
  p.remove(key);
  p.end();
}

#endif  // ESP32
