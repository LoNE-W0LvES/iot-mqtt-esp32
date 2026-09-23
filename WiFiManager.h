/**
 * WiFiManager - Non-blocking WiFi and MQTT Connection Manager
 *
 * Handles automatic WiFi and MQTT connection/reconnection
 * Call update() in loop() for automatic connection management
 */

#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <Arduino.h>
#include <WiFi.h>
#include "IoTMQTT.h"

// Connection states
enum WiFiManagerState {
    WIFI_STATE_IDLE,
    WIFI_STATE_CONNECTING,
    WIFI_STATE_CONNECTED,
    WIFI_STATE_DISCONNECTED,
    WIFI_STATE_FAILED
};

enum MQTTManagerState {
    MQTT_STATE_IDLE,
    MQTT_STATE_AUTHENTICATING,
    MQTT_STATE_CONNECTING,
    MQTT_STATE_CONNECTED,
    MQTT_STATE_DISCONNECTED,
    MQTT_STATE_FAILED
};

// Configuration
#define WIFI_CONNECT_TIMEOUT      15000   // 15 seconds
#define WIFI_RECONNECT_INTERVAL   5000    // 5 seconds
#define MQTT_RECONNECT_INTERVAL   5000    // 5 seconds

class WiFiManager {
public:
    WiFiManager(IoTMQTT& mqtt);

    // Initialize WiFi manager
    void begin(const char* ssid, const char* password);

    // Set device credentials for MQTT
    void setDeviceCredentials(const char* deviceId, const char* hardwareId,
                             const char* username, const char* password);

    // Main update function - call this in loop()
    void update();

    // Connection status
    bool isWiFiConnected() const { return _wifiState == WIFI_STATE_CONNECTED; }
    bool isMQTTConnected() const { return _mqttState == MQTT_STATE_CONNECTED; }

    // Get IP address
    String getIPAddress() const;

    // Get RSSI
    int getRSSI() const;

    // Get connection status strings
    String getWiFiStatus() const;
    String getMQTTStatus() const;

    // Force reconnect
    void reconnectWiFi();
    void reconnectMQTT();

    // Callbacks for connection events
    void onWiFiConnected(void (*callback)());
    void onWiFiDisconnected(void (*callback)());
    void onMQTTConnected(void (*callback)());
    void onMQTTDisconnected(void (*callback)());

private:
    IoTMQTT& _mqtt;

    // WiFi credentials
    char _ssid[64];
    char _password[64];

    // MQTT credentials
    char _deviceId[128];
    char _hardwareId[64];
    char _username[64];
    char _mqttPassword[64];

    // State tracking
    WiFiManagerState _wifiState;
    MQTTManagerState _mqttState;

    // Timing
    unsigned long _wifiConnectStartTime;
    unsigned long _lastWiFiReconnectAttempt;
    unsigned long _lastMQTTReconnectAttempt;

    // Callbacks
    void (*_onWiFiConnected)();
    void (*_onWiFiDisconnected)();
    void (*_onMQTTConnected)();
    void (*_onMQTTDisconnected)();

    // Internal methods
    void updateWiFi();
    void updateMQTT();

    void startWiFiConnection();
    void startMQTTConnection();

    bool isWiFiTimeout() const;
};

#endif // WIFI_MANAGER_H
