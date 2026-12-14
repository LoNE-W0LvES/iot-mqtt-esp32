/**
 * IoTMQTT Library for ESP32
 *
 * Universal MQTT library for ESP32 IoT devices
 * Similar to Blynk - simple API for device communication
 *
 * Version: 3.3.0
 */

#ifndef IOT_MQTT_H
#define IOT_MQTT_H

#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>

// Timestamps are Unix milliseconds and need 64-bit integers in JSON
#ifndef ARDUINOJSON_USE_LONG_LONG
#define ARDUINOJSON_USE_LONG_LONG 1
#endif
#include <ArduinoJson.h>

// ArduinoJson v6/v7: a dynamic document
#ifndef IOT_JSON_DOC
#if ARDUINOJSON_VERSION_MAJOR >= 7
#define IOT_JSON_DOC(name) JsonDocument name
#else
#define IOT_JSON_DOC(name) DynamicJsonDocument name(IOT_JSON_CAPACITY)
#endif
#endif
#include <HTTPClient.h>
#if defined(ESP32)
#include <WiFiClientSecure.h>
#define IOT_HAS_TLS 1
#else
#define IOT_HAS_TLS 0
#endif
#include "IoTCerts.h"
#include <time.h>
#include <functional>

#define IOT_MQTT_VERSION "3.3.0"

// Project channels (onChannel): IoTHandler uses one per section plus sys/set
#ifndef IOT_MAX_CHANNELS
#define IOT_MAX_CHANNELS 12
#endif

// MQTT packet buffer: a full section is far larger than PubSubClient's
// 256-byte default
#ifndef IOT_MQTT_BUFFER_SIZE
#define IOT_MQTT_BUFFER_SIZE 4096
#endif

// Forecast slots kept in RAM (288 = 24 h of 5-minute slots, about 1.2 KB)
#ifndef IOT_FORECAST_MAX_SLOTS
#define IOT_FORECAST_MAX_SLOTS 288
#endif

// JSON capacity for parsing a forecast (only used with ArduinoJson v6)
#ifndef IOT_FORECAST_JSON_CAPACITY
#define IOT_FORECAST_JSON_CAPACITY 12288
#endif

// Flash (beginFromStorage). ESP32: Preferences (NVS).
#if defined(ESP32)
#define IOT_HAS_STORAGE 1
#else
#define IOT_HAS_STORAGE 0
#endif

// JSON document capacity (only used with ArduinoJson v6)
#ifndef IOT_JSON_CAPACITY
#define IOT_JSON_CAPACITY 2048
#endif

// Callback types
typedef void (*ForecastCallback)();
// A whole channel message as received (used by IoTHandler)
typedef std::function<void(const String& json)> DocumentCallback;

class IoTMQTT {
public:
  /**
   * Constructor
   * @param server Server URL, e.g. "https://iot-hub.mooo.com" (https:// = TLS)
   * @param mqttBroker MQTT broker host name, e.g. "iot-hub.mooo.com" (TLS needs
   *                   the name on the certificate, not an IP address)
   * @param mqttPort MQTT broker port: 8883 = MQTT over TLS, 1883 = plain
   */
  IoTMQTT(const char* server, const char* mqttBroker, int mqttPort = 1883);

  /**
   * Initialize with device credentials
   * @param deviceId Device ID from dashboard
   * @param hardwareId Hardware ID (unique per device)
   * @param username User email
   * @param password User password
   */
  void begin(const char* deviceId, const char* hardwareId,
             const char* username, const char* password);

  /**
   * Initialize with a per-device key (POST /api/device-auth/key).
   * @param deviceKey  Device key from the dashboard ("dk_...")
   * @param hardwareId Hardware ID the key was first used with (see chipHardwareId())
   * @param deviceId   Optional; the server's reply fills it in either way
   */
  void beginWithKey(const char* deviceKey, const char* hardwareId, const char* deviceId = "");

  /**
   * Initialize from what the website's starter firmware saved in flash
   * (NVS namespace "iot_device"): dev_key, hw_id, dev_id, srv_url, mqtt_host,
   * mqtt_port. Without mqtt_port: 8883 (TLS) for an https:// server, else 1883.
   * Server and broker from flash replace the ones given to the constructor.
   * @return true if a device key was found (key login is used), false if
   *         not (nothing changed; call begin() with email/password instead)
   */
  bool beginFromStorage(const char* namespaceName = "iot_device");

  /** Change server URL and MQTT broker (port <= 0 keeps the current port) */
  void setServer(const char* server, const char* mqttBroker, int mqttPort = 0);

  /** MQTT over TLS port. Using it turns TLS on for MQTT. */
  static const int MQTT_TLS_PORT = 8883;

  /**
   * Root certificates (PEM, one or more) trusted for https:// and MQTT over TLS.
   * Default: IOT_ROOT_CA from IoTCerts.h (Let's Encrypt ISRG Root X1 + X2).
   * The pointer must stay valid (use a static/global string).
   */
  void setCACert(const char* pem);

  /**
   * Start an HTTP request on the right client: https:// URLs go over TLS and
   * the server certificate is checked against the root certificates.
   * Use instead of http.begin(url); call http.end() as usual.
   */
  bool httpBegin(HTTPClient& http, const String& url);

  /** True when MQTT runs over TLS (port MQTT_TLS_PORT) */
  bool mqttUsesTls() const { return _mqttTls; }

  /** True when logging in with a device key instead of email/password */
  bool usesDeviceKey() const { return _deviceKey[0] != '\0'; }

  /** This chip's hardware ID as the starter firmware writes it: "esp-%04X%08X" of the eFuse MAC */
  static String chipHardwareId();

  /**
   * Connect to WiFi (blocks up to ~10s) and start NTP time sync
   */
  bool connectWiFi(const char* ssid, const char* password);

  /**
   * Main loop - call this in loop()
   */
  void run();

  // ========== CHANNELS ==========

  /**
   * Project channel: subscribe to devices/<deviceId>/<channel> on every
   * connect and get each message as raw JSON (retained ones arrive right after
   * connecting). Up to IOT_MAX_CHANNELS. The channel may have a sub-level
   * ("settings/set"). Publish with publish(channel, doc). Call before the
   * first connect. IoTHandler registers its sections here.
   */
  bool onChannel(const char* channel, DocumentCallback callback);

  /**
   * Name something this firmware can do. Sent as
   * "features": [...] in the retained "online" status message, so the server
   * can adapt. Call before the first connect.
   */
  void addFeature(const char* name);

  /**
   * Publish a JSON document to devices/<deviceId>/<channel>
   * @param channel e.g. a section key
   */
  bool publish(const char* channel, JsonDocument& doc, bool retained = true);

  // ========== FORECAST (from ML inference scripts) ==========
  //
  // The server sends a forecast to devices/<deviceId>/forecast: predicted use for
  // each slot (e.g. 144 slots of 10 minutes = the next 24 hours), plus how much
  // the pump refills per slot. It is kept in RAM only (no flash writes) and
  // replaced by every new forecast. The message is retained on the broker, so
  // after a reboot the latest one arrives again on connect.
  // While offline the device keeps using the last forecast until it runs out.

  /** True when a forecast covers the current time (needs NTP time) */
  bool hasForecast();

  /** Predicted use between fromEpoch (Unix seconds) and fromEpoch + seconds */
  float forecastUse(uint32_t fromEpoch, uint32_t seconds);

  /** Predicted use over the next `minutes` from now (0 without a forecast) */
  float forecastUseNext(uint16_t minutes);

  /** Pump refill per slot learned by training, or NAN if the forecast has none */
  float forecastFill();

  uint32_t forecastStart();       // Unix seconds of slot 0
  uint16_t forecastStep();        // seconds per slot
  uint16_t forecastSlots();       // number of slots
  uint32_t forecastGenerated();   // when the server made it (Unix seconds)
  uint32_t forecastEnd();         // Unix seconds when it runs out

  /**
   * The lower threshold raised for predicted demand.
   *
   * Your lowerThreshold is the hard minimum (keep it in flash). Before a rush
   * this returns a higher level: the lowest level from which the tank can start
   * filling one slot from now and still stay above lowerThreshold + margin for
   * the next horizonMinutes, given the forecast use and the pump's fill rate.
   * The result is capped at maxThreshold (your middle threshold).
   *
   * Returns lowerThreshold itself when there is no forecast (none received, or
   * it ran out) or when no rush is coming, so the normal rules take over.
   * Start the pump when level <= the returned value.
   */
  float forecastLowerThreshold(float lowerThreshold, float maxThreshold,
                               uint16_t horizonMinutes = 180, float margin = 2.0f);

  /**
   * Start the pump early because of predicted demand?
   * Same as: level > lowerThreshold && level <= forecastLowerThreshold(...)
   */
  bool shouldStartPumpEarly(float level, float lowerThreshold, float middleThreshold,
                            uint16_t horizonMinutes = 180, float margin = 2.0f);

  /** Called whenever a new forecast arrives */
  void onForecastUpdate(ForecastCallback callback);

  // ========== UTILITY FUNCTIONS ==========

  bool isConnected();
  const char* getToken();
  const char* getServerUrl() const { return _server; }
  const char* getDeviceId() const { return _deviceId; }

  /**
   * Firmware version reported in the retained status message (the dashboard
   * shows it and the update check compares against it). Defaults to the
   * FIRMWARE_VERSION build flag, which the website sets when it compiles.
   */
  void setFirmwareVersion(const char* version);
  const char* getFirmwareVersion() const { return _firmwareVersion; }

  /** Project schema hash (IOT_SCHEMA_HASH), sent as "schema" in the status message */
  void setSchemaHash(const char* hash);
  const char* getSchemaHash() const { return _schemaHash; }

  /** Section message format the device speaks, sent as "proto" in the status
   *  message (IoTHandler sets 2 = compact). 0 = not sent (v1). */
  void setWireProtocol(uint8_t proto) { _proto = proto; }
  uint8_t getWireProtocol() const { return _proto; }

  /** True once after the server pinged devices/<id>/ota ("new firmware, check now") */
  bool takeUpdateRequest() {
    bool r = _otaRequested;
    _otaRequested = false;
    return r;
  }
  void setDebug(bool enable);

  /** Current Unix time in milliseconds, or 0 if NTP has not synced yet */
  uint64_t getTimestamp();

  /** True once NTP time is available */
  bool isTimeSynced();

  /** Send the retained "online" status again (done on every connect) */
  bool publishStatus();

  /** Send a claim made over the local network (done on every connect until the
   *  server confirms it). Not retained: it holds the person's email. */
  bool publishClaim();

  /** Force a fresh login on the next run() (e.g., after credentials change) */
  void reauthenticate();

private:
  // Server and MQTT configuration
  char _server[128];
  char _mqttBroker[64];
  int _mqttPort;

  // Device credentials
  char _deviceId[128];
  char _hardwareId[64];
  char _username[64];
  char _password[64];
  char _deviceKey[64];  // "dk_..." when using key login, else empty

  void initClient();
  bool authenticateWithKey();

  // JWT token
  char _jwtToken[768];
  bool _authenticated;

  // WiFi and MQTT clients
  WiFiClient _wifiClient;
  PubSubClient _mqttClient;
#if IOT_HAS_TLS
  WiFiClientSecure _mqttTlsClient;  // MQTT on port 8883
  WiFiClientSecure _httpsClient;    // https:// requests (one at a time)
#endif
  const char* _caCert;
  bool _mqttTls;

  // Callbacks
  String _channelNames[IOT_MAX_CHANNELS];
  DocumentCallback _channelCallbacks[IOT_MAX_CHANNELS];
  uint8_t _channelCount = 0;
  String _features;  // comma-separated
  ForecastCallback _forecastCallback;

  char _firmwareVersion[24];
  char _schemaHash[12];
  uint8_t _proto = 0;
  char _storageNs[16] = "iot_device";  // NVS namespace (beginFromStorage)
  volatile bool _otaRequested;

  // Forecast (RAM only)
  float _fcUse[IOT_FORECAST_MAX_SLOTS];
  uint32_t _fcStart;
  uint16_t _fcStep;
  uint16_t _fcCount;
  float _fcFill;
  uint32_t _fcGenerated;

  // Timing
  unsigned long _lastReconnect;
  unsigned long _retryDelay;
  bool _ntpStarted;

  // Debug
  bool _debug;

  // Internal functions
  bool authenticate();
  bool connectMQTT();
  void subscribeMQTT();
  void startTimeSync();
  void mqttCallback(char* topic, byte* payload, unsigned int length);
  static void staticMqttCallback(char* topic, byte* payload, unsigned int length);

  void handleForecast(const byte* payload, unsigned int length);
  bool publishJson(const String& topic, JsonDocument& doc, bool retained);

  static void copyString(char* dest, const char* src, size_t size);

  void printDebug(const char* message);
  void printDebugf(const char* format, ...);

  // Static instance for callback
  static IoTMQTT* _instance;
};

#endif // IOT_MQTT_H
