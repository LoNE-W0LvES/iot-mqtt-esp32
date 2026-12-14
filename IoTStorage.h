/**
 * IoTStorage: flash (NVS) storage for an IoT device
 *
 * Keeps WiFi credentials, device credentials (deviceId, hardwareId, dashboard
 * login) and any named string/number values across reboots and power cuts.
 * Also reads the device key and server the website's starter firmware saved
 * (dev_key, srv_url, mqtt_host); those are never overwritten from here.
 * Every call opens and closes the namespace, so nothing is left half-written.
 *
 * ESP32 only (Preferences). Key names are at most 15 characters.
 */

#ifndef IOT_STORAGE_H
#define IOT_STORAGE_H

#include <Arduino.h>

class IoTStorage {
public:
  /** @param namespaceName NVS namespace, max 15 characters */
  explicit IoTStorage(const char* namespaceName = "iot_device");

  /** Check the flash is usable. Call once in setup(). */
  bool begin();

  /** Factory reset. Every local token and credential stops working at once: until
   *  the server has confirmed the reset, the token comes from a random key.
   *  Erases the saved IoTHandler settings and this namespace, except the starter firmware's provisioning
   *  (dev_key, dev_id, hw_id, srv_url, mqtt_host, mqtt_port) and the local
   *  token number when a device key exists */
  void clearAll();

  // ----- Factory reset report -----
  // A random id while the server doesn't yet know this device was factory
  // reset (clearAll) or freshly flashed. IoTMQTT sends it in the online status,
  // the server removes the device's users and confirms, IoTHandler clears it.
  // A firmware update keeps the flash, so it never looks like a reset.
  static String pendingReset(const char* namespaceName = "iot_device");
  /** True if this was the open reset (it is closed now) */
  static bool resetReported(const String& id, const char* namespaceName = "iot_device");
  static String newResetId();

  // ----- Local token number -----
  // Set by the server when someone loses access (see IoTLocalAuth.h). 0 = none yet.
  // Kept by clearAll(): going back to 0 would let old tokens in again.
  static constexpr uint32_t LOCAL_REV_MAX = 999999999UL;
  uint32_t localRev();
  bool saveLocalRev(uint32_t rev);

  // ----- Factory reset time -----
  // Set by clearAll(): Unix ms, or RESET_TIME_UNKNOWN without a clock. 0 = never
  // reset. IoTHandler refuses settings from the server that are older than this.
  static constexpr uint64_t RESET_TIME_UNKNOWN = 1;
  uint64_t resetTime();
  void saveResetTime(uint64_t unixMs);

  /** Last trusted time (Unix s), 0 = none (IoTLocalAuth::noteTime) */
  uint32_t lastTime();
  void saveLastTime(uint32_t unixSeconds);

  // ----- Offline claim (DeviceCode/docs/local-access.md) -----
  // Someone made this device theirs over the local network: their email for the
  // server, and the key their phone made, which replaces the device key for the
  // local token. Kept until the server answers (sys/set claimSeen) or a reset.
  bool saveClaim(const String& id, const String& key, const String& email);
  bool loadClaim(String& id, String& key, String& email);
  void clearClaim();

  /** Hardware random bytes, also good before WiFi starts */
  static void fillRandom(uint8_t* buf, size_t len);

  // ----- Provisioning written by the website's starter firmware (read-only) -----
  // dev_key is never written or erased through this class.
  bool hasDeviceKey();
  String loadDeviceKey();
  String loadServerUrl();   // e.g. "http://192.168.1.4:3000", empty if not set
  String loadMqttHost();    // broker host, empty if not set

  // ----- WiFi credentials -----
  void saveWiFiCredentials(const String& ssid, const String& password);
  bool loadWiFiCredentials(String& ssid, String& password);
  bool hasWiFiCredentials();
  void clearWiFiCredentials();

  // ----- Device credentials (from the dashboard) -----
  void saveDeviceCredentials(const String& deviceId, const String& hardwareId,
                             const String& username, const String& password);
  bool loadDeviceCredentials(String& deviceId, String& hardwareId,
                             String& username, String& password);
  bool hasDeviceCredentials();
  void clearDeviceCredentials();

  // ----- Generic values -----
  bool saveString(const char* key, const String& value);
  String loadString(const char* key, const String& defaultValue = "");
  void saveBool(const char* key, bool value);
  bool loadBool(const char* key, bool defaultValue = false);
  void saveUInt64(const char* key, uint64_t value);
  uint64_t loadUInt64(const char* key, uint64_t defaultValue = 0);
  bool hasKey(const char* key);
  void remove(const char* key);

private:
  char _ns[16];
  bool _ready;
};

#endif  // IOT_STORAGE_H
