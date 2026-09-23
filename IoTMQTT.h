/**
 * IoTMQTT Library for ESP32
 *
 * Universal MQTT library for ESP32 IoT devices
 * Similar to Blynk - simple API for device communication
 *
 * Author: Your Name
 * Version: 2.0.0
 */

#ifndef IOT_MQTT_H
#define IOT_MQTT_H

#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>

// Maximum field name length
#define MAX_FIELD_NAME 32
#define MAX_FIELDS 20

// Field data structure
struct FieldData {
  char name[MAX_FIELD_NAME];
  float numberValue;
  bool boolValue;
  char stringValue[64];
  bool isNumber;
  bool isBool;
  bool isString;
  unsigned long lastModified;
  bool isDirty;  // Needs to be sent
};

// Callback types
typedef void (*ControlCallback)(const char* field, JsonVariant value);
typedef void (*ConfigCallback)(const char* field, JsonVariant value);

class IoTMQTT {
public:
  /**
   * Constructor
   * @param server Server URL (e.g., "http://103.136.236.16")
   * @param mqttBroker MQTT broker IP (e.g., "103.136.236.16")
   * @param mqttPort MQTT broker port (default: 1883)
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
   * Connect to WiFi
   * @param ssid WiFi SSID
   * @param password WiFi password
   */
  bool connectWiFi(const char* ssid, const char* password);

  /**
   * Main loop - call this in loop()
   */
  void run();

  // ========== TELEMETRY FUNCTIONS ==========

  /**
   * Set telemetry value (number)
   * @param field Field name (e.g., "waterLevel")
   * @param value Numeric value
   */
  void setTelemetry(const char* field, float value);

  /**
   * Set telemetry value (boolean)
   * @param field Field name (e.g., "pumpStatus")
   * @param value Boolean value
   */
  void setTelemetry(const char* field, bool value);

  /**
   * Send all telemetry data to server
   * @return true if successful
   */
  bool updateTelemetry();

  /**
   * Send single telemetry field to server
   * @param field Field name
   * @param value Numeric value
   * @return true if successful
   */
  bool updateTelemetryField(const char* field, float value);

  /**
   * Send single telemetry field to server (boolean)
   * @param field Field name
   * @param value Boolean value
   * @return true if successful
   */
  bool updateTelemetryField(const char* field, bool value);

  // ========== CONTROL FUNCTIONS ==========

  /**
   * Set control value (number)
   * @param field Field name (e.g., "valvePosition")
   * @param value Numeric value
   */
  void setControl(const char* field, float value);

  /**
   * Set control value (boolean)
   * @param field Field name (e.g., "pumpSwitch")
   * @param value Boolean value
   */
  void setControl(const char* field, bool value);

  /**
   * Get control value (number)
   * @param field Field name
   * @return Current value
   */
  float getControl(const char* field);

  /**
   * Get control value (boolean)
   * @param field Field name
   * @return Current value
   */
  bool getControlBool(const char* field);

  /**
   * Send all control data to server
   * @return true if successful
   */
  bool updateControl();

  /**
   * Send single control field to server
   * @param field Field name
   * @param value Numeric value
   * @return true if successful
   */
  bool updateControlField(const char* field, float value);

  /**
   * Send single control field to server (boolean)
   * @param field Field name
   * @param value Boolean value
   * @return true if successful
   */
  bool updateControlField(const char* field, bool value);

  /**
   * Set callback for control updates from server
   * @param callback Function to call when control update received
   */
  void onControlUpdate(ControlCallback callback);

  // ========== CONFIG FUNCTIONS ==========

  /**
   * Set config value (number)
   * @param field Field name (e.g., "tankHeight")
   * @param value Numeric value
   */
  void setConfig(const char* field, float value);

  /**
   * Set config value (boolean)
   * @param field Field name (e.g., "force_update")
   * @param value Boolean value
   */
  void setConfig(const char* field, bool value);

  /**
   * Set config value (string)
   * @param field Field name (e.g., "tankShape")
   * @param value String value
   */
  void setConfig(const char* field, const char* value);

  /**
   * Get config value (number)
   * @param field Field name
   * @return Current value
   */
  float getConfig(const char* field);

  /**
   * Get config value (boolean)
   * @param field Field name
   * @return Current value
   */
  bool getConfigBool(const char* field);

  /**
   * Get config value (string)
   * @param field Field name
   * @return Current value
   */
  const char* getConfigString(const char* field);

  /**
   * Send all config data to server
   * @return true if successful
   */
  bool updateConfig();

  /**
   * Send single config field to server
   * @param field Field name
   * @param value Numeric value
   * @return true if successful
   */
  bool updateConfigField(const char* field, float value);

  /**
   * Send single config field to server (boolean)
   * @param field Field name
   * @param value Boolean value
   * @return true if successful
   */
  bool updateConfigField(const char* field, bool value);

  /**
   * Send single config field to server (string)
   * @param field Field name
   * @param value String value
   * @return true if successful
   */
  bool updateConfigField(const char* field, const char* value);

  /**
   * Set callback for config updates from server
   * @param callback Function to call when config update received
   */
  void onConfigUpdate(ConfigCallback callback);

  // ========== UTILITY FUNCTIONS ==========

  /**
   * Check if connected to MQTT broker
   * @return true if connected
   */
  bool isConnected();

  /**
   * Get JWT token (for debugging)
   * @return JWT token string
   */
  const char* getToken();

  /**
   * Enable/disable debug output
   * @param enable true to enable
   */
  void setDebug(bool enable);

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

  // JWT token
  char _jwtToken[512];
  bool _authenticated;

  // WiFi and MQTT clients
  WiFiClient _wifiClient;
  PubSubClient _mqttClient;

  // Field storage
  FieldData _telemetryFields[MAX_FIELDS];
  int _telemetryCount;

  FieldData _controlFields[MAX_FIELDS];
  int _controlCount;

  FieldData _configFields[MAX_FIELDS];
  int _configCount;

  // Callbacks
  ControlCallback _controlCallback;
  ConfigCallback _configCallback;

  // Timing
  unsigned long _lastReconnect;
  unsigned long _lastTelemetry;
  int _telemetryInterval;

  // Debug
  bool _debug;

  // Internal functions
  bool authenticate();
  bool connectMQTT();
  void subscribeMQTT();
  void mqttCallback(char* topic, byte* payload, unsigned int length);
  static void staticMqttCallback(char* topic, byte* payload, unsigned int length);

  void handleControlUpdate(JsonDocument& doc);
  void handleConfigUpdate(JsonDocument& doc);

  FieldData* findOrCreateField(FieldData* fields, int& count, const char* name);
  FieldData* findField(FieldData* fields, int count, const char* name);

  bool publishTelemetry(bool allFields);
  bool publishControl(bool allFields);
  bool publishConfig(bool allFields);

  void printDebug(const char* message);
  void printDebugf(const char* format, ...);

  // Static instance for callback
  static IoTMQTT* _instance;
};

#endif // IOT_MQTT_H
