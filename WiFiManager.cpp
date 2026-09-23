/**
 * WiFiManager Implementation
 */

#include "WiFiManager.h"

WiFiManager::WiFiManager(IoTMQTT& mqtt)
    : _mqtt(mqtt),
      _wifiState(WIFI_STATE_IDLE),
      _mqttState(MQTT_STATE_IDLE),
      _wifiConnectStartTime(0),
      _lastWiFiReconnectAttempt(0),
      _lastMQTTReconnectAttempt(0),
      _onWiFiConnected(nullptr),
      _onWiFiDisconnected(nullptr),
      _onMQTTConnected(nullptr),
      _onMQTTDisconnected(nullptr) {

    _ssid[0] = '\0';
    _password[0] = '\0';
    _deviceId[0] = '\0';
    _hardwareId[0] = '\0';
    _username[0] = '\0';
    _mqttPassword[0] = '\0';
}

void WiFiManager::begin(const char* ssid, const char* password) {
    strncpy(_ssid, ssid, sizeof(_ssid) - 1);
    strncpy(_password, password, sizeof(_password) - 1);

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);  // We handle reconnection manually

    Serial.println("[WiFiMgr] Initialized");

    // Start WiFi connection (non-blocking)
    startWiFiConnection();
}

void WiFiManager::setDeviceCredentials(const char* deviceId, const char* hardwareId,
                                       const char* username, const char* password) {
    strncpy(_deviceId, deviceId, sizeof(_deviceId) - 1);
    strncpy(_hardwareId, hardwareId, sizeof(_hardwareId) - 1);
    strncpy(_username, username, sizeof(_username) - 1);
    strncpy(_mqttPassword, password, sizeof(_mqttPassword) - 1);

    Serial.println("[WiFiMgr] Device credentials set");
}

void WiFiManager::update() {
    updateWiFi();
    updateMQTT();
}

// ============================================================================
// WiFi Management
// ============================================================================

void WiFiManager::updateWiFi() {
    wl_status_t wifiStatus = WiFi.status();

    switch (_wifiState) {
        case WIFI_STATE_IDLE:
            // Should not reach here - begin() starts connection
            break;

        case WIFI_STATE_CONNECTING:
            if (wifiStatus == WL_CONNECTED) {
                _wifiState = WIFI_STATE_CONNECTED;
                Serial.printf("[WiFiMgr] WiFi connected! IP: %s\n", WiFi.localIP().toString().c_str());

                if (_onWiFiConnected) {
                    _onWiFiConnected();
                }

                // WiFi connected, now try MQTT
                if (_deviceId[0] != '\0') {
                    startMQTTConnection();
                }

            } else if (isWiFiTimeout()) {
                _wifiState = WIFI_STATE_FAILED;
                Serial.println("[WiFiMgr] WiFi connection timeout");
                _lastWiFiReconnectAttempt = millis();
            }
            break;

        case WIFI_STATE_CONNECTED:
            if (wifiStatus != WL_CONNECTED) {
                _wifiState = WIFI_STATE_DISCONNECTED;
                Serial.println("[WiFiMgr] WiFi disconnected");
                _lastWiFiReconnectAttempt = millis();

                if (_onWiFiDisconnected) {
                    _onWiFiDisconnected();
                }

                // WiFi lost, MQTT will also be lost
                if (_mqttState == MQTT_STATE_CONNECTED) {
                    _mqttState = MQTT_STATE_DISCONNECTED;
                    if (_onMQTTDisconnected) {
                        _onMQTTDisconnected();
                    }
                }
            }
            break;

        case WIFI_STATE_DISCONNECTED:
        case WIFI_STATE_FAILED:
            // Auto-reconnect logic
            if (millis() - _lastWiFiReconnectAttempt >= WIFI_RECONNECT_INTERVAL) {
                Serial.println("[WiFiMgr] Attempting WiFi reconnect...");
                startWiFiConnection();
            }
            break;
    }
}

void WiFiManager::startWiFiConnection() {
    Serial.printf("[WiFiMgr] Connecting to: %s\n", _ssid);

    _wifiState = WIFI_STATE_CONNECTING;
    _wifiConnectStartTime = millis();

    WiFi.begin(_ssid, _password);
}

bool WiFiManager::isWiFiTimeout() const {
    return (millis() - _wifiConnectStartTime) > WIFI_CONNECT_TIMEOUT;
}

void WiFiManager::reconnectWiFi() {
    Serial.println("[WiFiMgr] Force WiFi reconnect");
    WiFi.disconnect();
    delay(100);
    startWiFiConnection();
}

// ============================================================================
// MQTT Management
// ============================================================================

void WiFiManager::updateMQTT() {
    // Only manage MQTT if WiFi is connected
    if (_wifiState != WIFI_STATE_CONNECTED) {
        return;
    }

    // Check if MQTT credentials are set
    if (_deviceId[0] == '\0') {
        return;
    }

    switch (_mqttState) {
        case MQTT_STATE_IDLE:
            // Waiting for credentials
            break;

        case MQTT_STATE_AUTHENTICATING:
        case MQTT_STATE_CONNECTING:
            // Check if MQTT connected
            if (_mqtt.isConnected()) {
                _mqttState = MQTT_STATE_CONNECTED;
                Serial.println("[WiFiMgr] MQTT connected!");

                if (_onMQTTConnected) {
                    _onMQTTConnected();
                }
            }
            // If not connected after some time, it will be handled by MQTT library's reconnect
            break;

        case MQTT_STATE_CONNECTED:
            // Check if MQTT disconnected
            if (!_mqtt.isConnected()) {
                _mqttState = MQTT_STATE_DISCONNECTED;
                Serial.println("[WiFiMgr] MQTT disconnected");
                _lastMQTTReconnectAttempt = millis();

                if (_onMQTTDisconnected) {
                    _onMQTTDisconnected();
                }
            }
            break;

        case MQTT_STATE_DISCONNECTED:
        case MQTT_STATE_FAILED:
            // Auto-reconnect logic
            if (millis() - _lastMQTTReconnectAttempt >= MQTT_RECONNECT_INTERVAL) {
                Serial.println("[WiFiMgr] Attempting MQTT reconnect...");
                startMQTTConnection();
            }
            break;
    }
}

void WiFiManager::startMQTTConnection() {
    Serial.println("[WiFiMgr] Connecting to MQTT...");

    _mqttState = MQTT_STATE_CONNECTING;

    // Initialize MQTT (this will authenticate and connect)
    _mqtt.begin(_deviceId, _hardwareId, _username, _mqttPassword);
}

void WiFiManager::reconnectMQTT() {
    Serial.println("[WiFiMgr] Force MQTT reconnect");
    startMQTTConnection();
}

// ============================================================================
// Status & Info
// ============================================================================

String WiFiManager::getIPAddress() const {
    return WiFi.localIP().toString();
}

int WiFiManager::getRSSI() const {
    return WiFi.RSSI();
}

String WiFiManager::getWiFiStatus() const {
    switch (_wifiState) {
        case WIFI_STATE_IDLE:         return "Idle";
        case WIFI_STATE_CONNECTING:   return "Connecting";
        case WIFI_STATE_CONNECTED:    return "Connected";
        case WIFI_STATE_DISCONNECTED: return "Disconnected";
        case WIFI_STATE_FAILED:       return "Failed";
        default:                      return "Unknown";
    }
}

String WiFiManager::getMQTTStatus() const {
    switch (_mqttState) {
        case MQTT_STATE_IDLE:            return "Idle";
        case MQTT_STATE_AUTHENTICATING:  return "Authenticating";
        case MQTT_STATE_CONNECTING:      return "Connecting";
        case MQTT_STATE_CONNECTED:       return "Connected";
        case MQTT_STATE_DISCONNECTED:    return "Disconnected";
        case MQTT_STATE_FAILED:          return "Failed";
        default:                         return "Unknown";
    }
}

// ============================================================================
// Callbacks
// ============================================================================

void WiFiManager::onWiFiConnected(void (*callback)()) {
    _onWiFiConnected = callback;
}

void WiFiManager::onWiFiDisconnected(void (*callback)()) {
    _onWiFiDisconnected = callback;
}

void WiFiManager::onMQTTConnected(void (*callback)()) {
    _onMQTTConnected = callback;
}

void WiFiManager::onMQTTDisconnected(void (*callback)()) {
    _onMQTTDisconnected = callback;
}
