/**
 * WiFiManager implementation
 */

#include "WiFiManager.h"
#include "IoTSyncManager.h"

WiFiManager::WiFiManager(IoTMQTT& mqtt)
  : _mqtt(mqtt), _sync(nullptr), _hasCredentials(false),
    _wifiState(WIFI_STATE_IDLE), _mqttState(MQTT_STATE_IDLE),
    _wifiConnectStart(0), _lastWiFiAttempt(0) {
  _ssid[0] = _password[0] = '\0';
}

void WiFiManager::begin(const char* ssid, const char* password) {
  strncpy(_ssid, ssid ? ssid : "", sizeof(_ssid) - 1);
  _ssid[sizeof(_ssid) - 1] = '\0';
  strncpy(_password, password ? password : "", sizeof(_password) - 1);
  _password[sizeof(_password) - 1] = '\0';

  // Keep an access point running if one was started (AP + STA)
  WiFi.mode(WiFi.getMode() & WIFI_AP ? WIFI_AP_STA : WIFI_STA);
  WiFi.setAutoReconnect(false);  // reconnection is handled here
  startWiFiConnection();
}

void WiFiManager::setDeviceCredentials(const char* deviceId, const char* hardwareId,
                                       const char* username, const char* password) {
  // IoTMQTT keeps its own copies; its run() logs in and connects when WiFi is up
  _mqtt.begin(deviceId, hardwareId, username, password);
  _hasCredentials = deviceId && deviceId[0];
}

void WiFiManager::update() {
  updateWiFi();
  updateMQTT();
}

void WiFiManager::updateWiFi() {
  wl_status_t status = WiFi.status();

  switch (_wifiState) {
    case WIFI_STATE_IDLE:
      break;

    case WIFI_STATE_CONNECTING:
      if (status == WL_CONNECTED) {
        _wifiState = WIFI_STATE_CONNECTED;
        Serial.printf("[WiFiMgr] WiFi connected, IP %s\n", WiFi.localIP().toString().c_str());
        if (_sync) _sync->syncWithNTP();
        if (_onWiFiConnected) _onWiFiConnected();
      } else if (millis() - _wifiConnectStart > WIFI_CONNECT_TIMEOUT) {
        _wifiState = WIFI_STATE_FAILED;
        _lastWiFiAttempt = millis();
        Serial.println("[WiFiMgr] WiFi connection timed out");
      }
      break;

    case WIFI_STATE_CONNECTED:
      if (status != WL_CONNECTED) {
        _wifiState = WIFI_STATE_DISCONNECTED;
        _lastWiFiAttempt = millis();
        Serial.println("[WiFiMgr] WiFi disconnected");
        if (_onWiFiDisconnected) _onWiFiDisconnected();
      }
      break;

    case WIFI_STATE_DISCONNECTED:
    case WIFI_STATE_FAILED:
      if (millis() - _lastWiFiAttempt >= WIFI_RECONNECT_INTERVAL) {
        startWiFiConnection();
      }
      break;
  }
}

void WiFiManager::updateMQTT() {
  bool connected = _wifiState == WIFI_STATE_CONNECTED && _mqtt.isConnected();

  if (connected && _mqttState != MQTT_STATE_CONNECTED) {
    _mqttState = MQTT_STATE_CONNECTED;
    Serial.println("[WiFiMgr] MQTT connected");
    if (_onMQTTConnected) _onMQTTConnected();
  } else if (!connected && _mqttState == MQTT_STATE_CONNECTED) {
    _mqttState = MQTT_STATE_DISCONNECTED;
    Serial.println("[WiFiMgr] MQTT disconnected");
    if (_onMQTTDisconnected) _onMQTTDisconnected();
  } else if (!connected) {
    _mqttState = (_wifiState == WIFI_STATE_CONNECTED && _hasCredentials)
                     ? MQTT_STATE_CONNECTING
                     : (_mqttState == MQTT_STATE_IDLE ? MQTT_STATE_IDLE : MQTT_STATE_DISCONNECTED);
  }
}

void WiFiManager::startWiFiConnection() {
  if (!_ssid[0]) return;
  Serial.printf("[WiFiMgr] Connecting to %s\n", _ssid);
  _wifiState = WIFI_STATE_CONNECTING;
  _wifiConnectStart = millis();
  WiFi.begin(_ssid, _password);
}

void WiFiManager::reconnectWiFi() {
  WiFi.disconnect();
  startWiFiConnection();
}

String WiFiManager::getIPAddress() const {
  return WiFi.localIP().toString();
}

int WiFiManager::getRSSI() const {
  return _wifiState == WIFI_STATE_CONNECTED ? WiFi.RSSI() : 0;
}

String WiFiManager::getWiFiStatus() const {
  switch (_wifiState) {
    case WIFI_STATE_IDLE:         return "Idle";
    case WIFI_STATE_CONNECTING:   return "Connecting";
    case WIFI_STATE_CONNECTED:    return "Connected";
    case WIFI_STATE_DISCONNECTED: return "Disconnected";
    default:                      return "Failed";
  }
}

String WiFiManager::getMQTTStatus() const {
  switch (_mqttState) {
    case MQTT_STATE_IDLE:           return "Idle";
    case MQTT_STATE_AUTHENTICATING: return "Authenticating";
    case MQTT_STATE_CONNECTING:     return "Connecting";
    case MQTT_STATE_CONNECTED:      return "Connected";
    case MQTT_STATE_DISCONNECTED:   return "Disconnected";
    default:                        return "Failed";
  }
}
