/**
 * IoTMQTT Library Implementation
 */

#include "IoTMQTT.h"
#include <stdarg.h>
#include <sys/time.h>
#include <math.h>
#if IOT_HAS_STORAGE
#include <Preferences.h>
#include "IoTStorage.h"
#endif


#define RETRY_DELAY_MS 5000UL
#define AUTH_FAIL_RETRY_DELAY_MS 30000UL  // Avoid tripping the server's login rate limit
#define VALID_EPOCH_SECONDS 1600000000L    // Anything earlier means NTP has not synced

// Static instance for callback
IoTMQTT* IoTMQTT::_instance = nullptr;

IoTMQTT::IoTMQTT(const char* server, const char* mqttBroker, int mqttPort)
  : _mqttPort(mqttPort), _authenticated(false), _mqttClient(_wifiClient),
    _forecastCallback(nullptr),
    _fcStart(0), _fcStep(0), _fcCount(0), _fcFill(NAN), _fcGenerated(0), _lastReconnect(0),
    _retryDelay(RETRY_DELAY_MS), _ntpStarted(false), _debug(false) {

  _deviceId[0] = _hardwareId[0] = _username[0] = _password[0] = _jwtToken[0] = '\0';
  _deviceKey[0] = '\0';
#ifdef FIRMWARE_VERSION
  copyString(_firmwareVersion, FIRMWARE_VERSION, sizeof(_firmwareVersion));
#else
  copyString(_firmwareVersion, "", sizeof(_firmwareVersion));
#endif
  _otaRequested = false;
  _schemaHash[0] = 0;
  _caCert = IOT_ROOT_CA;
  _mqttTls = false;
  setServer(server, mqttBroker, mqttPort);
  _mqttClient.setCallback(staticMqttCallback);

  _instance = this;
}

void IoTMQTT::setServer(const char* server, const char* mqttBroker, int mqttPort) {
  copyString(_server, server, sizeof(_server));
  copyString(_mqttBroker, mqttBroker, sizeof(_mqttBroker));
  if (mqttPort > 0) _mqttPort = mqttPort;

  // Strip trailing slash so "http://host/" + "/api/..." stays valid
  size_t len = strlen(_server);
  if (len > 0 && _server[len - 1] == '/') _server[len - 1] = '\0';

  // Port 8883 = MQTT over TLS: same PubSubClient on a TLS socket
  _mqttTls = IOT_HAS_TLS && _mqttPort == MQTT_TLS_PORT;
#if IOT_HAS_TLS
  if (_mqttTls) {
    _mqttTlsClient.setCACert(_caCert);
    _mqttTlsClient.setHandshakeTimeout(30);
    _mqttClient.setClient(_mqttTlsClient);
  } else {
    _mqttClient.setClient(_wifiClient);
  }
#endif

  _mqttClient.setServer(_mqttBroker, _mqttPort);
}

void IoTMQTT::setCACert(const char* pem) {
  if (!pem || !pem[0]) return;
  _caCert = pem;
#if IOT_HAS_TLS
  _mqttTlsClient.setCACert(_caCert);
#endif
}

bool IoTMQTT::httpBegin(HTTPClient& http, const String& url) {
#if IOT_HAS_TLS
  if (url.startsWith("https://")) {
    _httpsClient.setCACert(_caCert);
    _httpsClient.setHandshakeTimeout(30);
    return http.begin(_httpsClient, url);
  }
#endif
  return http.begin(url);
}

void IoTMQTT::initClient() {
  if (!_mqttClient.setBufferSize(IOT_MQTT_BUFFER_SIZE)) {
    printDebug("WARNING: could not allocate MQTT buffer, large messages will be dropped");
  }
  _instance = this;
}

void IoTMQTT::begin(const char* deviceId, const char* hardwareId,
                    const char* username, const char* password) {
  copyString(_deviceId, deviceId, sizeof(_deviceId));
  copyString(_hardwareId, hardwareId, sizeof(_hardwareId));
  copyString(_username, username, sizeof(_username));
  copyString(_password, password, sizeof(_password));
  _deviceKey[0] = '\0';  // email/password login

  initClient();
  printDebugf("IoTMQTT v%s initialized for %s", IOT_MQTT_VERSION, _deviceId);
}

void IoTMQTT::beginWithKey(const char* deviceKey, const char* hardwareId, const char* deviceId) {
  copyString(_deviceKey, deviceKey, sizeof(_deviceKey));
  copyString(_hardwareId, hardwareId && hardwareId[0] ? hardwareId : chipHardwareId().c_str(),
             sizeof(_hardwareId));
  copyString(_deviceId, deviceId, sizeof(_deviceId));
  _username[0] = _password[0] = '\0';
  _authenticated = false;

  initClient();
  printDebugf("IoTMQTT v%s initialized with device key (hw %s)", IOT_MQTT_VERSION, _hardwareId);
}

String IoTMQTT::chipHardwareId() {
#if defined(ESP32)
  uint64_t mac = ESP.getEfuseMac();
  char id[20];
  snprintf(id, sizeof(id), "esp-%04X%08X", (unsigned)(uint16_t)(mac >> 32), (unsigned)(uint32_t)mac);
  return String(id);
#else
  return String();
#endif
}

bool IoTMQTT::beginFromStorage(const char* namespaceName) {
#if IOT_HAS_STORAGE
  Preferences p;
  if (!p.begin(namespaceName, true)) return false;  // namespace not created yet
  String key = p.getString("dev_key", "");
  String hw = p.getString("hw_id", "");
  String id = p.getString("dev_id", "");
  String srv = p.getString("srv_url", "");
  String host = p.getString("mqtt_host", "");
  int port = p.isKey("mqtt_port") ? p.getInt("mqtt_port", 0) : 0;
  p.end();

  if (key.length() == 0) return false;
  copyString(_storageNs, namespaceName, sizeof(_storageNs));

  if (srv.length() > 0) {
    if (host.length() == 0) {
      // Broker = host part of the server URL
      int start = srv.indexOf("://");
      start = start < 0 ? 0 : start + 3;
      int end = start;
      while (end < (int)srv.length() && srv[end] != ':' && srv[end] != '/') end++;
      host = srv.substring(start, end);
    }
    // An https:// server means TLS everywhere: MQTT on 8883 unless flash says otherwise
    if (port <= 0) port = srv.startsWith("https://") ? MQTT_TLS_PORT : 1883;
    setServer(srv.c_str(), host.c_str(), port);
  }

  beginWithKey(key.c_str(), hw.c_str(), id.c_str());
  return true;
#else
  (void)namespaceName;
  return false;
#endif
}

bool IoTMQTT::connectWiFi(const char* ssid, const char* password) {
  printDebugf("Connecting to WiFi: %s", ssid);

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 20) {
    delay(500);
    if (_debug) Serial.print(".");
    attempts++;
  }
  if (_debug) Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    printDebugf("WiFi connected! IP: %s", WiFi.localIP().toString().c_str());
    startTimeSync();
    return true;
  }

  printDebug("WiFi connection failed");
  return false;
}

void IoTMQTT::run() {
  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  // Covers sketches that connect WiFi themselves instead of via connectWiFi()
  if (!_ntpStarted) {
    startTimeSync();
  }

  if (!_mqttClient.connected()) {
    unsigned long now = millis();
    if (_lastReconnect == 0 || now - _lastReconnect > _retryDelay) {
      _lastReconnect = now;

      if (!_authenticated && !authenticate()) {
        _retryDelay = AUTH_FAIL_RETRY_DELAY_MS;
        return;
      }

      _retryDelay = connectMQTT() ? RETRY_DELAY_MS
                                  : (_authenticated ? RETRY_DELAY_MS : AUTH_FAIL_RETRY_DELAY_MS);
    }
    return;
  }

  _mqttClient.loop();
}

bool IoTMQTT::authenticateWithKey() {
  printDebug("Authenticating with device key...");

  HTTPClient http;
  httpBegin(http, String(_server) + "/api/device-auth/key");
  http.setTimeout(10000);
  http.addHeader("Content-Type", "application/json");

  IOT_JSON_DOC(doc);
  doc["deviceKey"] = _deviceKey;
  doc["hardwareId"] = _hardwareId;

  String payload;
  serializeJson(doc, payload);

  int httpCode = http.POST(payload);
  String response = httpCode > 0 ? http.getString() : String();
  http.end();

  IOT_JSON_DOC(responseDoc);
  DeserializationError err = deserializeJson(responseDoc, response);

  if (httpCode == 200 && !err) {
    const char* token = responseDoc["deviceToken"];
    const char* id = responseDoc["deviceId"];
    if (token && strlen(token) < sizeof(_jwtToken) && ((id && id[0]) || _deviceId[0])) {
      copyString(_jwtToken, token, sizeof(_jwtToken));
      if (id && id[0]) copyString(_deviceId, id, sizeof(_deviceId));  // MQTT topics use it
      _authenticated = true;
      printDebugf("Authentication successful! Device %s", _deviceId);
      return true;
    }
    printDebug("Authentication response had no usable deviceToken/deviceId");
    return false;
  }

  const char* serverError = err ? nullptr : responseDoc["error"].as<const char*>();
  const char* reason = httpCode == 401 ? "invalid device key"
                     : httpCode == 403 ? "device disabled"
                     : httpCode == 409 ? "hardware ID belongs to another device"
                     : httpCode == 429 ? "too many attempts"
                     : nullptr;
  printDebugf("Authentication failed (HTTP %d): %s", httpCode,
              serverError ? serverError : reason ? reason : http.errorToString(httpCode).c_str());
  return false;
}

bool IoTMQTT::authenticate() {
  if (_deviceKey[0] != '\0') return authenticateWithKey();

  if (_deviceId[0] == '\0') {
    printDebug("begin() was not called");
    return false;
  }

  printDebug("Authenticating...");

  HTTPClient http;
  String url = String(_server) + "/api/device-auth/login";

  httpBegin(http, url);
  http.setTimeout(10000);
  http.addHeader("Content-Type", "application/json");

  IOT_JSON_DOC(doc);
  doc["username"] = _username;
  doc["password"] = _password;
  doc["deviceId"] = _deviceId;
  doc["hardwareId"] = _hardwareId;

  String payload;
  serializeJson(doc, payload);

  int httpCode = http.POST(payload);
  String response = httpCode > 0 ? http.getString() : String();
  http.end();

  IOT_JSON_DOC(responseDoc);
  DeserializationError err = deserializeJson(responseDoc, response);

  if (httpCode == 200 && !err) {
    const char* token = responseDoc["deviceToken"];
    if (token && strlen(token) < sizeof(_jwtToken)) {
      copyString(_jwtToken, token, sizeof(_jwtToken));
      _authenticated = true;
      printDebug("Authentication successful!");
      return true;
    }
    printDebug("Authentication response had no usable deviceToken");
    return false;
  }

  const char* serverError = err ? nullptr : responseDoc["error"].as<const char*>();
  printDebugf("Authentication failed (HTTP %d): %s", httpCode,
              serverError ? serverError : http.errorToString(httpCode).c_str());
  return false;
}

bool IoTMQTT::connectMQTT() {
  if (!_authenticated) {
    printDebug("Not authenticated");
    return false;
  }

  printDebugf("Connecting to MQTT %s:%d%s...", _mqttBroker, _mqttPort, _mqttTls ? " (TLS)" : "");

  String clientId = "esp32-" + String(_hardwareId);
  String statusTopic = "devices/" + String(_deviceId) + "/status";

  // Last Will: no timestamp, the broker sends it whenever the device drops
  const char* willPayload = "{\"status\":\"offline\"}";

  // username = deviceId, password = JWT. The server gives the broker this
  // token as the device's password at every login (MQTT over TLS, port 8883).
  if (!_mqttClient.connect(clientId.c_str(), _deviceId, _jwtToken,
                           statusTopic.c_str(), 1, true, willPayload)) {
    int state = _mqttClient.state();
    printDebugf("MQTT connection failed, rc=%d", state);

    // Token rejected (expired, revoked, or hardwareId changed): log in again
    if (state == MQTT_CONNECT_BAD_CREDENTIALS || state == MQTT_CONNECT_UNAUTHORIZED) {
      printDebug("Token rejected, will re-authenticate");
      _authenticated = false;
      _jwtToken[0] = '\0';
    }
    return false;
  }

  printDebug("MQTT connected!");
  subscribeMQTT();
  publishClaim();
  publishStatus();
  return true;
}

bool IoTMQTT::publishClaim() {
#if IOT_HAS_STORAGE
  IoTStorage storage(_storageNs);
  String id, key, email;
  if (!storage.loadClaim(id, key, email)) return false;
  IOT_JSON_DOC(doc);
  doc["id"] = id;
  doc["email"] = email;  // the key itself never leaves the device
  // Reset not confirmed yet: the server must handle that before this claim
  String resetId = IoTStorage::pendingReset(_storageNs);
  if (resetId.length()) doc["reset"] = resetId;
  return publish("claim", doc, false);
#else
  return false;
#endif
}

bool IoTMQTT::publishStatus() {
  if (!_mqttClient.connected()) return false;

  IOT_JSON_DOC(statusDoc);
  statusDoc["status"] = "online";
  if (_firmwareVersion[0]) statusDoc["firmwareVersion"] = _firmwareVersion;
  if (_schemaHash[0]) statusDoc["schema"] = _schemaHash;
  if (_proto) statusDoc["proto"] = _proto;
#if IOT_HAS_STORAGE
  String resetId = IoTStorage::pendingReset(_storageNs);
  if (resetId.length()) statusDoc["reset"] = resetId;  // until the server confirms it (sys/set resetSeen)
  // Number of the local token in use: the server gives phones the matching token
  if (usesDeviceKey()) statusDoc["localRev"] = IoTStorage(_storageNs).localRev();
  statusDoc["localCred"] = 1;  // understands personal credentials (lc1, IoTLocalAuth.h)
  String claimId, claimKey, claimEmail;
  if (IoTStorage(_storageNs).loadClaim(claimId, claimKey, claimEmail)) {
    statusDoc["claim"] = claimId;  // the local token is the claimer's for now
  }
#endif
  if (_features.length()) {
#if ARDUINOJSON_VERSION_MAJOR >= 7
    JsonArray features = statusDoc["features"].to<JsonArray>();
#else
    JsonArray features = statusDoc.createNestedArray("features");
#endif
    int from = 0;
    while (from < (int)_features.length()) {
      int comma = _features.indexOf(',', from);
      if (comma < 0) comma = _features.length();
      features.add(_features.substring(from, comma));
      from = comma + 1;
    }
  }
  uint64_t ts = getTimestamp();
  if (ts) statusDoc["timestamp"] = ts;
  return publishJson("devices/" + String(_deviceId) + "/status", statusDoc, true);
}

void IoTMQTT::subscribeMQTT() {
  String forecastTopic = "devices/" + String(_deviceId) + "/forecast";
  String otaTopic = "devices/" + String(_deviceId) + "/ota";

  _mqttClient.subscribe(forecastTopic.c_str(), 1);
  _mqttClient.subscribe(otaTopic.c_str(), 1);
  for (uint8_t i = 0; i < _channelCount; i++) {
    String t = "devices/" + String(_deviceId) + "/" + _channelNames[i];
    _mqttClient.subscribe(t.c_str(), 1);
    printDebugf("Subscribed to: %s", t.c_str());
  }
  printDebugf("Subscribed to: %s", forecastTopic.c_str());
}

void IoTMQTT::startTimeSync() {
  // UTC; the server stores Unix milliseconds
  configTime(0, 0, "pool.ntp.org", "time.google.com", "time.nist.gov");
  _ntpStarted = true;
  printDebug("NTP time sync started");
}

void IoTMQTT::staticMqttCallback(char* topic, byte* payload, unsigned int length) {
  if (_instance) {
    _instance->mqttCallback(topic, payload, length);
  }
}

void IoTMQTT::mqttCallback(char* topic, byte* payload, unsigned int length) {
  printDebugf("Message received: %s (%u bytes)", topic, length);

  // Copy the topic: user callbacks may publish, which reuses PubSubClient's buffer
  String topicStr(topic);

  // "New firmware available": IoTOTA checks on its next loop()
  if (topicStr == "devices/" + String(_deviceId) + "/ota") {
    _otaRequested = true;
    return;
  }

  if (topicStr == "devices/" + String(_deviceId) + "/forecast") {
    handleForecast(payload, length);
    return;
  }

  // Project channels (IoTHandler's sections, sys/set) get the raw message
  String prefix0 = "devices/" + String(_deviceId) + "/";
  for (uint8_t i = 0; i < _channelCount; i++) {
    if (topicStr == prefix0 + _channelNames[i]) {
      String json;
      json.concat((const char*)payload, length);
      if (_channelCallbacks[i]) _channelCallbacks[i](json);
      return;
    }
  }
  printDebugf("No handler for %s", topicStr.c_str());
}

void IoTMQTT::setFirmwareVersion(const char* version) {
  copyString(_firmwareVersion, version ? version : "", sizeof(_firmwareVersion));
}

void IoTMQTT::setSchemaHash(const char* hash) {
  copyString(_schemaHash, hash ? hash : "", sizeof(_schemaHash));
}

bool IoTMQTT::onChannel(const char* channel, DocumentCallback callback) {
  // "name" or "name/set"; no wildcards, no leading/trailing or double slashes
  if (!channel || !channel[0] || strchr(channel, '#') || strchr(channel, '+') ||
      channel[0] == '/' || channel[strlen(channel) - 1] == '/' || strstr(channel, "//")) {
    return false;
  }
  for (uint8_t i = 0; i < _channelCount; i++) {
    if (_channelNames[i] == channel) {
      _channelCallbacks[i] = callback;
      return true;
    }
  }
  if (_channelCount >= IOT_MAX_CHANNELS) return false;
  _channelNames[_channelCount] = channel;
  _channelCallbacks[_channelCount] = callback;
  _channelCount++;
  return true;
}

void IoTMQTT::addFeature(const char* name) {
  if (!name || !name[0] || strchr(name, ',')) return;
  if (_features.length()) _features += ",";
  _features += name;
}

bool IoTMQTT::publish(const char* channel, JsonDocument& doc, bool retained) {
  if (!_mqttClient.connected() || !channel) return false;
  String topic = "devices/" + String(_deviceId) + "/" + channel;
  return publishJson(topic, doc, retained);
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

uint64_t IoTMQTT::getTimestamp() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  if (tv.tv_sec < VALID_EPOCH_SECONDS) {
    return 0;
  }
  return (uint64_t)tv.tv_sec * 1000ULL + (uint64_t)(tv.tv_usec / 1000);
}

bool IoTMQTT::isTimeSynced() {
  return getTimestamp() != 0;
}

void IoTMQTT::reauthenticate() {
  _authenticated = false;
  _jwtToken[0] = '\0';
  if (_mqttClient.connected()) _mqttClient.disconnect();
  _lastReconnect = 0;
}

// ========== INTERNAL FUNCTIONS ==========

bool IoTMQTT::publishJson(const String& topic, JsonDocument& doc, bool retained) {
  size_t len = measureJson(doc);
  // PubSubClient needs room for the fixed header and topic too
  if (len + topic.length() + 8 > IOT_MQTT_BUFFER_SIZE) {
    printDebugf("Payload too large (%u bytes) for %s", (unsigned)len, topic.c_str());
    return false;
  }

  String payload;
  serializeJson(doc, payload);
  return _mqttClient.publish(topic.c_str(), payload.c_str(), retained);
}

void IoTMQTT::copyString(char* dest, const char* src, size_t size) {
  if (size == 0) return;
  strncpy(dest, src ? src : "", size - 1);
  dest[size - 1] = '\0';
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

// ========== FORECAST ==========

void IoTMQTT::handleForecast(const byte* payload, unsigned int length) {
  if (length == 0) {
    // Empty retained message: forecast cleared on the server
    _fcCount = 0;
    printDebug("Forecast cleared");
    return;
  }

#if ARDUINOJSON_VERSION_MAJOR >= 7
  JsonDocument doc;
#else
  DynamicJsonDocument doc(IOT_FORECAST_JSON_CAPACITY);
#endif
  DeserializationError error = deserializeJson(doc, (const char*)payload, length);
  if (error) {
    printDebugf("Forecast JSON parsing failed: %s", error.c_str());
    return;
  }

  uint32_t start = doc["start"] | 0UL;
  uint16_t step = doc["step"] | 0;
  JsonArray use = doc["use"].as<JsonArray>();
  if (start < (uint32_t)VALID_EPOCH_SECONDS || step < 60 || use.isNull() || use.size() == 0) {
    printDebug("Forecast ignored: missing start, step or use");
    return;
  }

  // Older than the one we have (e.g. a stale retained message): keep ours
  uint32_t generated = doc["generated"] | 0UL;
  if (_fcCount > 0 && generated && _fcGenerated && generated < _fcGenerated) {
    printDebug("Forecast ignored: older than the current one");
    return;
  }

  uint16_t count = 0;
  for (JsonVariant v : use) {
    if (count >= IOT_FORECAST_MAX_SLOTS) break;
    _fcUse[count++] = v.as<float>();
  }
  _fcStart = start;
  _fcStep = step;
  _fcCount = count;
  _fcGenerated = generated;
  _fcFill = doc["fill"].isNull() ? NAN : doc["fill"].as<float>();

  printDebugf("Forecast received: %u slots of %u s from %lu", count, step, (unsigned long)start);
  if (_forecastCallback) _forecastCallback();
}

bool IoTMQTT::hasForecast() {
  if (_fcCount == 0 || _fcStep == 0) return false;
  uint64_t nowMs = getTimestamp();
  if (!nowMs) return false;  // no clock, can't line slots up with time
  uint32_t now = (uint32_t)(nowMs / 1000ULL);
  return now < forecastEnd();
}

float IoTMQTT::forecastUse(uint32_t fromEpoch, uint32_t seconds) {
  if (_fcCount == 0 || _fcStep == 0 || seconds == 0) return 0.0f;
  uint32_t to = fromEpoch + seconds;
  float total = 0.0f;
  for (uint16_t i = 0; i < _fcCount; i++) {
    uint32_t slotStart = _fcStart + (uint32_t)i * _fcStep;
    uint32_t slotEnd = slotStart + _fcStep;
    if (slotEnd <= fromEpoch) continue;
    if (slotStart >= to) break;
    uint32_t a = slotStart > fromEpoch ? slotStart : fromEpoch;
    uint32_t b = slotEnd < to ? slotEnd : to;
    total += _fcUse[i] * (float)(b - a) / (float)_fcStep;  // part of a slot counts in proportion
  }
  return total;
}

float IoTMQTT::forecastUseNext(uint16_t minutes) {
  uint64_t nowMs = getTimestamp();
  if (!nowMs) return 0.0f;
  return forecastUse((uint32_t)(nowMs / 1000ULL), (uint32_t)minutes * 60UL);
}

float IoTMQTT::forecastFill() { return _fcFill; }
uint32_t IoTMQTT::forecastStart() { return _fcStart; }
uint16_t IoTMQTT::forecastStep() { return _fcStep; }
uint16_t IoTMQTT::forecastSlots() { return _fcCount; }
uint32_t IoTMQTT::forecastGenerated() { return _fcGenerated; }
uint32_t IoTMQTT::forecastEnd() { return _fcStart + (uint32_t)_fcCount * _fcStep; }

float IoTMQTT::forecastLowerThreshold(float lowerThreshold, float maxThreshold,
                                     uint16_t horizonMinutes, float margin) {
  if (!hasForecast() || maxThreshold <= lowerThreshold) return lowerThreshold;

  uint32_t now = (uint32_t)(getTimestamp() / 1000ULL);
  float fill = isnan(_fcFill) || _fcFill < 0 ? 0.0f : _fcFill;
  uint32_t horizon = (uint32_t)horizonMinutes * 60UL;
  uint32_t remaining = forecastEnd() - now;
  if (horizon > remaining) horizon = remaining;

  // Deepest dip below the starting level if the pump starts one slot from now:
  // use over k slots minus what the pump adds in the k-1 slots it runs
  float need = 0.0f;
  uint16_t steps = horizon / _fcStep;
  for (uint16_t k = 1; k <= steps; k++) {
    float dip = forecastUse(now, (uint32_t)k * _fcStep) - fill * (float)(k - 1);
    if (dip > need) need = dip;
  }

  // Normal slow drain: keep the hard threshold
  if (need <= margin) return lowerThreshold;

  float raised = lowerThreshold + need + margin;
  return raised > maxThreshold ? maxThreshold : raised;
}

bool IoTMQTT::shouldStartPumpEarly(float level, float lowerThreshold, float middleThreshold,
                                   uint16_t horizonMinutes, float margin) {
  if (isnan(level) || level <= lowerThreshold) return false;  // normal rule's job
  float raised = forecastLowerThreshold(lowerThreshold, middleThreshold, horizonMinutes, margin);
  if (level <= raised) {
    printDebugf("Early pump start: level %.1f <= raised lower threshold %.1f", level, raised);
    return true;
  }
  return false;
}

void IoTMQTT::onForecastUpdate(ForecastCallback callback) {
  _forecastCallback = callback;
}
