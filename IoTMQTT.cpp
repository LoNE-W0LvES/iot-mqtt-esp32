/**
 * IoTMQTT Library Implementation
 */

#include "IoTMQTT.h"

// Static instance for callback
IoTMQTT* IoTMQTT::_instance = nullptr;

IoTMQTT::IoTMQTT(const char* server, const char* mqttBroker, int mqttPort)
  : _mqttClient(_wifiClient), _authenticated(false), _telemetryCount(0),
    _controlCount(0), _configCount(0), _controlCallback(nullptr),
    _configCallback(nullptr), _lastReconnect(0), _lastTelemetry(0),
    _telemetryInterval(5000), _debug(false) {

  strncpy(_server, server, sizeof(_server) - 1);
  strncpy(_mqttBroker, mqttBroker, sizeof(_mqttBroker) - 1);
  _mqttPort = mqttPort;

  _mqttClient.setServer(_mqttBroker, _mqttPort);
  _mqttClient.setCallback(staticMqttCallback);

  // Set static instance for callback
  _instance = this;
}

void IoTMQTT::begin(const char* deviceId, const char* hardwareId,
                          const char* username, const char* password) {
  strncpy(_deviceId, deviceId, sizeof(_deviceId) - 1);
  strncpy(_hardwareId, hardwareId, sizeof(_hardwareId) - 1);
  strncpy(_username, username, sizeof(_username) - 1);
  strncpy(_password, password, sizeof(_password) - 1);

  printDebug("WaterTankMQTT initialized");
}

bool IoTMQTT::connectWiFi(const char* ssid, const char* password) {
  printDebugf("Connecting to WiFi: %s", ssid);

  WiFi.begin(ssid, password);

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 20) {
    delay(500);
    Serial.print(".");
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    printDebugf("WiFi connected! IP: %s", WiFi.localIP().toString().c_str());
    return true;
  } else {
    printDebug("WiFi connection failed");
    return false;
  }
}

void IoTMQTT::run() {
  // Reconnect if needed
  if (!_mqttClient.connected()) {
    unsigned long now = millis();
    if (now - _lastReconnect > 5000) {
      _lastReconnect = now;

      // Authenticate first
      if (!_authenticated) {
        if (authenticate()) {
          connectMQTT();
        }
      } else {
        connectMQTT();
      }
    }
  }

  _mqttClient.loop();
}

bool IoTMQTT::authenticate() {
  if (WiFi.status() != WL_CONNECTED) {
    printDebug("WiFi not connected");
    return false;
  }

  printDebug("Authenticating...");

  HTTPClient http;
  String url = String(_server) + "/api/device-auth/login";

  http.begin(url);
  http.addHeader("Content-Type", "application/json");

  // Build JSON payload
  StaticJsonDocument<256> doc;
  doc["username"] = _username;
  doc["password"] = _password;
  doc["deviceId"] = _deviceId;
  doc["hardwareId"] = _hardwareId;

  String payload;
  serializeJson(doc, payload);

  int httpCode = http.POST(payload);

  if (httpCode == 200) {
    String response = http.getString();
    StaticJsonDocument<512> responseDoc;
    deserializeJson(responseDoc, response);

    const char* token = responseDoc["deviceToken"];
    if (token) {
      strncpy(_jwtToken, token, sizeof(_jwtToken) - 1);
      _authenticated = true;
      printDebug("Authentication successful!");
      http.end();
      return true;
    }
  }

  printDebugf("Authentication failed: %d", httpCode);
  http.end();
  return false;
}

bool IoTMQTT::connectMQTT() {
  if (!_authenticated) {
    printDebug("Not authenticated");
    return false;
  }

  printDebug("Connecting to MQTT...");

  // Client ID
  String clientId = "esp32-";
  clientId += String(_hardwareId);

  // Last Will and Testament
  String willTopic = "devices/" + String(_deviceId) + "/status";
  StaticJsonDocument<128> willDoc;
  willDoc["status"] = "offline";
  willDoc["timestamp"] = millis();
  String willPayload;
  serializeJson(willDoc, willPayload);

  // Connect with username (deviceId) and password (JWT token)
  if (_mqttClient.connect(clientId.c_str(), _deviceId, _jwtToken,
                          willTopic.c_str(), 1, true, willPayload.c_str())) {
    printDebug("MQTT connected!");

    // Subscribe to topics
    subscribeMQTT();

    // Publish online status
    StaticJsonDocument<128> statusDoc;
    statusDoc["status"] = "online";
    statusDoc["timestamp"] = millis();
    String statusPayload;
    serializeJson(statusDoc, statusPayload);

    String statusTopic = "devices/" + String(_deviceId) + "/status";
    _mqttClient.publish(statusTopic.c_str(), statusPayload.c_str(), true);

    return true;
  } else {
    printDebugf("MQTT connection failed, rc=%d", _mqttClient.state());
    return false;
  }
}

void IoTMQTT::subscribeMQTT() {
  String controlTopic = "devices/" + String(_deviceId) + "/control";
  String configTopic = "devices/" + String(_deviceId) + "/config";

  _mqttClient.subscribe(controlTopic.c_str(), 1);
  _mqttClient.subscribe(configTopic.c_str(), 1);

  printDebugf("Subscribed to: %s", controlTopic.c_str());
  printDebugf("Subscribed to: %s", configTopic.c_str());
}

void IoTMQTT::staticMqttCallback(char* topic, byte* payload, unsigned int length) {
  if (_instance) {
    _instance->mqttCallback(topic, payload, length);
  }
}

void IoTMQTT::mqttCallback(char* topic, byte* payload, unsigned int length) {
  printDebugf("Message received: %s", topic);

  // Parse JSON
  StaticJsonDocument<1024> doc;
  DeserializationError error = deserializeJson(doc, payload, length);

  if (error) {
    printDebug("JSON parsing failed");
    return;
  }

  // Determine message type
  String topicStr = String(topic);
  if (topicStr.indexOf("/control") >= 0) {
    handleControlUpdate(doc);
  } else if (topicStr.indexOf("/config") >= 0) {
    handleConfigUpdate(doc);
  }
}

void IoTMQTT::handleControlUpdate(JsonDocument& doc) {
  printDebug("Control update received");

  // Update local control fields
  for (JsonPair kv : doc.as<JsonObject>()) {
    const char* field = kv.key().c_str();
    JsonVariant value = kv.value();

    if (value.is<JsonObject>()) {
      JsonObject fieldObj = value.as<JsonObject>();
      if (fieldObj.containsKey("value")) {
        JsonVariant fieldValue = fieldObj["value"];
        unsigned long lastModified = fieldObj["lastModified"] | millis();

        FieldData* data = findOrCreateField(_controlFields, _controlCount, field);
        if (fieldValue.is<float>() || fieldValue.is<int>()) {
          data->numberValue = fieldValue.as<float>();
          data->isNumber = true;
        } else if (fieldValue.is<bool>()) {
          data->boolValue = fieldValue.as<bool>();
          data->isBool = true;
        }
        data->lastModified = lastModified;
        data->isDirty = false;

        // Call user callback
        if (_controlCallback) {
          _controlCallback(field, fieldValue);
        }
      }
    }
  }
}

void IoTMQTT::handleConfigUpdate(JsonDocument& doc) {
  printDebug("Config update received");

  // Update local config fields
  for (JsonPair kv : doc.as<JsonObject>()) {
    const char* field = kv.key().c_str();

    if (strcmp(field, "_lastModified") == 0) {
      continue;  // Skip timestamp
    }

    JsonVariant value = kv.value();

    if (value.is<JsonObject>()) {
      JsonObject fieldObj = value.as<JsonObject>();
      if (fieldObj.containsKey("value")) {
        JsonVariant fieldValue = fieldObj["value"];

        FieldData* data = findOrCreateField(_configFields, _configCount, field);
        if (fieldValue.is<float>() || fieldValue.is<int>()) {
          data->numberValue = fieldValue.as<float>();
          data->isNumber = true;
        } else if (fieldValue.is<bool>()) {
          data->boolValue = fieldValue.as<bool>();
          data->isBool = true;
        } else if (fieldValue.is<const char*>()) {
          strncpy(data->stringValue, fieldValue.as<const char*>(), sizeof(data->stringValue) - 1);
          data->isString = true;
        }
        data->isDirty = false;

        // Call user callback
        if (_configCallback) {
          _configCallback(field, fieldValue);
        }
      }
    }
  }
}

// ========== TELEMETRY FUNCTIONS ==========

void IoTMQTT::setTelemetry(const char* field, float value) {
  FieldData* data = findOrCreateField(_telemetryFields, _telemetryCount, field);
  data->numberValue = value;
  data->isNumber = true;
  data->isDirty = true;
}

void IoTMQTT::setTelemetry(const char* field, bool value) {
  FieldData* data = findOrCreateField(_telemetryFields, _telemetryCount, field);
  data->boolValue = value;
  data->isBool = true;
  data->isDirty = true;
}

bool IoTMQTT::updateTelemetry() {
  return publishTelemetry(true);
}

bool IoTMQTT::updateTelemetryField(const char* field, float value) {
  setTelemetry(field, value);
  return publishTelemetry(false);
}

bool IoTMQTT::updateTelemetryField(const char* field, bool value) {
  setTelemetry(field, value);
  return publishTelemetry(false);
}

bool IoTMQTT::publishTelemetry(bool allFields) {
  if (!_mqttClient.connected()) {
    printDebug("MQTT not connected");
    return false;
  }

  StaticJsonDocument<1024> doc;

  for (int i = 0; i < _telemetryCount; i++) {
    FieldData* field = &_telemetryFields[i];

    // Skip if not dirty (unless sending all)
    if (!allFields && !field->isDirty) {
      continue;
    }

    JsonObject fieldObj = doc.createNestedObject(field->name);

    if (field->isNumber) {
      fieldObj["value"] = field->numberValue;
    } else if (field->isBool) {
      fieldObj["value"] = field->boolValue;
    }

    field->isDirty = false;
  }

  String payload;
  serializeJson(doc, payload);

  String topic = "devices/" + String(_deviceId) + "/telemetry";

  bool result = _mqttClient.publish(topic.c_str(), payload.c_str(), false);

  if (result) {
    printDebug("Telemetry sent");
  } else {
    printDebug("Telemetry send failed");
  }

  return result;
}

// ========== CONTROL FUNCTIONS ==========

void IoTMQTT::setControl(const char* field, float value) {
  FieldData* data = findOrCreateField(_controlFields, _controlCount, field);
  data->numberValue = value;
  data->isNumber = true;
  data->lastModified = millis();
  data->isDirty = true;
}

void IoTMQTT::setControl(const char* field, bool value) {
  FieldData* data = findOrCreateField(_controlFields, _controlCount, field);
  data->boolValue = value;
  data->isBool = true;
  data->lastModified = millis();
  data->isDirty = true;
}

float IoTMQTT::getControl(const char* field) {
  FieldData* data = findField(_controlFields, _controlCount, field);
  return data ? data->numberValue : 0.0;
}

bool IoTMQTT::getControlBool(const char* field) {
  FieldData* data = findField(_controlFields, _controlCount, field);
  return data ? data->boolValue : false;
}

bool IoTMQTT::updateControl() {
  return publishControl(true);
}

bool IoTMQTT::updateControlField(const char* field, float value) {
  setControl(field, value);
  return publishControl(false);
}

bool IoTMQTT::updateControlField(const char* field, bool value) {
  setControl(field, value);
  return publishControl(false);
}

void IoTMQTT::onControlUpdate(ControlCallback callback) {
  _controlCallback = callback;
}

bool IoTMQTT::publishControl(bool allFields) {
  if (!_mqttClient.connected()) {
    printDebug("MQTT not connected");
    return false;
  }

  StaticJsonDocument<1024> doc;

  for (int i = 0; i < _controlCount; i++) {
    FieldData* field = &_controlFields[i];

    // Skip if not dirty (unless sending all)
    if (!allFields && !field->isDirty) {
      continue;
    }

    JsonObject fieldObj = doc.createNestedObject(field->name);

    if (field->isNumber) {
      fieldObj["value"] = field->numberValue;
    } else if (field->isBool) {
      fieldObj["value"] = field->boolValue;
    }
    fieldObj["lastModified"] = field->lastModified;

    field->isDirty = false;
  }

  String payload;
  serializeJson(doc, payload);

  String topic = "devices/" + String(_deviceId) + "/control";

  bool result = _mqttClient.publish(topic.c_str(), payload.c_str(), true);

  if (result) {
    printDebug("Control sent");
  } else {
    printDebug("Control send failed");
  }

  return result;
}

// ========== CONFIG FUNCTIONS ==========

void IoTMQTT::setConfig(const char* field, float value) {
  FieldData* data = findOrCreateField(_configFields, _configCount, field);
  data->numberValue = value;
  data->isNumber = true;
  data->isDirty = true;
}

void IoTMQTT::setConfig(const char* field, bool value) {
  FieldData* data = findOrCreateField(_configFields, _configCount, field);
  data->boolValue = value;
  data->isBool = true;
  data->isDirty = true;
}

void IoTMQTT::setConfig(const char* field, const char* value) {
  FieldData* data = findOrCreateField(_configFields, _configCount, field);
  strncpy(data->stringValue, value, sizeof(data->stringValue) - 1);
  data->isString = true;
  data->isDirty = true;
}

float IoTMQTT::getConfig(const char* field) {
  FieldData* data = findField(_configFields, _configCount, field);
  return data ? data->numberValue : 0.0;
}

bool IoTMQTT::getConfigBool(const char* field) {
  FieldData* data = findField(_configFields, _configCount, field);
  return data ? data->boolValue : false;
}

const char* IoTMQTT::getConfigString(const char* field) {
  FieldData* data = findField(_configFields, _configCount, field);
  return data ? data->stringValue : "";
}

bool IoTMQTT::updateConfig() {
  return publishConfig(true);
}

bool IoTMQTT::updateConfigField(const char* field, float value) {
  setConfig(field, value);
  return publishConfig(false);
}

bool IoTMQTT::updateConfigField(const char* field, bool value) {
  setConfig(field, value);
  return publishConfig(false);
}

bool IoTMQTT::updateConfigField(const char* field, const char* value) {
  setConfig(field, value);
  return publishConfig(false);
}

void IoTMQTT::onConfigUpdate(ConfigCallback callback) {
  _configCallback = callback;
}

bool IoTMQTT::publishConfig(bool allFields) {
  if (!_mqttClient.connected()) {
    printDebug("MQTT not connected");
    return false;
  }

  StaticJsonDocument<1024> doc;

  for (int i = 0; i < _configCount; i++) {
    FieldData* field = &_configFields[i];

    // Skip if not dirty (unless sending all)
    if (!allFields && !field->isDirty) {
      continue;
    }

    JsonObject fieldObj = doc.createNestedObject(field->name);

    if (field->isNumber) {
      fieldObj["value"] = field->numberValue;
    } else if (field->isBool) {
      fieldObj["value"] = field->boolValue;
    } else if (field->isString) {
      fieldObj["value"] = field->stringValue;
    }

    field->isDirty = false;
  }

  // Add channel-level timestamp
  doc["_lastModified"] = millis();

  String payload;
  serializeJson(doc, payload);

  String topic = "devices/" + String(_deviceId) + "/config";

  bool result = _mqttClient.publish(topic.c_str(), payload.c_str(), true);

  if (result) {
    printDebug("Config sent");
  } else {
    printDebug("Config send failed");
  }

  return result;
}

// ========== UTILITY FUNCTIONS ==========

bool IoTMQTT::isConnected() {
  return _mqttClient.connected();
}

const char* IoTMQTT::getToken() {
  return _jwtToken;
}

void IoTMQTT::setDebug(bool enable) {
  _debug = enable;
}

// ========== INTERNAL FUNCTIONS ==========

FieldData* IoTMQTT::findOrCreateField(FieldData* fields, int& count, const char* name) {
  // Find existing
  FieldData* existing = findField(fields, count, name);
  if (existing) {
    return existing;
  }

  // Create new
  if (count >= MAX_FIELDS) {
    printDebug("Max fields reached!");
    return nullptr;
  }

  FieldData* newField = &fields[count++];
  strncpy(newField->name, name, sizeof(newField->name) - 1);
  newField->numberValue = 0;
  newField->boolValue = false;
  newField->stringValue[0] = '\0';
  newField->isNumber = false;
  newField->isBool = false;
  newField->isString = false;
  newField->lastModified = 0;
  newField->isDirty = false;

  return newField;
}

FieldData* IoTMQTT::findField(FieldData* fields, int count, const char* name) {
  for (int i = 0; i < count; i++) {
    if (strcmp(fields[i].name, name) == 0) {
      return &fields[i];
    }
  }
  return nullptr;
}

void IoTMQTT::printDebug(const char* message) {
  if (_debug) {
    Serial.print("[IoTMQTT] ");
    Serial.println(message);
  }
}

void IoTMQTT::printDebugf(const char* format, ...) {
  if (_debug) {
    char buffer[256];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    Serial.print("[IoTMQTT] ");
    Serial.println(buffer);
  }
}
